/*
 * Pictures drawn from raw pixels in memory (not from the materials of the game): the pictures of the
 * markdown texts and of the web picture menu item, see ownerdraw.cpp.
 * Supported file format: uncompressed 24 / 32 bit BMP (32 bit with the alpha channel).
 *
 * How a picture is drawn (renderer DLL gfx_d3d_mp_x86_s.dll):
 *   - The game can draw raw pixels only with R_AddCmdDrawStretchRaw: its backend creates a surface, copies
 *     all the pixels into it and stretches it into the render target - for every picture, every frame,
 *     always opaque. It is not used.
 *   - picture_draw adds our own render command (renderer_addCmd, see renderer.cpp), in the order of the 2D
 *     drawing. Its backend function draws a quad with the texture of the picture.
 *   - The texture is created from the pixels when the picture is drawn for the first time, then it stays
 *     on the GPU: a frame costs one quad. The GPU also scales the picture (linear filter with mipmaps)
 *     and blends it by its alpha channel.
 *   - The device is destroyed on vid_restart, with all its textures: they are released before (release
 *     callback of renderer.cpp) and created again from the pixels by the next draw.
 *
 * Threads: the backend can run on the render thread (r_smp_backend), a frame later than the frontend.
 * The textures are touched only by the backend: a freed picture is deleted 2 frames later (renderer_getEndFrames),
 * its texture is released by our second render command. The lists are protected by picture_lock.
 */

#include "picture.h"

#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <string.h>
#include <mutex>
#include <vector>

#include "shared.h"
#include "drawing.h"
#include "renderer.h"


#define PICTURE_MAX_SIZE            2048    // pixels, width and height of a loaded picture
#define PICTURE_MAX_SCREEN_SIZE     8192    // pixels, width and height of a drawn picture

// Picture with what the renderer needs. The texture is touched only by the backend, see the threads above.
struct pictureData_t : picture_t {
    std::vector<uint8_t> pixels;            // B, G, R, A (D3DFMT_A8R8G8B8), 4 bytes per pixel, top row first
    IDirect3DTexture9* texture = nullptr;   // made by the backend when the picture is drawn for the first time, and again after the device was created again
    bool textureFailed = false;             // the texture could not be created, not tried again for this device
    unsigned int freedEndFrames = 0;        // renderer_getEndFrames when it was freed
};

// Our render command
struct PictureCmd {
    pictureData_t* picture;
    int32_t x, y, w, h;     // rectangle in real screen pixels
};

static int picture_cmdType = -1;                // our render command (renderer_registerCmd)
static int picture_releaseCmdType = -1;         // render command that releases the textures of deleted pictures

static std::mutex picture_lock;                 // protects the lists
static std::vector<pictureData_t*> picture_all;     // loaded pictures
static std::vector<pictureData_t*> picture_retired; // freed pictures the render commands of the last frame can still use
static std::vector<IDirect3DTexture9*> picture_unusedTextures;  // textures of deleted pictures, released by the backend

static IDirect3DStateBlock9* picture_state = NULL;  // engine values of the states we change
static IDirect3DVertexDeclaration9* picture_savedDecl = NULL;  // engine vertex declaration (not in the state block)
static DWORD picture_savedFVF = 0;



// ======================================================================================================
// Loading
// ======================================================================================================

static uint32_t picture_readU32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/**
 * Loads an uncompressed 24 or 32 bit BMP from memory. Returns NULL if the data is not such a picture.
 * A 32 bit picture is drawn with its alpha channel, unless the channel is empty (all zeros, saved by
 * programs that do not use it). The picture is freed with picture_free.
 */
