/*
 * X-ray backend (render thread with r_smp_backend): the players are marked in the stencil while the lit pass draws them,
 * then chams, the outline / glow mask and the health fill are drawn by the marks. See xray_internal.h for the parts.
 */

#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <string.h>

#include "shared.h"
#include "renderer.h"
#include "xray_internal.h"
#include "../shared/cod2_client.h"

#define XRAY_MAX_SURFS      4096

xray_settings_t xray_rb = {};       // the settings of the frame being drawn (xray_settingsCmd)

bool xray_hasStencil = false;       // the depth buffer of the last lit pass has 8 stencil bits (see xray_checkStencil)
static bool xray_depthBias = false; // the GPU supports D3DRS_DEPTHBIAS (checked when the state block is created)
static bool xray_blendMax = false;  // the GPU supports D3DBLENDOP_MAX (checked when the state block is created)
static bool xray_healthMarked = false;  // a hurt player was marked for the health fill in this lit pass
static bool xray_markPlayers = false;           // the lit pass is being drawn and the players are marked in the stencil
static bool xray_playersDrawn = false;          // a player was marked in this lit pass
static bool xray_maskUsesStencil = false;       // outline mask is made from the stencil marks (screen is not multisampled)
static bool xray_maskCleared = false;           // outline mask was cleared in this lit pass (multisampled screen)

renderer_stateBlock_t xray_state = {};          // engine values of the states changed by x-ray
static IDirect3DTexture9* xray_mask = NULL;     // player silhouettes for the outline
static IDirect3DTexture9* xray_blur[2] = {};    // the mask downsampled to 1/2 for the small and the big glow
static IDirect3DTexture9* xray_blurTemp[2] = {};// temporary textures for the gaussian blur
static IDirect3DTexture9* xray_fade = NULL;     // center fade: alpha by the distance from the texture center (the center is cg_xrayCenterFadeAlpha, the edge 1)
static float xray_fadeTextureAlpha = -1;        // cg_xrayCenterFadeAlpha the fade texture was made with
static bool xray_fadeQuad = false;              // quads are drawn with the fade texture coordinates in the 2nd stage
static UINT xray_maskWidth = 0;
static UINT xray_maskHeight = 0;



/** Releases the outline / glow textures. */
static void xray_releaseTextures() {
    if (xray_mask) { xray_mask->Release(); xray_mask = NULL; }
    for (int i = 0; i < 2; i++)
        if (xray_blur[i]) { xray_blur[i]->Release(); xray_blur[i] = NULL; }
    for (int i = 0; i < 2; i++)
        if (xray_blurTemp[i]) { xray_blurTemp[i]->Release(); xray_blurTemp[i] = NULL; }
}

/** Releases all D3D objects, must be done before the device is reset or destroyed. */
void xray_releaseResources() {
    renderer_stateRelease(&xray_state);
    if (xray_fade) { xray_fade->Release(); xray_fade = NULL; }
    xray_releaseTextures();
}

