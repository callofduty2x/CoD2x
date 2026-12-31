/*
 * Film tweaks - color adjustment of the 3D scene, like r_filmTweak* in CoD4.
 *
 * Cvars (archived, applied live, the defaults change nothing):
 *   r_filmTweakEnable          0/1         master switch, 1 by default so a change of the values below is visible immediately
 *   r_filmTweakContrast        0 .. 4      1 = unchanged, contrast around the middle grey: (c - 0.5) * contrast + 0.5
 *   r_filmTweakBrightness     -1 .. 1      0 = unchanged, added to the color
 *   r_filmTweakGamma         0.5 .. 2      1 = unchanged, pow(c, 1 / gamma), bigger = brighter shadows
 *   r_filmTweakSaturation      0 .. 2      1 = unchanged, 0 = grey, 2 = doubled - the world
 *   r_filmTweakSkySaturation   0 .. 2      the same for the sky
 *   r_filmTweakColor           vec3 0 .. 2 multipliers of red, green and blue
 *   r_filmTweakDarkTint        vec3 0 .. 2 color multiplier of dark pixels, blended by the brightness of the pixel
 *   r_filmTweakLightTint       vec3 0 .. 2 to the light tint for bright pixels (like CoD4)
 * Example: pixel 0.40 0.30 0.20 with contrast 1.2, brightness 0.05 and saturation 0.5:
 *   contrast + brightness 0.43 0.31 0.19, luminance 0.332, saturation 0.381 0.321 0.261
 *
 * How it works (renderer DLL gfx_d3d_mp_x86_s.dll):
 *   - After the frontend R_RenderScene (scene callback of renderer.cpp) we add our render command (renderer_addCmd).
 *     Render commands run in order in the backend, so ours runs after the whole scene (sky, world, effects, DX9 glow and
 *     sun flare) and before the HUD, console and menus that are added later.
 *   - The backend function copies the back buffer to a texture with StretchRect (also resolves MSAA) and draws it back over the
 *     scene viewport with our ps_2_0 shader (filmtweak.hlsl). Both DX9 and DX7 (r_rendererPreference) use the same IDirect3DDevice9,
 *     DX7 only selects other material techniques of the game, so both go through exactly the same code.
 *   - Sky vs world: the scene is cleared to depth 1.0, the sky is drawn first and does not write depth (TECHNIQUE_SKY = 1), the world
 *     is drawn after it. So the pixels that still have depth 1.0 at the end show the sky. The quad is drawn at depth 1.0 twice: with
 *     the depth test LESSEQUAL only on the sky pixels with the sky saturation, with GREATER on the world with the world saturation.
 *     (Marking the sky in stencil would not work - the sky is drawn before the world, the marks would stay under the world too.)
 *   - All values are computed in the frontend and stored in the command, the backend reads only the command.
 *   - The D3D objects are released before the device is reset or destroyed (release callback of renderer.cpp).
 *   - When everything is neutral, or r_filmTweakEnable is 0, no command is added (zero cost).
 *
 * Warning: values that turn most of the picture into one color (brightness 1 = a white screen) are allowed, but the
 * player is told - a line in Options - Graphics - Filmtweaks (ui_filmTweakWarning), in the console and a banner in
 * the middle of the screen for 10 seconds when a map starts with such values (filmtweak_checkValues, filmtweak_drawBanner).
 *
 * r_gamma (game cvar, 0.5 .. 3, 1 = unchanged) uses the same pass over the whole frame:
 *   - The game sets r_gamma as the hardware gamma ramp of the device (RB_EndFrame -> RB_SetGammaRamp). That works only in
 *     fullscreen, changes the whole monitor and stays changed when the game crashes. CoD2x keeps the hardware ramp identity
 *     and before the frontend R_EndFrame (end frame callback of renderer.cpp, after all drawing) adds our command with only
 *     the gamma as the last command of the frame, so it covers the scene, HUD, menus and console - in fullscreen and windowed
 *     mode, without touching the monitor. Screenshots include it, as they read the back buffer after the commands.
 *   Example: r_gamma 1.5, pixel 0.20 -> pow(0.20, 1 / 1.5) = 0.34, pixel 0.80 -> 0.86 (dark parts get brighter the most).
 */