picture_t* picture_loadBmp(const uint8_t* data, size_t size)
{
    // BITMAPFILEHEADER (14 bytes) + BITMAPINFOHEADER (40 bytes, or a newer and longer one)
    if (!data || size < 54 || data[0] != 'B' || data[1] != 'M')
        return NULL;

    uint32_t pixelOffset = picture_readU32(data + 10);
    uint32_t headerSize = picture_readU32(data + 14);
    int32_t width = (int32_t)picture_readU32(data + 18);
    int32_t height = (int32_t)picture_readU32(data + 22);
    uint32_t bits = data[28] | (data[29] << 8);
    uint32_t compression = picture_readU32(data + 30);

    if (headerSize < 40)
        return NULL;

    // A negative height is a picture stored from the top row
    bool topDown = height < 0;
    if (topDown)
        height = -height;

    if (width <= 0 || height <= 0 || width > PICTURE_MAX_SIZE || height > PICTURE_MAX_SIZE)
        return NULL;
    if (bits != 24 && bits != 32)
        return NULL;
    // 0 = BI_RGB, 3 = BI_BITFIELDS (32 bit pictures saved with the alpha channel, the masks are expected to be BGRA)
    if (compression != 0 && !(compression == 3 && bits == 32))
        return NULL;

    uint32_t bytesPerPixel = bits / 8;
    uint32_t stride = ((uint32_t)width * bits + 31) / 32 * 4; // rows are padded to 4 bytes
    if (pixelOffset > size || (uint64_t)stride * (uint32_t)height > size - pixelOffset)
        return NULL;

    pictureData_t* picture = new pictureData_t();
    picture->width = width;
    picture->height = height;
    picture->pixels.resize((size_t)width * height * 4);

    // The pixels of a BMP are B, G, R (, A) like ours
    uint8_t anyAlpha = 0;
    for (int y = 0; y < height; y++) {
        const uint8_t* src = data + pixelOffset + (size_t)stride * (topDown ? y : height - 1 - y);
        uint8_t* dst = &picture->pixels[(size_t)y * width * 4];
        for (int x = 0; x < width; x++) {
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
            dst[3] = bytesPerPixel == 4 ? src[3] : 255;
            anyAlpha |= dst[3];
            src += bytesPerPixel;
            dst += 4;
        }
    }
    if (!anyAlpha) {
        for (size_t i = 3; i < picture->pixels.size(); i += 4)
            picture->pixels[i] = 255;
    }

    std::lock_guard<std::mutex> lock(picture_lock);
    picture_all.push_back(picture);
    return picture;
}

/**
 * Makes a picture of pixels made by the code: B, G, R, A, 4 bytes per pixel, the top row first. Drawn with its alpha
 * channel. Returns NULL for a wrong size. The picture is freed with picture_free.
 */
picture_t* picture_loadPixels(const uint8_t* bgra, int width, int height)
{
    if (!bgra || width <= 0 || height <= 0 || width > PICTURE_MAX_SIZE || height > PICTURE_MAX_SIZE)
        return NULL;

    pictureData_t* picture = new pictureData_t();
    picture->width = width;
    picture->height = height;
    picture->pixels.assign(bgra, bgra + (size_t)width * height * 4);

    std::lock_guard<std::mutex> lock(picture_lock);
    picture_all.push_back(picture);
    return picture;
}

/**
 * Frees the picture. The render commands added in this frame can still draw it, so the memory and the
 * texture are freed at the start of the next frame (picture_frame).
 */
void picture_free(picture_t* picture)
{
    if (!picture)
        return;

    std::lock_guard<std::mutex> lock(picture_lock);
    for (size_t i = 0; i < picture_all.size(); i++) {
        if (picture_all[i] == picture) {
            picture_all[i]->freedEndFrames = renderer_getEndFrames();
            picture_retired.push_back(picture_all[i]);
            picture_all.erase(picture_all.begin() + i);
            break;
        }
    }
}



// ======================================================================================================
// Renderer backend
// ======================================================================================================