/** States recorded into the state block: all states set by x-ray, the values are only placeholders (the viewport is added by renderer_stateCreate). */
static void xray_recordStates(IDirect3DDevice9* device) {
    D3DRENDERSTATETYPE renderStates[] = {
        D3DRS_ZENABLE, D3DRS_ZFUNC, D3DRS_ZWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_ALPHATESTENABLE,
        D3DRS_STENCILENABLE, D3DRS_STENCILFUNC, D3DRS_STENCILREF, D3DRS_STENCILMASK, D3DRS_STENCILWRITEMASK,
        D3DRS_STENCILPASS, D3DRS_STENCILZFAIL, D3DRS_STENCILFAIL, D3DRS_TWOSIDEDSTENCILMODE, D3DRS_COLORWRITEENABLE,
        D3DRS_FOGENABLE, D3DRS_SPECULARENABLE, D3DRS_TEXTUREFACTOR, D3DRS_CULLMODE, D3DRS_FILLMODE, D3DRS_SCISSORTESTENABLE, D3DRS_DITHERENABLE, D3DRS_BLENDOP, D3DRS_DEPTHBIAS,
    };
    for (int i = 0; i < (int)(sizeof(renderStates) / sizeof(renderStates[0])); i++)
        device->SetRenderState(renderStates[i], 0);
    for (int stage = 0; stage < 2; stage++) {
        device->SetTextureStageState(stage, D3DTSS_COLOROP, D3DTOP_DISABLE);
        device->SetTextureStageState(stage, D3DTSS_COLORARG1, D3DTA_TFACTOR);
        device->SetTextureStageState(stage, D3DTSS_COLORARG2, D3DTA_TFACTOR);
        device->SetTextureStageState(stage, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        device->SetTextureStageState(stage, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
        device->SetTextureStageState(stage, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
        device->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, 0);
        device->SetTextureStageState(stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
    for (int sampler = 0; sampler < 2; sampler++) {
        device->SetSamplerState(sampler, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        device->SetSamplerState(sampler, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        device->SetSamplerState(sampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        device->SetSamplerState(sampler, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        device->SetSamplerState(sampler, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    }
    device->SetTexture(0, NULL);
    device->SetTexture(1, NULL);
    device->SetPixelShader(NULL);
    device->SetVertexShader(NULL);
    device->SetStreamSource(0, NULL, 0, 0);     // DrawPrimitiveUP resets stream 0
    device->SetIndices(NULL);
}

/** State block with all states set by x-ray, to save and restore the engine values. Checks the caps of the GPU when it is created. */
bool xray_createStateBlock(IDirect3DDevice9* device) {
    if (xray_state.block)
        return true;
    if (!renderer_stateCreate(&xray_state, device, xray_recordStates))
        return false;

    D3DCAPS9 caps;
    bool hasCaps = SUCCEEDED(device->GetDeviceCaps(&caps));
    xray_depthBias = hasCaps && (caps.RasterCaps & D3DPRASTERCAPS_DEPTHBIAS);
    xray_blendMax = hasCaps && (caps.PrimitiveMiscCaps & D3DPMISCCAPS_BLENDOP);
    return true;
}

/** Flat color without textures and shaders, works on both the shader and the fixed function (DX7) renderer. */
void xray_setFlatColor(IDirect3DDevice9* device) {
    device->SetPixelShader(NULL);
    device->SetTexture(0, NULL);
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
    device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
    device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device->SetRenderState(D3DRS_SPECULARENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device->SetRenderState(D3DRS_DITHERENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xf);
    device->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
    device->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
}

/** D3DRS_DEPTHBIAS takes the bits of the float. */
void xray_setDepthBias(IDirect3DDevice9* device, float bias) {
    DWORD value;
    memcpy(&value, &bias, sizeof(value));
    device->SetRenderState(D3DRS_DEPTHBIAS, value);
}

/** Texture stage 0 draws the texture multiplied by the texture factor (color and alpha). */
static void xray_setTextureModulate(IDirect3DDevice9* device) {
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
}

/**
 * True if the depth buffer has 8 stencil bits. The engine can also run with a depth buffer without stencil (D24X8, D16) or with
 * 1 bit (D15S1) - then the stencil test does nothing and everything tested by it would be drawn over the whole screen.
 */
bool xray_checkStencil(IDirect3DDevice9* device) {
    IDirect3DSurface9* depth = NULL;
    D3DSURFACE_DESC desc;
    if (FAILED(device->GetDepthStencilSurface(&depth)) || !depth)
        return false;
    bool ok = SUCCEEDED(depth->GetDesc(&desc));
    depth->Release();
    return ok && (desc.Format == D3DFMT_D24S8 || desc.Format == D3DFMT_D24FS8);
}

/** Quad without texture over the whole render target at the depth z (0..1), render states are set by the caller. */
void xray_drawDepthQuad(IDirect3DDevice9* device, float z) {
    IDirect3DSurface9* target = NULL;
    D3DSURFACE_DESC desc;
    if (FAILED(device->GetRenderTarget(0, &target)) || !target)
        return;
    bool ok = SUCCEEDED(target->GetDesc(&desc));
    target->Release();
    if (!ok)
        return;

    float w = (float)desc.Width, h = (float)desc.Height;
    float quad[4][4] = { // x, y, z, rhw
        { -0.5f,     -0.5f,     z, 1 },
        { w - 0.5f,  -0.5f,     z, 1 },
        { -0.5f,     h - 0.5f,  z, 1 },
        { w - 0.5f,  h - 0.5f,  z, 1 },
    };
    device->SetVertexShader(NULL);
    device->SetFVF(D3DFVF_XYZRHW);
    device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
}

/** Clears the stencil bits on the whole screen, the other bits are kept. */
void xray_clearStencil(IDirect3DDevice9* device, DWORD bits) {
    device->SetRenderState(D3DRS_ZENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
    device->SetRenderState(D3DRS_STENCILENABLE, TRUE);
    device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
    device->SetRenderState(D3DRS_STENCILREF, 0);
    device->SetRenderState(D3DRS_STENCILWRITEMASK, bits);
    device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE);
    xray_drawDepthQuad(device, 0);
    device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xf);
}

/** Quad over the whole render target of size w x h, texture coordinates moved by u, v (render states are set by the caller). */
static void xray_drawQuadSized(IDirect3DDevice9* device, float w, float h, float u, float v) {
    device->SetVertexShader(NULL);

    // Center fade: 2nd texture coordinates of the fade texture by the position on the screen (not moved by u, v). The texture covers the fade radius
    // around the screen center, the radius is in the 640x480 virtual space (aspect correct, 480 units high), clamped outside to the edge (alpha 1).
    if (xray_fadeQuad) {
        float scale = 480.0f / h / (2 * xray_rb.centerFadeRadius);  // texture units per pixel
        float u0 = 0.5f - w / 2 * scale, u1 = 0.5f + w / 2 * scale;
        float v0 = 0.5f - h / 2 * scale, v1 = 0.5f + h / 2 * scale;
        float quad[4][8] = { // x, y, z, rhw, u, v, fade u, fade v
            { -0.5f,     -0.5f,     0, 1, 0 + u, 0 + v, u0, v0 },
            { w - 0.5f,  -0.5f,     0, 1, 1 + u, 0 + v, u1, v0 },
            { -0.5f,     h - 0.5f,  0, 1, 0 + u, 1 + v, u0, v1 },
            { w - 0.5f,  h - 0.5f,  0, 1, 1 + u, 1 + v, u1, v1 },
        };
        device->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX2);
        device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
        return;
    }

    renderer_drawQuad(device, 0, 0, w, h, 0, 0 + u, 0 + v, 1 + u, 1 + v);
}

/** Quad over the whole screen. */
static void xray_drawQuad(IDirect3DDevice9* device, float u, float v) {
    xray_drawQuadSized(device, (float)xray_maskWidth, (float)xray_maskHeight, u, v);
}

/**
 * Draws the current texture (of size w x h) over the screen once in the middle and 8 times around in up to 3 rings.
 * Radius is in pixels of the texture, strength multiplies the color and alpha, 0 skips the ring.
 */
static void xray_drawRings(IDirect3DDevice9* device, UINT w, UINT h, float middle, float radius1, float strength1, float radius2, float strength2, float radius3, float strength3) {
    float dirs[8][2] = { {1,0}, {-1,0}, {0,1}, {0,-1}, {0.7f,0.7f}, {-0.7f,0.7f}, {0.7f,-0.7f}, {-0.7f,-0.7f} };
    float radius[4] = { 0, radius1, radius2, radius3 };
    float strength[4] = { middle, strength1, strength2, strength3 };

    for (int ring = 0; ring < 4; ring++) {
        if (strength[ring] <= 0)
            continue;
        device->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_COLORVALUE(strength[ring], strength[ring], strength[ring], strength[ring]));
        for (int i = 0; i < (ring == 0 ? 1 : 8); i++)
            xray_drawQuad(device, dirs[i][0] * radius[ring] / w, dirs[i][1] * radius[ring] / h);
    }
}

/** Creates the center fade texture (again when cg_xrayCenterFadeAlpha changed): color and alpha are the fade, it covers -1..1 of the fade radius. */
static bool xray_prepareFadeTexture(IDirect3DDevice9* device) {
    const int size = 128;
    float minAlpha = xray_rb.centerFadeAlpha;
    if (xray_fade && xray_fadeTextureAlpha == minAlpha)
        return true;
    if (xray_fade) { xray_fade->Release(); xray_fade = NULL; }

    if (FAILED(device->CreateTexture(size, size, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &xray_fade, NULL))) {
        xray_fade = NULL;
        return false;
    }
    D3DLOCKED_RECT rect;
    if (FAILED(xray_fade->LockRect(0, &rect, NULL, 0))) {
        xray_fade->Release();
        xray_fade = NULL;
        return false;
    }
    for (int y = 0; y < size; y++) {
        DWORD* row = (DWORD*)((char*)rect.pBits + y * rect.Pitch);
        for (int x = 0; x < size; x++) {
            // Texel center in -1..1, the edge texels are 1 (the texture is clamped outside)
            float dx = (x + 0.5f) / size * 2 - 1;
            float dy = (y + 0.5f) / size * 2 - 1;
            bool edge = x == 0 || y == 0 || x == size - 1 || y == size - 1;
            float alpha = edge ? 1.0f : xray_centerFade(sqrtf(dx * dx + dy * dy), minAlpha);
            row[x] = D3DCOLOR_COLORVALUE(alpha, alpha, alpha, alpha);
        }
    }
    xray_fade->UnlockRect(0);
    xray_fadeTextureAlpha = minAlpha;
    return true;
}

/** Turns on the center fade in the 2nd texture stage for the next quads: color and alpha are multiplied by the fade texture. */
static void xray_setCenterFade(IDirect3DDevice9* device, bool enable) {
    xray_fadeQuad = enable;
    if (enable) {
        device->SetTexture(1, xray_fade);
        device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_MODULATE);
        device->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        device->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
        device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        device->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        device->SetTextureStageState(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
        device->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
        device->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        device->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        device->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        device->SetSamplerState(1, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        device->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        device->SetSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    } else {
        device->SetTexture(1, NULL);
        device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    }
}

/** Backend: the center fade is on in the frame being drawn and its texture is ready. */
static bool xray_prepareCenterFade(IDirect3DDevice9* device) {
    return xray_rb.centerFadeRadius > 0 && xray_prepareFadeTexture(device);
}

/** Stencil test that passes where (stencil & mask) == ref, the stencil is not changed. */
static void xray_setStencilTest(IDirect3DDevice9* device, DWORD ref, DWORD mask) {
    device->SetRenderState(D3DRS_STENCILENABLE, TRUE);
    device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
    device->SetRenderState(D3DRS_STENCILREF, ref);
    device->SetRenderState(D3DRS_STENCILMASK, mask);
    device->SetRenderState(D3DRS_STENCILWRITEMASK, 0);
}

/** Updates the screen size, creates the outline mask texture with that size, returns true if the screen depth / stencil buffer can be used with it. */
static bool xray_prepareMask(IDirect3DDevice9* device, bool outline) {
    IDirect3DSurface9* screen = NULL;
    IDirect3DSurface9* depth = NULL;
    D3DSURFACE_DESC screenDesc, depthDesc;

    if (FAILED(device->GetRenderTarget(0, &screen)) || !screen)
        return false;
    bool hasDesc = SUCCEEDED(screen->GetDesc(&screenDesc));
    screen->Release();
    if (!hasDesc)
        return false;

    if (xray_maskWidth != screenDesc.Width || xray_maskHeight != screenDesc.Height) {
        xray_releaseTextures();
    }
    if (outline && !xray_mask && FAILED(device->CreateTexture(screenDesc.Width, screenDesc.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &xray_mask, NULL)))
        xray_mask = NULL;
    xray_maskWidth = screenDesc.Width;
    xray_maskHeight = screenDesc.Height;

    // The depth / stencil buffer can be used with the texture only when it's not multisampled
    bool compatible = false;
    if (SUCCEEDED(device->GetDepthStencilSurface(&depth))) {
        compatible = SUCCEEDED(depth->GetDesc(&depthDesc)) && depthDesc.MultiSampleType == D3DMULTISAMPLE_NONE &&
            depthDesc.Width >= screenDesc.Width && depthDesc.Height >= screenDesc.Height;
        depth->Release();
    }
    return compatible;
}

/** Switches drawing to the outline mask texture or back to the screen, keeps the viewport. */
static void xray_setMaskTarget(IDirect3DDevice9* device, bool mask, bool maskWithDepth, IDirect3DSurface9* screen, IDirect3DSurface9* depth) {
    D3DVIEWPORT9 viewport;
    device->GetViewport(&viewport);
    if (mask) {
        IDirect3DSurface9* surface = NULL;
        if (FAILED(xray_mask->GetSurfaceLevel(0, &surface)))
            return;
        device->SetRenderTarget(0, surface);
        device->SetDepthStencilSurface(maskWithDepth ? depth : NULL);
        surface->Release();
    } else {
        device->SetRenderTarget(0, screen);
        device->SetDepthStencilSurface(depth);
    }
    device->SetViewport(&viewport);
}

// Surfaces of tagged players and their entity numbers, while they are sorted
static GfxDrawSurf xray_sortSurfs[XRAY_MAX_SURFS];
static int xray_sortEntnums[XRAY_MAX_SURFS];

/** Moves surfaces of tagged players to the end of the list, so the players are drawn when all opaque world surfaces are in the depth buffer. */
static void xray_sortPlayersLast(GfxDrawSurf* drawSurfs, int count) {
    GfxDrawSurf* players = xray_sortSurfs;
    int* playerEntnums = xray_sortEntnums;
    int playerCount = 0;
    int otherCount = 0;

    for (int i = 0; i < count; i++) {
        // Entity index from the sort key (see R_DecomposeSort), 0x7fe and more = world
        uint32_t key = drawSurfs[i].sortKey;
        int entnum = (int)key >= 0 ? (key >> 4) & 0xfff : (key >> 19) & 0xfff;

        if (entnum < 0x7fe && (backEnd.entities[entnum].renderfx & RF_XRAY) && playerCount < XRAY_MAX_SURFS) {
            // Grouped by player (insertion keeps the original order inside a player). Skinned players are in world space, so the renderer
            // merges following surfaces with the same material of different players into one draw call - with one team for all of them.
            int j = playerCount++;
            while (j > 0 && playerEntnums[j - 1] > entnum) {
                players[j] = players[j - 1];
                playerEntnums[j] = playerEntnums[j - 1];
                j--;
            }
            players[j] = drawSurfs[i];
            playerEntnums[j] = entnum;
        } else {
            drawSurfs[otherCount++] = drawSurfs[i];
        }
    }
    memcpy(&drawSurfs[otherCount], players, playerCount * sizeof(GfxDrawSurf));
}

/**
 * Scissor rectangle of the health fill of the player: the rows of the screen under its health level (the point of the level over the origin projected
 * with the view and projection matrix of the scene). The cut is horizontal on the screen, so the fill goes from the bottom of the player up. False if
 * nothing is under the level on the screen or the point is behind the camera.
 */
static bool xray_healthScissor(IDirect3DDevice9* device, GfxEntity* ent, int level, RECT* rect) {
    const GfxViewParms* viewParms = backEnd.viewParms;
    D3DVIEWPORT9 viewport;
    if (!viewParms || FAILED(device->GetViewport(&viewport)))
        return false;

    // Row vector times the D3D view and projection matrix (players are skinned in world space)
    const float (*view)[4] = viewParms->viewMatrix.m;
    const float (*proj)[4] = viewParms->projectionMatrix.m;
    float point[3] = { ent->origin[0], ent->origin[1], ent->origin[2] + level * XRAY_HEALTH_UNIT };
    float v[4];
    for (int c = 0; c < 4; c++)
        v[c] = point[0] * view[0][c] + point[1] * view[1][c] + point[2] * view[2][c] + view[3][c];
    float clipY = v[0] * proj[0][1] + v[1] * proj[1][1] + v[2] * proj[2][1] + v[3] * proj[3][1];
    float clipW = v[0] * proj[0][3] + v[1] * proj[1][3] + v[2] * proj[2][3] + v[3] * proj[3][3];
    if (clipW <= 0)
        return false;

    // Rows from the level down to the bottom of the view
    float y = viewport.Y + (1.0f - clipY / clipW) * 0.5f * viewport.Height;
    LONG top = (LONG)viewport.Y;
    LONG bottom = (LONG)(viewport.Y + viewport.Height);
    if (y > top)
        top = y >= bottom ? bottom : (LONG)ceilf(y);
    rect->left = (LONG)viewport.X;
    rect->right = (LONG)(viewport.X + viewport.Width);
    rect->top = top;
    rect->bottom = bottom;
    return top < bottom;
}

/**
 * Called after a draw call of a player is drawn. Marks in the stencil where the player is visible (passes the depth test, also against
 * its own just written depth) and where it is hidden behind the world or players drawn before. The colors are drawn by these marks in xray_drawPlayersEnd.
 */
static void xray_markPlayer(GfxDrawPrimArgs* args, GfxEntity* ent, int team) {
    IDirect3DDevice9* device = d3d9_device;
    DWORD visibleBit = team == TEAM_ALLIES ? XRAY_STENCIL_VISIBLE_ALLIES : XRAY_STENCIL_VISIBLE_AXIS;
    DWORD hiddenBit = team == TEAM_ALLIES ? XRAY_STENCIL_HIDDEN_ALLIES : XRAY_STENCIL_HIDDEN_AXIS;

    if (!xray_createStateBlock(device))
        return;

    renderer_stateSave(&xray_state, device);
    xray_setFlatColor(device);

    // First player in this pass
    if (!xray_playersDrawn) {
        xray_playersDrawn = true;
        xray_maskUsesStencil = xray_prepareMask(device, xray_rb.mode & XRAY_MASK);
        xray_clearStencil(device, XRAY_STENCIL_ALL | (xray_rb.healthFill ? XRAY_STENCIL_HEALTH : 0));

        // Back to the vertex shader, declaration and stream of the player
        renderer_stateRestore(&xray_state, device);
        renderer_stateSave(&xray_state, device);
        xray_setFlatColor(device);
    }

    #define DRAW() device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, args->baseVertexIndex, args->minVertexIndex, args->numVertices, args->startIndex, args->primCount)

    device->SetRenderState(D3DRS_ZENABLE, TRUE);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
    device->SetRenderState(D3DRS_STENCILENABLE, TRUE);
    device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);

    // Visible pixels - moved closer to the camera by the hidden threshold, so a part only a little behind the world (feet in the ground) is visible.
    // The bias is in depth units (depth = 1 - zNear / distance), for the threshold in world units at the distance of the player it is zNear * threshold / distance^2.
    // The distance is the length of the origin in view space of the scene being drawn (the view matrix only rotates and moves).
    float bias = 0;
    const GfxViewParms* viewParms = backEnd.viewParms;
    if (xray_depthBias && xray_rb.hiddenThreshold > 0 && viewParms) {
        const float (*view)[4] = viewParms->viewMatrix.m;
        float distanceSquared = 0;
        for (int c = 0; c < 3; c++) {
            float v = ent->origin[0] * view[0][c] + ent->origin[1] * view[1][c] + ent->origin[2] * view[2][c] + view[3][c];
            distanceSquared += v * v;
        }
        if (distanceSquared > 1.0f)
            bias = -xray_rb.zNear * xray_rb.hiddenThreshold / distanceSquared;
    }
    xray_setDepthBias(device, bias);
    device->SetRenderState(D3DRS_STENCILREF, visibleBit);
    device->SetRenderState(D3DRS_STENCILWRITEMASK, visibleBit);
    device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE);
    device->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    DRAW();

    // Hidden pixels
    xray_setDepthBias(device, 0);
    device->SetRenderState(D3DRS_STENCILREF, hiddenBit);
    device->SetRenderState(D3DRS_STENCILWRITEMASK, hiddenBit);
    device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
    device->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_REPLACE);
    DRAW();

    // Health fill of a hurt player - the whole silhouette (also behind walls) under its health level, cut by the scissor rectangle.
    // The fill is drawn by this mark in xray_drawPlayersEnd.
    int healthLevel = (int)(((uint32_t)ent->renderfx >> RF_XRAY_HEALTH_SHIFT) & RF_XRAY_HEALTH_MASK);
    RECT healthRect;
    if (healthLevel && xray_healthScissor(device, ent, healthLevel, &healthRect)) {
        RECT savedRect;
        bool hasSavedRect = SUCCEEDED(device->GetScissorRect(&savedRect));
        device->SetScissorRect(&healthRect);
        device->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
        device->SetRenderState(D3DRS_ZENABLE, FALSE);
        device->SetRenderState(D3DRS_STENCILREF, XRAY_STENCIL_HEALTH);
        device->SetRenderState(D3DRS_STENCILWRITEMASK, XRAY_STENCIL_HEALTH);
        device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE);
        device->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
        DRAW();
        device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        if (hasSavedRect)
            device->SetScissorRect(&savedRect);
        xray_healthMarked = true;
    }

    // Multisampled screen - the mask texture can not use the stencil, the whole player silhouette is drawn into it (visible parts too)
    if ((xray_rb.mode & XRAY_MASK) && !xray_maskUsesStencil && xray_mask) {
        IDirect3DSurface9* screen = NULL;
        IDirect3DSurface9* depth = NULL;
        device->GetRenderTarget(0, &screen);
        device->GetDepthStencilSurface(&depth);

        xray_setFlatColor(device);
        device->SetRenderState(D3DRS_ZENABLE, FALSE);
        device->SetRenderState(D3DRS_TEXTUREFACTOR, xray_rb.teamColor[team]);
        xray_setMaskTarget(device, true, false, screen, depth);
        if (!xray_maskCleared) {
            device->Clear(0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
            xray_maskCleared = true;
        }
        DRAW();
        xray_setMaskTarget(device, false, false, screen, depth);

        if (screen) screen->Release();
        if (depth) depth->Release();
    }

    #undef DRAW

    renderer_stateRestore(&xray_state, device);
}

/**
 * Gaussian blur of the glow texture (0 = small glow, 1 = big glow, both 1/2 of the screen): horizontal pass into a temporary texture and vertical pass back.
 * Fixed function: the texture is added 7 times moved by -3..3 texels * spread with gaussian weights. Leaves the render target set to the texture.
 */
static bool xray_blurLevel(IDirect3DDevice9* device, int level, int spread) {
    static const float weights[4] = { 0.216f, 0.191f, 0.131f, 0.070f }; // sigma 2 texels, sum of -3..3 is 1
    UINT w = xray_maskWidth >> 1;
    UINT h = xray_maskHeight >> 1;

    if (!xray_blurTemp[level] && FAILED(device->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &xray_blurTemp[level], NULL)))
        xray_blurTemp[level] = NULL;
    if (!xray_blurTemp[level])
        return false;

    device->SetDepthStencilSurface(NULL);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    xray_setTextureModulate(device);

    for (int pass = 0; pass < 2; pass++) {
        IDirect3DTexture9* from = pass == 0 ? xray_blur[level] : xray_blurTemp[level];
        IDirect3DTexture9* to = pass == 0 ? xray_blurTemp[level] : xray_blur[level];
        IDirect3DSurface9* surface = NULL;
        if (FAILED(to->GetSurfaceLevel(0, &surface)))
            return false;
        device->SetTexture(0, NULL); // a texture can not be drawn into while it's bound
        device->SetRenderTarget(0, surface);
        device->Clear(0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
        device->SetTexture(0, from);
        for (int k = -3; k <= 3; k++) {
            float weight = weights[k < 0 ? -k : k];
            device->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_COLORVALUE(weight, weight, weight, weight));
            xray_drawQuadSized(device, (float)w, (float)h, pass == 0 ? (float)(k * spread) / w : 0, pass == 1 ? (float)(k * spread) / h : 0);
        }
        surface->Release();
    }

    device->SetTexture(0, NULL);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    return true;
}

/**
 * Glow textures from the mask: downsampled to 1/2 of the screen into the small and the big glow texture, then gaussian blur.
 * Leaves the render target set to a glow texture, the caller puts back the screen. False if the textures can not be made.
 */
static bool xray_makeGlow(IDirect3DDevice9* device) {
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    device->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_COLORVALUE(0.25f, 0.25f, 0.25f, 0.25f));
    xray_setTextureModulate(device);

    // Maximum instead of average if the GPU supports it, so thin or small (far, low LOD) players have the same glow as big ones
    if (xray_blendMax) {
        device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_MAX);
        device->SetRenderState(D3DRS_TEXTUREFACTOR, 0xffffffff);
        device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    }

    IDirect3DTexture9* source = xray_mask;
    int levels = 0;
    UINT w = xray_maskWidth >> 1;
    UINT h = xray_maskHeight >> 1;
    for (int i = 0; i < 2; i++) {
        IDirect3DSurface9* surface = NULL;
        if (!xray_blur[i] && FAILED(device->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &xray_blur[i], NULL)))
            xray_blur[i] = NULL;
        if (!xray_blur[i] || FAILED(xray_blur[i]->GetSurfaceLevel(0, &surface)))
            break;
        device->SetTexture(0, NULL); // a texture can not be drawn into while it's bound
        device->SetRenderTarget(0, surface); // viewport is set to the whole texture
        device->SetDepthStencilSurface(NULL);
        device->Clear(0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
        device->SetTexture(0, source);

        if (xray_blendMax) {
            // Maximum of 4x4 mask texels (16 point samples at -1.5 .. 1.5 mask texels) - thin parts stay at full strength
            // and are a little thicker. The big glow is an exact copy of the small one.
            int taps = i == 0 ? 4 : 1;
            for (int x = 0; x < taps; x++) {
                for (int y = 0; y < taps; y++) {
                    float u = i == 0 ? (x - 1.5f) / (w * 2) : 0;
                    float v = i == 0 ? (y - 1.5f) / (h * 2) : 0;
                    xray_drawQuadSized(device, (float)w, (float)h, u, v);
                }
            }
        } else {
            // Average of 4x4 mask texels - 4 linear samples moved by 1 mask texel, each averaging 2x2 (only 2x2 would flicker when moving).
            // The big glow is a copy of the small one (softened a little by the same samples).
            for (int s = 0; s < 4; s++) {
                float u = (s & 1 ? 1.0f : -1.0f) / (w * 2);
                float v = (s & 2 ? 1.0f : -1.0f) / (h * 2);
                xray_drawQuadSized(device, (float)w, (float)h, u, v);
            }
        }
        surface->Release();
        source = xray_blur[i];
        levels++;
    }

    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);

    // Small light glow blurred twice, big glow twice and then once with the samples spread to every 2nd texel (wider)
    return levels == 2 &&
        xray_blurLevel(device, 0, 1) && xray_blurLevel(device, 0, 1) &&
        xray_blurLevel(device, 1, 1) && xray_blurLevel(device, 1, 1) && xray_blurLevel(device, 1, 2);
}

/**
 * Draws the outline / glow of the mask over the screen. With the stencil marks the mask is made of the hidden and / or the visible parts of players,
 * otherwise (multisampled screen) it was drawn already with the whole players. Fade = the center fade (for hidden players).
 */
static void xray_drawMask(IDirect3DDevice9* device, IDirect3DSurface9* screen, IDirect3DSurface9* depth, bool hidden, bool visible, bool fade) {
    xray_setFlatColor(device);
    device->SetRenderState(D3DRS_ZENABLE, FALSE);

    // Mask texture with the hidden parts in team color and / or the visible parts, made from the stencil marks
    if (xray_maskUsesStencil) {
        static const DWORD hiddenBits[2] = { XRAY_STENCIL_HIDDEN_AXIS, XRAY_STENCIL_HIDDEN_ALLIES };
        static const DWORD visibleBits[2] = { XRAY_STENCIL_VISIBLE_AXIS, XRAY_STENCIL_VISIBLE_ALLIES };
        D3DCOLOR colors[2] = { xray_rb.teamColor[TEAM_AXIS], xray_rb.teamColor[TEAM_ALLIES] };
        xray_setMaskTarget(device, true, true, screen, depth);
        device->Clear(0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
        for (int i = 0; i < 2; i++) {
            device->SetRenderState(D3DRS_TEXTUREFACTOR, colors[i]);
            if (hidden) {
                xray_setStencilTest(device, hiddenBits[i], hiddenBits[i] | XRAY_STENCIL_VISIBLE);
                xray_drawQuad(device, 0, 0);
            }
            if (visible) {
                xray_setStencilTest(device, visibleBits[i], visibleBits[i]);
                xray_drawQuad(device, 0, 0);
            }
        }
        xray_setMaskTarget(device, false, true, screen, depth);
    }

    device->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    device->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);

    // Glow is drawn from a blurred mask
    bool glow = false;
    if (xray_rb.mode & XRAY_GLOW) {
        D3DVIEWPORT9 viewport;
        device->GetViewport(&viewport);
        glow = xray_makeGlow(device);
        device->SetRenderTarget(0, screen);
        device->SetDepthStencilSurface(depth);
        device->SetViewport(&viewport);
    }

    // The mask drawn over the screen, only where no player is.
    // The mask is premultiplied (team color * coverage on transparent black), so it's blended as one + (1 - alpha).
    xray_setTextureModulate(device);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    xray_setStencilTest(device, 0, XRAY_STENCIL_ALL);
    xray_setCenterFade(device, fade);

    if (glow) {
        // The blur spreads the mask, so it's amplified: texture * factor * 4 (big glow), * 2 (small glow)
        float bigIntensity = xray_rb.glowIntensity / 4;
        float smallIntensity = xray_rb.glowCoreIntensity / 2;

        // Big glow in team color, drawn twice to be denser
        device->SetTexture(0, xray_blur[1]);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE4X);
        device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE4X);
        device->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_COLORVALUE(bigIntensity, bigIntensity, bigIntensity, bigIntensity));
        xray_drawQuad(device, 0, 0);
        xray_drawQuad(device, 0, 0);

        // Small glow added on top - team color added to team color is lighter (blue + blue = light blue)
        device->SetTexture(0, xray_blur[0]);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE2X);
        device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE2X);
        device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        device->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_COLORVALUE(smallIntensity, smallIntensity, smallIntensity, smallIntensity));
        xray_drawQuad(device, 0, 0);
    } else {
        // Outline: 2 rings in screen pixels around the sharp mask, opaque and half transparent
        device->SetTexture(0, xray_mask);
        xray_drawRings(device, xray_maskWidth, xray_maskHeight, 0, xray_rb.outlineWidth, 1.0f, xray_rb.outlineWidth * 2, 0.5f, 0, 0);
    }

    xray_setCenterFade(device, false);
}