#include "filmtweak.h"

#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "hook.h"
#include "drawing.h"
#include "renderer.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_math.h"
#include "../shared/cod2_menu.h"
#include "filmtweak_ps.h"


dvar_t* r_filmTweakEnable;
dvar_t* r_filmTweakContrast;
dvar_t* r_filmTweakBrightness;
dvar_t* r_filmTweakGamma;
dvar_t* r_filmTweakSaturation;
dvar_t* r_filmTweakSkySaturation;
dvar_t* r_filmTweakColor;
dvar_t* r_filmTweakDarkTint;
dvar_t* r_filmTweakLightTint;
static dvar_t* ui_filmTweakWarning; // 1 = the values turn most of the picture into one color, for the menu (not saved)



// ======================================================================================================
// Engine
// ======================================================================================================

// 10033fd5  e866ccffff  call RB_SetGammaRamp   (in RB_EndFrame, when r_gamma or r_ignorehwgamma changed, the only call in use)
#define FILMTWEAK_GAMMARAMP_CALL 0x00033fd5
#define FILMTWEAK_GAMMARAMP_FUNC 0x00030c40



// ======================================================================================================
// Render command
// ======================================================================================================

// Shader constants of one pass, registers c0 .. c4 of filmtweak.hlsl
struct filmtweak_constants_t {
    float contrast[4];      // c0 xyz = contrast
    float bias[4];          // c1 xyz = brightness + 0.5 - 0.5 * contrast
    float tintDark[4];      // c2 xyz = dark tint * color multipliers
    float tintDelta[4];     // c3 xyz = (light tint - dark tint) * color multipliers
    float params[4];        // c4 x = saturation, y = 1 / gamma
};

struct filmtweak_cmdData_t {
    int32_t x, y, width, height;        // viewport of the scene in pixels (refdef)
    int32_t splitSky;       // 1 = separate passes for the sky and the world, 0 = one pass with the world constants
    filmtweak_constants_t world;
    filmtweak_constants_t sky;
};

static int filmtweak_cmdType = -1;             // our render command (renderer_registerCmd)
static unsigned int filmtweak_patchedGfx = 0;   // gfx_module_addr the gamma ramp hook is in, 0 = none

// D3D objects, released before the device is reset or destroyed
static IDirect3DTexture9* filmtweak_texture = NULL;     // copy of the back buffer
static UINT filmtweak_textureWidth = 0;
static UINT filmtweak_textureHeight = 0;
static D3DFORMAT filmtweak_textureFormat = D3DFMT_UNKNOWN;
static IDirect3DPixelShader9* filmtweak_shader = NULL;
static renderer_stateBlock_t filmtweak_state = {};     // engine values of the states we change
static int filmtweak_supported = -1;            // -1 = not checked yet, 0 = the GPU has no pixel shader 2.0, 1 = ok
static bool filmtweak_failureShown = false;
static bool filmtweak_hwGammaRamp = false;      // the hardware ramp has r_gamma (the shader pass is not available)
static const char* volatile filmtweak_failureReason = NULL; // failure to print on the main thread (static string)

// Banner of the warning, shown when a map starts with such values
#define FILMTWEAK_BANNER_TIME 10000             // ms
#define FILMTWEAK_BANNER_FADE 1000              // ms, the end of the time
static int filmtweak_bannerEndTime = 0;         // com_frameTime the banner ends at, 0 = not shown
static bool filmtweak_wasInGame = false;        // the client was in the game in the last frame

static const float filmtweak_one[3] = { 1, 1, 1 };


/** Releases all D3D objects, must be done before the device is reset or destroyed. */
static void filmtweak_releaseResources() {
    if (filmtweak_texture) { filmtweak_texture->Release(); filmtweak_texture = NULL; }
    if (filmtweak_shader) { filmtweak_shader->Release(); filmtweak_shader = NULL; }
    renderer_stateRelease(&filmtweak_state);
    filmtweak_textureWidth = 0;
    filmtweak_textureHeight = 0;
    filmtweak_textureFormat = D3DFMT_UNKNOWN;
    filmtweak_supported = -1;
}