// States of the quad: the texture as it is, blended by its alpha, works on both the shader and the fixed function (DX7) renderer.
// Also the states saved and restored by the state block.
static const struct { D3DRENDERSTATETYPE state; DWORD value; } picture_renderStates[] = {
    { D3DRS_ZENABLE, D3DZB_FALSE }, { D3DRS_ZWRITEENABLE, FALSE },
    { D3DRS_ALPHABLENDENABLE, TRUE }, { D3DRS_SRCBLEND, D3DBLEND_SRCALPHA }, { D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA },
    { D3DRS_BLENDOP, D3DBLENDOP_ADD }, { D3DRS_SEPARATEALPHABLENDENABLE, FALSE }, { D3DRS_ALPHATESTENABLE, FALSE },
    { D3DRS_STENCILENABLE, FALSE }, { D3DRS_TWOSIDEDSTENCILMODE, FALSE },
    { D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE },
    { D3DRS_FOGENABLE, FALSE }, { D3DRS_SPECULARENABLE, FALSE }, { D3DRS_CULLMODE, D3DCULL_NONE }, { D3DRS_FILLMODE, D3DFILL_SOLID },
    { D3DRS_SRGBWRITEENABLE, FALSE },   // the scissor test is kept, a picture is cut by the clip rectangle (renderer_setClip)
    { D3DRS_DEPTHBIAS, 0 }, { D3DRS_SLOPESCALEDEPTHBIAS, 0 }, { D3DRS_CLIPPLANEENABLE, 0 },
};

static const struct { DWORD stage; D3DTEXTURESTAGESTATETYPE state; DWORD value; } picture_stageStates[] = {
    { 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1 }, { 0, D3DTSS_COLORARG1, D3DTA_TEXTURE },
    { 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1 }, { 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE },
    { 0, D3DTSS_TEXCOORDINDEX, 0 }, { 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE },
    { 1, D3DTSS_COLOROP, D3DTOP_DISABLE }, { 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE },
};

static const struct { D3DSAMPLERSTATETYPE state; DWORD value; } picture_samplerStates[] = {
    { D3DSAMP_MINFILTER, D3DTEXF_LINEAR }, { D3DSAMP_MAGFILTER, D3DTEXF_LINEAR }, { D3DSAMP_MIPFILTER, D3DTEXF_LINEAR },
    { D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP }, { D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP },
    { D3DSAMP_MIPMAPLODBIAS, 0 }, { D3DSAMP_MAXMIPLEVEL, 0 }, { D3DSAMP_SRGBTEXTURE, FALSE },
};

static void picture_setStates(IDirect3DDevice9* device)
{
    for (size_t i = 0; i < sizeof(picture_renderStates) / sizeof(picture_renderStates[0]); i++)
        device->SetRenderState(picture_renderStates[i].state, picture_renderStates[i].value);
    for (size_t i = 0; i < sizeof(picture_stageStates) / sizeof(picture_stageStates[0]); i++)
        device->SetTextureStageState(picture_stageStates[i].stage, picture_stageStates[i].state, picture_stageStates[i].value);
    for (size_t i = 0; i < sizeof(picture_samplerStates) / sizeof(picture_samplerStates[0]); i++)
        device->SetSamplerState(0, picture_samplerStates[i].state, picture_samplerStates[i].value);
    device->SetPixelShader(NULL);
    device->SetVertexShader(NULL);
}

/** State block with all states set for the quad, to save and restore the engine values. */
static bool picture_createStateBlock(IDirect3DDevice9* device)
{
    if (picture_state)
        return true;

    D3DVIEWPORT9 viewport;
    device->GetViewport(&viewport);

    // Only the list of states is recorded, keep the engine state in case the driver applies them while recording
    IDirect3DStateBlock9* engineState = NULL;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &engineState)))
        return false;

    device->BeginStateBlock();
    picture_setStates(device);
    device->SetTexture(0, NULL);
    device->SetStreamSource(0, NULL, 0, 0);     // DrawPrimitiveUP resets stream 0
    device->SetViewport(&viewport);
    // The vertex declaration is saved separately in picture_saveState - a recorded SetFVF would restore FVF 0 instead of the engine declaration

    if (FAILED(device->EndStateBlock(&picture_state)))
        picture_state = NULL;

    engineState->Apply();
    engineState->Release();
    return picture_state != NULL;
}