/**
 * Health fill: the color over the parts of hurt players under their health level (marked by xray_markPlayer). Like the outline / glow: the hidden parts,
 * faded near the screen center, and the visible parts only with cg_xrayVisible* of the state.
 */
static void xray_drawHealth(IDirect3DDevice9* device) {
    xray_setFlatColor(device);
    device->SetRenderState(D3DRS_ZENABLE, FALSE);
    device->SetRenderState(D3DRS_TEXTUREFACTOR, xray_rb.healthColor);
    // The color is premultiplied by its alpha, the center fade multiplies both
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);

    // Hidden parts: under the health level and no player visible there
    bool fade = xray_prepareCenterFade(device);
    xray_setStencilTest(device, XRAY_STENCIL_HEALTH, XRAY_STENCIL_HEALTH | XRAY_STENCIL_VISIBLE);
    xray_setCenterFade(device, fade);
    xray_drawQuad(device, 0, 0);
    xray_setCenterFade(device, false);

    // Visible parts: under the health level and a player of any team visible there (each pixel once)
    if (xray_rb.visibleParts) {
        static const DWORD visible[3] = { XRAY_STENCIL_VISIBLE_ALLIES, XRAY_STENCIL_VISIBLE_AXIS, XRAY_STENCIL_VISIBLE };
        for (int i = 0; i < 3; i++) {
            xray_setStencilTest(device, XRAY_STENCIL_HEALTH | visible[i], XRAY_STENCIL_HEALTH | XRAY_STENCIL_VISIBLE);
            xray_drawQuad(device, 0, 0);
        }
    }

    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
}