/** Prints the reason once and turns the pass off until the device is created again. */
static void filmtweak_fail(const char* reason) {
    filmtweak_supported = 0;
    // r_gamma falls back to the hardware gamma ramp of the game (RB_SetGammaRamp on the next RB_EndFrame)
    if (r_gamma && !filmtweak_hwGammaRamp)
        r_gamma->modified = true;
    if (filmtweak_failureShown)
        return;
    filmtweak_failureShown = true;
    // Called by the backend, maybe on the render thread - Com_Printf is not thread safe, printed by filmtweak_frame
    filmtweak_failureReason = reason;
}

// Render states of the pass (ZENABLE and ZFUNC are changed per quad), also the states saved and restored by the state block
static const struct { D3DRENDERSTATETYPE state; DWORD value; } filmtweak_renderStates[] = {
    { D3DRS_ZENABLE, D3DZB_FALSE }, { D3DRS_ZFUNC, D3DCMP_ALWAYS }, { D3DRS_ZWRITEENABLE, FALSE },
    { D3DRS_ALPHABLENDENABLE, FALSE }, { D3DRS_ALPHATESTENABLE, FALSE },
    { D3DRS_STENCILENABLE, FALSE }, { D3DRS_TWOSIDEDSTENCILMODE, FALSE },
    { D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE },
    { D3DRS_FOGENABLE, FALSE }, { D3DRS_CULLMODE, D3DCULL_NONE }, { D3DRS_FILLMODE, D3DFILL_SOLID },
    { D3DRS_SCISSORTESTENABLE, FALSE }, { D3DRS_SRGBWRITEENABLE, FALSE },
    { D3DRS_DEPTHBIAS, 0 }, { D3DRS_SLOPESCALEDEPTHBIAS, 0 }, { D3DRS_CLIPPLANEENABLE, 0 },
};

// Sampler states of the screen copy in sampler 0 (pixel exact)
static const struct { D3DSAMPLERSTATETYPE state; DWORD value; } filmtweak_samplerStates[] = {
    { D3DSAMP_MINFILTER, D3DTEXF_POINT }, { D3DSAMP_MAGFILTER, D3DTEXF_POINT }, { D3DSAMP_MIPFILTER, D3DTEXF_NONE },
    { D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP }, { D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP }, { D3DSAMP_SRGBTEXTURE, FALSE },
};

static void filmtweak_setPassStates(IDirect3DDevice9* device) {
    for (size_t i = 0; i < sizeof(filmtweak_renderStates) / sizeof(filmtweak_renderStates[0]); i++)
        device->SetRenderState(filmtweak_renderStates[i].state, filmtweak_renderStates[i].value);
    for (size_t i = 0; i < sizeof(filmtweak_samplerStates) / sizeof(filmtweak_samplerStates[0]); i++)
        device->SetSamplerState(0, filmtweak_samplerStates[i].state, filmtweak_samplerStates[i].value);
}

/** States recorded into the state block: all states set by the pass (the viewport is added by renderer_stateCreate). */
static void filmtweak_recordStates(IDirect3DDevice9* device) {
    filmtweak_setPassStates(device);
    device->SetTexture(0, NULL);
    device->SetPixelShader(NULL);
    device->SetVertexShader(NULL);
    float zero[5][4] = {};
    device->SetPixelShaderConstantF(0, &zero[0][0], 5);   // the engine may cache its constants too
    device->SetStreamSource(0, NULL, 0, 0);     // DrawPrimitiveUP resets stream 0
}