/** Saves the engine values of all states changed for the quad. */
static void picture_saveState(IDirect3DDevice9* device)
{
    picture_state->Capture();
    device->GetVertexDeclaration(&picture_savedDecl);
    device->GetFVF(&picture_savedFVF);
}

/**
 * Restores the engine values of all states changed for the quad. The engine caches its states and does not set them again,
 * so everything must be exactly as before (a missing vertex declaration stops drawing of everything that uses it).
 */
static void picture_restoreState(IDirect3DDevice9* device)
{
    picture_state->Apply();
    if (picture_savedDecl) {
        device->SetVertexDeclaration(picture_savedDecl);
        picture_savedDecl->Release();
        picture_savedDecl = NULL;
    } else {
        device->SetFVF(picture_savedFVF);
    }
}

/** Creates the texture of the picture and copies the pixels into it. Tried once per device. */
static void picture_createTexture(IDirect3DDevice9* device, pictureData_t* picture)
{
    picture->textureFailed = true;

    // Managed: a copy is kept by Direct3D, so the texture survives a lost device. With the mipmaps made by the GPU
    // (a picture drawn smaller stays smooth), or without them if the GPU can not make them for this size.
    IDirect3DTexture9* texture = NULL;
    if (FAILED(device->CreateTexture(picture->width, picture->height, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, NULL)) &&
        FAILED(device->CreateTexture(picture->width, picture->height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, NULL)))
        return;

    D3DLOCKED_RECT rect;
    if (FAILED(texture->LockRect(0, &rect, NULL, 0))) {
        texture->Release();
        return;
    }
    size_t rowSize = (size_t)picture->width * 4;
    for (int y = 0; y < picture->height; y++)
        memcpy((uint8_t*)rect.pBits + (size_t)rect.Pitch * y, &picture->pixels[rowSize * y], rowSize);
    texture->UnlockRect(0);

    picture->texture = texture;
    picture->textureFailed = false;
}

/** Draws the picture into the rectangle of the render target (real pixels). */
static void picture_drawQuad(IDirect3DDevice9* device, pictureData_t* picture, int x, int y, int w, int h)
{
    if (!picture->texture && !picture->textureFailed)
        picture_createTexture(device, picture);
    if (!picture->texture || !picture_createStateBlock(device))
        return;

    picture_saveState(device);

    // The viewport can still be the one of the 3D scene
    D3DVIEWPORT9 viewport = { 0, 0, (DWORD)dx_targetWidth, (DWORD)dx_targetHeight, 0.0f, 1.0f };
    device->SetViewport(&viewport);
    picture_setStates(device);
    device->SetTexture(0, picture->texture);

    float x0 = (float)x, y0 = (float)y, x1 = (float)(x + w), y1 = (float)(y + h);
    float quad[4][6] = { // x, y, z, rhw, u, v (-0.5 maps the pixel centers to the texel centers)
        { x0 - 0.5f, y0 - 0.5f, 0, 1, 0, 0 },
        { x1 - 0.5f, y0 - 0.5f, 0, 1, 1, 0 },
        { x0 - 0.5f, y1 - 0.5f, 0, 1, 0, 1 },
        { x1 - 0.5f, y1 - 0.5f, 0, 1, 1, 1 },
    };
    device->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));

    picture_restoreState(device);
}

/** Releases the textures of the deleted pictures (picture_lock is held). */
static void picture_releaseUnusedTextures()
{
    for (IDirect3DTexture9* texture : picture_unusedTextures)
        texture->Release();
    picture_unusedTextures.clear();
}