/** Called after all players are drawn. Draws chams and outline by the stencil marks, then clears the marks. */
static void xray_drawPlayersEnd() {
    IDirect3DDevice9* device = d3d9_device;

    if (!xray_createStateBlock(device))
        return;

    renderer_stateSave(&xray_state, device);
    xray_setFlatColor(device);
    device->SetRenderState(D3DRS_ZENABLE, FALSE);

    // Chams - team color where a player is hidden and no player is visible
    if (xray_rb.mode & XRAY_CHAMS) {
        xray_setStencilTest(device, XRAY_STENCIL_HIDDEN_AXIS, XRAY_STENCIL_HIDDEN_AXIS | XRAY_STENCIL_VISIBLE);
        device->SetRenderState(D3DRS_TEXTUREFACTOR, xray_rb.teamColor[TEAM_AXIS]);
        xray_drawQuad(device, 0, 0);
        xray_setStencilTest(device, XRAY_STENCIL_HIDDEN_ALLIES, XRAY_STENCIL_HIDDEN_ALLIES | XRAY_STENCIL_VISIBLE);
        device->SetRenderState(D3DRS_TEXTUREFACTOR, xray_rb.teamColor[TEAM_ALLIES]);
        xray_drawQuad(device, 0, 0);
    }

    if ((xray_rb.mode & XRAY_MASK) && xray_mask) {
        IDirect3DSurface9* screen = NULL;
        IDirect3DSurface9* depth = NULL;
        device->GetRenderTarget(0, &screen);
        device->GetDepthStencilSurface(&depth);

        // The center fade is only for the hidden parts, so the visible parts (cg_xrayVisible* of the state) are drawn separately without it
        bool fade = xray_prepareCenterFade(device);
        if (fade && xray_rb.visibleParts && xray_maskUsesStencil) {
            xray_drawMask(device, screen, depth, false, true, false);
            xray_drawMask(device, screen, depth, true, false, true);
        } else {
            xray_drawMask(device, screen, depth, true, xray_rb.visibleParts, fade);
        }

        if (screen) screen->Release();
        if (depth) depth->Release();
    }

    // Health fill over the inside of hurt players (over the chams too), the outline / glow is drawn only outside of players
    if (xray_healthMarked)
        xray_drawHealth(device);

    xray_setFlatColor(device);
    xray_clearStencil(device, XRAY_STENCIL_ALL | (xray_healthMarked ? XRAY_STENCIL_HEALTH : 0));
    xray_healthMarked = false;

    renderer_stateRestore(&xray_state, device);
}