/** Creates the shader, the state block and the texture of the size and format of the render target. */
static bool filmtweak_prepareResources(IDirect3DDevice9* device, const D3DSURFACE_DESC* targetDesc) {
    if (filmtweak_supported == 0)
        return false;

    if (filmtweak_supported == -1) {
        D3DCAPS9 caps;
        if (FAILED(device->GetDeviceCaps(&caps)) || caps.PixelShaderVersion < D3DPS_VERSION(2, 0)) {
            filmtweak_fail("the graphics card does not support pixel shader 2.0");
            return false;
        }
        filmtweak_supported = 1;
    }

    if (!filmtweak_shader && FAILED(device->CreatePixelShader((const DWORD*)filmtweak_psBytecode, &filmtweak_shader))) {
        filmtweak_shader = NULL;
        filmtweak_fail("the pixel shader could not be created");
        return false;
    }

    if (!renderer_stateCreate(&filmtweak_state, device, filmtweak_recordStates)) {
        filmtweak_fail("the state block could not be created");
        return false;
    }

    if (filmtweak_texture && (filmtweak_textureWidth != targetDesc->Width || filmtweak_textureHeight != targetDesc->Height ||
                              filmtweak_textureFormat != targetDesc->Format)) {
        filmtweak_texture->Release();
        filmtweak_texture = NULL;
    }
    if (!filmtweak_texture) {
        if (FAILED(device->CreateTexture(targetDesc->Width, targetDesc->Height, 1, D3DUSAGE_RENDERTARGET, targetDesc->Format,
                                         D3DPOOL_DEFAULT, &filmtweak_texture, NULL))) {
            filmtweak_texture = NULL;
            filmtweak_fail("the screen copy texture could not be created");
            return false;
        }
        filmtweak_textureWidth = targetDesc->Width;
        filmtweak_textureHeight = targetDesc->Height;
        filmtweak_textureFormat = targetDesc->Format;
    }

    // The pass works again (after a reset) - put the hardware ramp back to identity, r_gamma is applied by the pass
    if (filmtweak_hwGammaRamp && r_gamma)
        r_gamma->modified = true;

    return true;
}

/**
 * Quad over the rectangle of the render target of size w x h, with the texture coordinates of the same pixels.
 * It is at the far plane (depth 1.0), the depth test against the scene splits the sky and the world.
 */
static void filmtweak_drawQuad(IDirect3DDevice9* device, const RECT* rect, float w, float h) {
    float x0 = (float)rect->left, y0 = (float)rect->top, x1 = (float)rect->right, y1 = (float)rect->bottom;
    renderer_drawQuad(device, x0, y0, x1, y1, 1.0f, x0 / w, y0 / h, x1 / w, y1 / h);
}

/** True if the depth buffer belongs to the render target (same size and multisampling), so it has the depth of the scene. */
static bool filmtweak_hasSceneDepth(IDirect3DDevice9* device, const D3DSURFACE_DESC* targetDesc) {
    IDirect3DSurface9* depth = NULL;
    D3DSURFACE_DESC desc;
    if (FAILED(device->GetDepthStencilSurface(&depth)) || !depth)
        return false;
    bool ok = SUCCEEDED(depth->GetDesc(&desc));
    depth->Release();
    return ok && desc.Width >= targetDesc->Width && desc.Height >= targetDesc->Height &&
           desc.MultiSampleType == targetDesc->MultiSampleType && desc.MultiSampleQuality == targetDesc->MultiSampleQuality;
}