/**
 * Releases all D3D objects, must be done before the device is destroyed (they are created again by the next draw).
 * Release callback of the renderer, may run on the render thread.
 */
static void picture_releaseResources()
{
    if (picture_state) { picture_state->Release(); picture_state = NULL; }

    std::lock_guard<std::mutex> lock(picture_lock);
    for (std::vector<pictureData_t*>* list : { &picture_all, &picture_retired }) {
        for (pictureData_t* picture : *list) {
            if (picture->texture) { picture->texture->Release(); picture->texture = NULL; }
            picture->textureFailed = false;
        }
    }
    picture_releaseUnusedTextures();
}


/** Backend function of our render command, called in the order of the commands after the collected quads were drawn. */
static void picture_cmd(const void* data)
{
    const PictureCmd* cmd = (const PictureCmd*)data;
    picture_drawQuad(d3d9_device, cmd->picture, cmd->x, cmd->y, cmd->w, cmd->h);
}

/** Backend function of the release command: releases the textures of the deleted pictures. */
static void picture_releaseCmd(const void* data)
{
    std::lock_guard<std::mutex> lock(picture_lock);
    picture_releaseUnusedTextures();
}



// ======================================================================================================
// Frontend
// ======================================================================================================

/**
 * Draws the picture into a rectangle of the 640x480 screen (placed by the aligns like a menu item).
 * The picture is stretched to the rectangle and blended by its alpha channel.
 */
void picture_draw(picture_t* picture, float x, float y, float w, float h, int horzAlign, int vertAlign)
{
    CalcScreenPlacement(&x, &y, &w, &h, horzAlign, vertAlign);

    // Whole pixels, so a picture drawn in its own size stays sharp
    int px = (int)lroundf(x);
    int py = (int)lroundf(y);
    int pw = (int)lroundf(w);
    int ph = (int)lroundf(h);
    if (pw < 1 || ph < 1 || pw > PICTURE_MAX_SCREEN_SIZE || ph > PICTURE_MAX_SCREEN_SIZE)
        return;

    PictureCmd* cmd = (PictureCmd*)renderer_addCmd(picture_cmdType, sizeof(PictureCmd));
    if (!cmd)
        return;
    cmd->picture = (pictureData_t*)picture; // every picture is made by picture_loadBmp
    cmd->x = px;
    cmd->y = py;
    cmd->w = pw;
    cmd->h = ph;
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called every frame on frame start. */
void picture_frame()
{
    // Pictures freed in the previous frames. Their last render commands were given to the backend at the end of
    // that frame - 2 frames later the render thread has finished it, nothing uses them anymore (renderer_getEndFrames).
    // Not R_SyncRenderThread: right after R_EndFrame it can wait for the render thread forever (see renderer_getEndFrames).
    std::lock_guard<std::mutex> lock(picture_lock);
    unsigned int endFrames = renderer_getEndFrames();
    for (size_t i = 0; i < picture_retired.size(); ) {
        pictureData_t* picture = picture_retired[i];
        if (endFrames - picture->freedEndFrames < 2) {
            i++;
            continue;
        }
        if (picture->texture)
            picture_unusedTextures.push_back(picture->texture);     // released by the backend (picture_endFrame)
        delete picture;
        picture_retired.erase(picture_retired.begin() + i);
    }
}

/** End frame callback of the renderer: the release command when there are textures to release. */
static void picture_endFrame()
{
    bool unused;
    {
        std::lock_guard<std::mutex> lock(picture_lock);
        unused = !picture_unusedTextures.empty();
    }
    if (unused)
        renderer_addCmd(picture_releaseCmdType, 4);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void picture_init()
{
    picture_cmdType = renderer_registerCmd(picture_cmd);
    picture_releaseCmdType = renderer_registerCmd(picture_releaseCmd);
    renderer_addEndFrameCallback(picture_endFrame);
    renderer_addReleaseCallback(picture_releaseResources);
}