// ======================================================================================================
// Hooks in the renderer DLL (installed by xray_rendered)
// ======================================================================================================

// 10008600 (gfx)    int32_t R_FilterEntityIntoCells_r(void* node, int32_t entnum, float* mins, float* maxs)
int R_FilterEntityIntoCells_r(void* node, int entnum, float* mins, float* maxs)
{
    // CoD2x: Players are not culled by portals, otherwise they disappear when their cell is not visible
    // -1 = not in any cell, the model is drawn right away
    if (sceneEntities[entnum].renderfx & RF_XRAY) {
        return -1;
    }
    // CoD2x: End

    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), (gfx_module_addr + 0x00008600), 4, PUSH(node), PUSH(entnum), PUSH(mins), PUSH(maxs));
    return ret;
}


// 1002f850 (gfx)    void RB_RenderDrawSurfList(struct GfxDrawSurf* drawSurfs @ eax, int32_t count @ ecx, int32_t technique, int32_t order)
static void RB_RenderDrawSurfList(GfxDrawSurf* drawSurfs, int count, int technique, int order)
{
    // CoD2x: Safety - the head info test of the 2D drawing never stays on in the 3D scene
    xray_headDepthReset();
    // CoD2x: End

    // CoD2x: Players are marked in the stencil in the lit pass for chams and outline (only with an 8 bit stencil buffer).
    // They are drawn last, the marks need the whole world in the depth buffer.
    if (technique == TECHNIQUE_LIT)
        xray_hasStencil = xray_checkStencil(d3d9_device);
    xray_markPlayers = technique == TECHNIQUE_LIT && xray_hasStencil && (xray_rb.mode & (XRAY_CHAMS | XRAY_MASK));
    if (xray_markPlayers && order == 0)
        xray_sortPlayersLast(drawSurfs, count);
    xray_playersDrawn = false;
    xray_maskCleared = false;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x0002f850), 2, EAX(drawSurfs), ECX(count), PUSH(technique), PUSH(order));

    // CoD2x: Chams and outline of the players drawn in this pass
    xray_markPlayers = false;
    if (xray_playersDrawn)
        xray_drawPlayersEnd();
    // CoD2x: End
}

void RB_RenderDrawSurfList_Win32(int technique, int order) {
    GfxDrawSurf* drawSurfs;
    int count;
    ASM( movr, drawSurfs, "eax" );
    ASM( movr, count, "ecx" );

    RB_RenderDrawSurfList(drawSurfs, count, technique, order);
}


// 10038a70 (gfx)    void R_DrawIndexedPrimitive(struct GfxDrawPrimArgs* args @ esi)
static void R_DrawIndexedPrimitive(GfxDrawPrimArgs* args)
{
    // Call the original function
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x00038a70), 0, ESI(args));

    // CoD2x: Mark visible and hidden parts of players in the lit pass for chams and outline.
    // After the draw, because materials can write the stencil too and would overwrite the marks.
    GfxEntity* ent = backEnd.currentEntity;
    if (xray_markPlayers && ent && (ent->renderfx & RF_XRAY)) {
        xray_markPlayer(args, ent, (ent->renderfx >> RF_XRAY_TEAM_SHIFT) & 3);
    }
    // CoD2x: End
}

void R_DrawIndexedPrimitive_Win32() {
    GfxDrawPrimArgs* args;
    ASM( movr, args, "esi" );

    R_DrawIndexedPrimitive(args);
}