/** Applies the color pass to the scene viewport of the current render target (the back buffer). */
static void filmtweak_apply(IDirect3DDevice9* device, const filmtweak_cmdData_t* cmd) {
    IDirect3DSurface9* target = NULL;
    D3DSURFACE_DESC targetDesc;
    if (FAILED(device->GetRenderTarget(0, &target)) || !target)
        return;
    if (FAILED(target->GetDesc(&targetDesc)) || !filmtweak_prepareResources(device, &targetDesc)) {
        target->Release();
        return;
    }

    // Scene viewport, inside the render target
    RECT rect;
    rect.left = cmd->x < 0 ? 0 : cmd->x;
    rect.top = cmd->y < 0 ? 0 : cmd->y;
    rect.right = cmd->x + cmd->width > (int)targetDesc.Width ? (int)targetDesc.Width : cmd->x + cmd->width;
    rect.bottom = cmd->y + cmd->height > (int)targetDesc.Height ? (int)targetDesc.Height : cmd->y + cmd->height;
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
        target->Release();
        return;
    }

    // Copy of the scene (resolves MSAA)
    IDirect3DSurface9* copy = NULL;
    HRESULT hr = filmtweak_texture->GetSurfaceLevel(0, &copy);
    if (SUCCEEDED(hr)) {
        hr = device->StretchRect(target, &rect, copy, &rect, D3DTEXF_NONE);
        copy->Release();
    }
    target->Release();
    if (FAILED(hr))
        return;

    renderer_stateSave(&filmtweak_state, device);

    D3DVIEWPORT9 viewport = { 0, 0, targetDesc.Width, targetDesc.Height, 0.0f, 1.0f };
    device->SetViewport(&viewport);
    device->SetVertexShader(NULL);
    device->SetPixelShader(filmtweak_shader);
    device->SetTexture(0, filmtweak_texture);
    filmtweak_setPassStates(device);    // depth test off

    float w = (float)targetDesc.Width, h = (float)targetDesc.Height;
    if (cmd->splitSky && filmtweak_hasSceneDepth(device, &targetDesc)) {
        // Sky: the depth is still 1.0 from the clear (quad depth 1.0 <= scene depth)
        device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
        device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        device->SetPixelShaderConstantF(0, (const float*)&cmd->sky, 5);
        filmtweak_drawQuad(device, &rect, w, h);

        // World: anything drawn in front of the far plane
        device->SetRenderState(D3DRS_ZFUNC, D3DCMP_GREATER);
    }
    device->SetPixelShaderConstantF(0, (const float*)&cmd->world, 5);
    filmtweak_drawQuad(device, &rect, w, h);

    renderer_stateRestore(&filmtweak_state, device);
}


/** Backend function of our render command, called in the order of the commands after the collected quads were drawn. */
static void filmtweak_cmd(const void* data) {
    filmtweak_apply(d3d9_device, (const filmtweak_cmdData_t*)data);
}



// ======================================================================================================
// Frontend
// ======================================================================================================

/** Fills the shader constants of one pass. */
static void filmtweak_setConstants(filmtweak_constants_t* c, float contrast, float brightness, float gamma, float saturation,
                                   const float* color, const float* darkTint, const float* lightTint) {
    if (gamma < 0.5f)   // also protects against division by zero
        gamma = 0.5f;
    // The command is zeroed by renderer_addCmd
    for (int i = 0; i < 3; i++) {
        c->contrast[i] = contrast;
        c->bias[i] = brightness + 0.5f - 0.5f * contrast;
        c->tintDark[i] = darkTint[i] * color[i];
        c->tintDelta[i] = (lightTint[i] - darkTint[i]) * color[i];
    }
    c->params[0] = saturation;
    c->params[1] = 1.0f / gamma;
}

static bool filmtweak_isOne(const float* v) {
    return v[0] == 1.0f && v[1] == 1.0f && v[2] == 1.0f;
}

/** End frame callback (renderer.cpp): adds the r_gamma pass over the whole frame, if r_gamma changes anything. */
static void filmtweak_addGammaCmd() {
    if (!r_gamma || filmtweak_supported == 0)
        return;
    if (r_ignoreHwGamma && r_ignoreHwGamma->value.boolean)   // the game ignores r_gamma with it
        return;

    float gamma = r_gamma->value.decimal;
    if (gamma == 1.0f)
        return;

    filmtweak_cmdData_t* cmd = (filmtweak_cmdData_t*)renderer_addCmd(filmtweak_cmdType, sizeof(filmtweak_cmdData_t));
    if (!cmd)
        return;

    // Whole frame from 0 0, the rectangle is cut to the render target in the backend
    cmd->width = 0x10000;
    cmd->height = 0x10000;
    filmtweak_setConstants(&cmd->world, 1.0f, 0.0f, gamma, 1.0f, filmtweak_one, filmtweak_one, filmtweak_one);
}

/** Scene callback (renderer.cpp): adds our render command after the scene, if the film tweaks change anything. */
static void filmtweak_sceneRendered(const refdef_t* refdef) {
    if (!r_filmTweakEnable || !r_filmTweakEnable->value.boolean)
        return;

    float contrast = r_filmTweakContrast->value.decimal;
    float brightness = r_filmTweakBrightness->value.decimal;
    float gamma = r_filmTweakGamma->value.decimal;
    float saturation = r_filmTweakSaturation->value.decimal;
    float skySaturation = r_filmTweakSkySaturation->value.decimal;
    const float* color = r_filmTweakColor->value.vec3;
    const float* darkTint = r_filmTweakDarkTint->value.vec3;
    const float* lightTint = r_filmTweakLightTint->value.vec3;

    // Nothing to change - no pass at all
    if (contrast == 1.0f && brightness == 0.0f && gamma == 1.0f && saturation == 1.0f && skySaturation == 1.0f &&
        filmtweak_isOne(color) && filmtweak_isOne(darkTint) && filmtweak_isOne(lightTint))
        return;

    filmtweak_cmdData_t* cmd = (filmtweak_cmdData_t*)renderer_addCmd(filmtweak_cmdType, sizeof(filmtweak_cmdData_t));
    if (!cmd)
        return;

    cmd->x = refdef->x;
    cmd->y = refdef->y;
    cmd->width = refdef->width;
    cmd->height = refdef->height;
    cmd->splitSky = (skySaturation != saturation) ? 1 : 0;
    filmtweak_setConstants(&cmd->world, contrast, brightness, gamma, saturation, color, darkTint, lightTint);
    filmtweak_setConstants(&cmd->sky, contrast, brightness, gamma, skySaturation, color, darkTint, lightTint);
}


// 10030c40 (gfx)    void RB_SetGammaRamp(uint16_t* ramp @ eax)
static void RB_SetGammaRamp(uint16_t* ramp)
{
    // CoD2x: the hardware ramp stays identity, r_gamma is applied by the shader pass (R_EndFrame).
    // Without the pass (no pixel shader 2.0, no CoD2x render commands) the game ramp is kept, so r_gamma still works in fullscreen.
    uint16_t identity[256];
    filmtweak_hwGammaRamp = (filmtweak_supported == 0 || !renderer_cmdsAvailable());
    if (!filmtweak_hwGammaRamp) {
        for (int i = 0; i < 256; i++)
            identity[i] = (uint16_t)((i << 8) | i);
        ramp = identity;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, (gfx_module_addr + FILMTWEAK_GAMMARAMP_FUNC), 0, EAX(ramp));
}

static void RB_SetGammaRamp_Win32()
{
    uint16_t* ramp;
    ASM( movr, ramp, "eax" );

    RB_SetGammaRamp(ramp);
}


// ======================================================================================================
// Module
// ======================================================================================================

/** Called when the game loaded the renderer DLL (game start, vid_restart). */
void filmtweak_rendered() {
    patch_call(gfx_module_addr + FILMTWEAK_GAMMARAMP_CALL, (unsigned int)RB_SetGammaRamp_Win32);
    filmtweak_patchedGfx = gfx_module_addr;
    // The next RB_EndFrame sets the identity ramp, in case the game set the gamma before the hook (fullscreen)
    if (r_gamma)
        r_gamma->modified = true;
}

/**
 * True if the film tweaks turn most of the picture into one color (a white, black or one color screen). The grays from
 * 0 to 1 in steps of 0.05 go through the formula of the shader (filmtweak.hlsl); a step is flat when the color after it
 * differs by less than 0.01 in every channel. Too many flat steps = most of the brightness of the scene ends as the same
 * color. The saturation changes nothing on a gray, so the sky and the world give the same result.
 * Examples (contrast, brightness, the rest neutral):
 *   1.4, 0.1    out = 1.4 * in - 0.1, white from 0.79:                 4 flat steps of 20, fine
 *   2, 0        the highest contrast of the menu, flat under 0.25 and above 0.75: 10 flat steps, fine
 *   1, 0.6      white from 0.4:                                        12 flat steps, warning
 *   1, 1        everything white:                                      20 flat steps, warning
 *   1.6, 0.3 and both tints 2 2 2: white from 0.25:                    15 flat steps, warning
 */
static bool filmtweak_isOneColor() {
    const int steps = 20;
    const int maxFlatSteps = 11;

    filmtweak_constants_t c = {};
    filmtweak_setConstants(&c, r_filmTweakContrast->value.decimal, r_filmTweakBrightness->value.decimal,
        r_filmTweakGamma->value.decimal, 1.0f, r_filmTweakColor->value.vec3, r_filmTweakDarkTint->value.vec3,
        r_filmTweakLightTint->value.vec3);

    int flatSteps = 0;
    float last[3] = {};
    for (int s = 0; s <= steps; s++) {
        float in = (float)s / steps;
        bool flat = true;
        for (int i = 0; i < 3; i++) {
            // A gray: its luminance is the color itself (the weights of the shader sum to 1)
            float color = in * c.contrast[i] + c.bias[i];
            color *= c.tintDark[i] + c.tintDelta[i] * fclamp(color, 0.0f, 1.0f);
            color = powf(fclamp(color, 0.0f, 1.0f), c.params[1]);
            if (fabsf(color - last[i]) >= 0.01f)
                flat = false;
            last[i] = color;
        }
        if (s > 0 && flat)
            flatSteps++;
    }
    return flatSteps > maxFlatSteps;
}

/**
 * Warns when the film tweaks turn most of the picture into one color: ui_filmTweakWarning for the menu (Options -
 * Graphics - Filmtweaks shows a line), a line in the console when it starts and the banner when a map starts with such
 * values, so a player with them in the config (e.g. from a config of CoD4, which has the same cvars) knows why the screen
 * is white. No banner for a change in the game: the player is changing the values and sees the result.
 */
static void filmtweak_checkValues() {
    // Not when the pass is not available, the values change nothing then
    bool warning = r_filmTweakEnable->value.boolean && filmtweak_supported != 0 && filmtweak_isOneColor();
    if (warning != ui_filmTweakWarning->value.boolean) {
        Dvar_SetBool(ui_filmTweakWarning, warning);
        if (warning)
            Com_Printf("CoD2x: ^3%s (r_filmTweakEnable 0 turns them off)^7\n", UI_SafeTranslateString("COD2X_FILMTWEAK_WARNING"));
    }

    // The banner: from the first frame in the game, gone at once when the values are fine again
    bool inGame = clientState == CLIENT_STATE_ACTIVE;
    if (!inGame || !warning)
        filmtweak_bannerEndTime = 0;
    else if (!filmtweak_wasInGame)
        filmtweak_bannerEndTime = com_frameTime + FILMTWEAK_BANNER_TIME;
    filmtweak_wasInGame = inGame;
}

/**
 * End frame callback (renderer.cpp): the banner of the warning in the middle of the screen, a dark stripe over the whole
 * width with the text and where to change the values. Drawn at the end of the frame, so it is over the menu a server
 * opens after the connect (a game message under that menu was not seen). It fades out in its last second.
 */
static void filmtweak_drawBanner() {
    int left = filmtweak_bannerEndTime - com_frameTime;
    if (!filmtweak_bannerEndTime || left <= 0)
        return;
    float alpha = left < FILMTWEAK_BANNER_FADE ? (float)left / FILMTWEAK_BANNER_FADE : 1.0f;

    vec4_t background = { 0.0f, 0.0f, 0.0f, 0.85f * alpha };
    vec4_t textColor = { 1.0f, 0.8f, 0.1f, alpha };
    vec4_t hintColor = { 1.0f, 1.0f, 1.0f, alpha };
    UI_FillRect(0.0f, -30.0f, 640.0f, 60.0f, background, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_CENTER);

    // Where the values are: "Options - Graphics - Filmtweaks" in the language of the player
    char hint[256];
    snprintf(hint, sizeof(hint), "%s - %s - Filmtweaks", UI_SafeTranslateString("MENU_OPTIONS"), UI_SafeTranslateString("MENU_GRAPHICS"));

    const struct { const char* text; float scale; float y; float* color; } lines[] = {
        { UI_SafeTranslateString("COD2X_FILMTWEAK_WARNING"), 0.4f, -2.0f, textColor },
        { hint, 0.3f, 20.0f, hintColor },
    };
    for (const auto& line : lines) {
        fontHandle_t* font = UI_GetFontHandle(0, line.scale);
        float width = (float)UI_TextWidth(line.text, INT_MAX, font, line.scale);
        UI_DrawText(line.text, INT_MAX, font, -width / 2.0f, line.y, HORIZONTAL_ALIGN_CENTER, VERTICAL_ALIGN_CENTER, line.scale,
                    line.color, TEXT_STYLE_SHADOWED);
    }
}

/** Called every frame on frame start. */
void filmtweak_frame() {
    // Failure of the backend (render thread), printed on the main thread
    const char* reason = filmtweak_failureReason;
    if (reason) {
        filmtweak_failureReason = NULL;
        Com_Printf("CoD2x: ^3Film tweaks are not available: %s^7\n", reason);
    }

    filmtweak_checkValues();
}

/** Called before the DLL is unloaded (hot reload), after renderer_unload (it released the D3D objects of the pass). */
void filmtweak_unload() {
    if (filmtweak_patchedGfx && filmtweak_patchedGfx == gfx_module_addr) {
        patch_call(gfx_module_addr + FILMTWEAK_GAMMARAMP_CALL, gfx_module_addr + FILMTWEAK_GAMMARAMP_FUNC);
        // The hardware ramp is identity and the gamma pass is gone - the next RB_EndFrame puts r_gamma into the ramp again
        if (r_gamma)
            r_gamma->modified = true;
    }
    filmtweak_patchedGfx = 0;
}

/** Called only once on game start after common initialization. */
void filmtweak_init() {
    enum dvarFlags_e flags = (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET);

    // Ranges like r_filmTweak* in CoD4, saturation instead of desaturation (also above 1)
    r_filmTweakEnable =         Dvar_RegisterBool("r_filmTweakEnable", true, flags);
    r_filmTweakContrast =       Dvar_RegisterFloat("r_filmTweakContrast", 1.0f, 0.0f, 4.0f, flags);
    r_filmTweakBrightness =     Dvar_RegisterFloat("r_filmTweakBrightness", 0.0f, -1.0f, 1.0f, flags);
    r_filmTweakGamma =          Dvar_RegisterFloat("r_filmTweakGamma", 1.0f, 0.5f, 2.0f, flags);
    r_filmTweakSaturation =     Dvar_RegisterFloat("r_filmTweakSaturation", 1.0f, 0.0f, 2.0f, flags);
    r_filmTweakSkySaturation =  Dvar_RegisterFloat("r_filmTweakSkySaturation", 1.0f, 0.0f, 2.0f, flags);
    r_filmTweakColor =          Dvar_RegisterVec3("r_filmTweakColor", 1.0f, 1.0f, 1.0f, 0.0f, 2.0f, flags);
    r_filmTweakDarkTint =       Dvar_RegisterVec3("r_filmTweakDarkTint", 1.0f, 1.0f, 1.0f, 0.0f, 2.0f, flags);
    r_filmTweakLightTint =      Dvar_RegisterVec3("r_filmTweakLightTint", 1.0f, 1.0f, 1.0f, 0.0f, 2.0f, flags);

    // Set by filmtweak_checkValues for the menu, not saved
    ui_filmTweakWarning =       Dvar_RegisterBool("ui_filmTweakWarning", false, (enum dvarFlags_e)0);

    filmtweak_cmdType = renderer_registerCmd(filmtweak_cmd);
    renderer_addSceneCallback(filmtweak_sceneRendered);
    renderer_addEndFrameCallback(filmtweak_drawBanner);     // before the gamma: r_gamma covers it like the menus
    renderer_addEndFrameCallback(filmtweak_addGammaCmd);
    renderer_addReleaseCallback(filmtweak_releaseResources);
}
