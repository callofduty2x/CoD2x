#ifndef XRAY_INTERNAL_H
#define XRAY_INTERNAL_H

// Parts of the x-ray and the head info depth test that use each other, only for xray*.cpp:
//   xray.cpp               cvars, who is watching (xray_frame), the settings command of the frame, tagging of the players
//                          (CG_AddCEntityToScene), team colors, player info, init / patch / rendered / unload
//   xray_render.cpp        backend: stencil marks of the players, chams, outline / glow mask, health fill, center fade,
//                          D3D state utilities and the gfx hooks RB_RenderDrawSurfList, R_DrawIndexedPrimitive,
//                          R_FilterEntityIntoCells_r
//   xray_head_depth.cpp    head info depth test: its render commands (RB_StretchPicCmd) and stencil test

#include <windows.h>
#include <d3d9.h>
#include <math.h>

#include "renderer.h"


// CoD2x: players tagged for x-ray (GfxEntity.renderfx), the renderer does not use bits 24..31
#define RF_XRAY             0x01000000
#define RF_XRAY_TEAM_SHIFT  25      // 2 bits with team_t of the player
#define RF_XRAY_HEALTH_SHIFT 27     // 5 bits with the health level of a hurt player (in XRAY_HEALTH_UNIT world units over the origin), 0 = none
#define RF_XRAY_HEALTH_MASK 0x1f
#define XRAY_HEALTH_UNIT    2.5f    // world units of one health level, 31 levels = 77.5 units (a standing player is ~70)

// Modes
#define XRAY_THROUGH_WALLS  1       // players are drawn over the world
#define XRAY_CHAMS          2       // flat team color where the player is behind walls
#define XRAY_OUTLINE        4       // thin team color outline around the parts behind walls
#define XRAY_GLOW           8       // big team color glow around the parts behind walls (like CS:GO)
#define XRAY_MASK           (XRAY_OUTLINE | XRAY_GLOW)  // modes drawn from the mask texture

// Stencil bits set while drawing players, cleared after
#define XRAY_STENCIL_VISIBLE_ALLIES 0x80    // an allies player is visible
#define XRAY_STENCIL_VISIBLE_AXIS   0x40    // an axis (or free-for-all) player is visible
#define XRAY_STENCIL_HIDDEN_ALLIES  0x20    // an allies player is hidden
#define XRAY_STENCIL_HIDDEN_AXIS    0x10    // an axis (or free-for-all) player is hidden
#define XRAY_STENCIL_VISIBLE        (XRAY_STENCIL_VISIBLE_ALLIES | XRAY_STENCIL_VISIBLE_AXIS)
#define XRAY_STENCIL_ALL            0xf0
#define XRAY_STENCIL_HEAD           0x08    // head info: the head point is in front of the world (set by xray_headDepthMark, see xray_headDepthTest)
#define XRAY_STENCIL_HEALTH         0x08    // health fill: the part of a hurt player under its health level. The same bit as the head info, which uses it
                                            // only in the 2D drawing after the scene and clears it (xray_headDepthReset runs before every pass).

// Settings of a frame for the backend, which runs on the render thread with r_smp_backend - while the main thread already
// prepares the next frame and changes the cvars and the globals of xray.cpp. xray_frame puts them into a render command at the
// start of the frame, before all its scenes; the backend copies them into xray_rb when it runs the command.
struct xray_settings_t {
    int mode;                   // XRAY_* flags, 0 = off
    bool visibleParts;          // outline / glow also around the visible parts of players (cg_xrayVisible* of the state)
    bool healthFill;            // the health fill is marked in the stencil (xray_healthFill)
    float zNear;                // r_znear, for the hidden threshold
    float hiddenThreshold;      // cg_xrayHiddenThreshold
    float centerFadeRadius;     // cg_xrayCenterFadeRadius
    float centerFadeAlpha;      // cg_xrayCenterFadeAlpha
    float outlineWidth;         // cg_xrayOutlineWidth
    float glowIntensity;        // cg_xrayGlowIntensity
    float glowCoreIntensity;    // cg_xrayGlowCoreIntensity
    D3DCOLOR teamColor[4];      // color of team_t
    D3DCOLOR healthColor;       // health fill color, premultiplied by its alpha
};

/** Alpha of the center fade at the distance from the screen center (in the fade radius): mix(minAlpha, 1, smoothstep(0, 1, distance)). */
inline float xray_centerFade(float distance, float minAlpha) {
    float t = distance < 0 ? 0 : distance > 1 ? 1 : distance;
    t = t * t * (3 - 2 * t);
    return minAlpha + (1 - minAlpha) * t;
}


// xray_render.cpp
extern xray_settings_t xray_rb;
extern bool xray_hasStencil;
extern renderer_stateBlock_t xray_state;
void xray_releaseResources();
bool xray_createStateBlock(IDirect3DDevice9* device);
void xray_setFlatColor(IDirect3DDevice9* device);
void xray_setDepthBias(IDirect3DDevice9* device, float bias);
bool xray_checkStencil(IDirect3DDevice9* device);
void xray_drawDepthQuad(IDirect3DDevice9* device, float z);
void xray_clearStencil(IDirect3DDevice9* device, DWORD bits);
int R_FilterEntityIntoCells_r(void* node, int entnum, float* mins, float* maxs);
void RB_RenderDrawSurfList(eax<GfxDrawSurf*> drawSurfs, ecx<int> count, int technique, int order);
void R_DrawIndexedPrimitive(esi<GfxDrawPrimArgs*> args);

// xray_head_depth.cpp
void xray_headDepthReset();
void xray_headDepthSetInstalled(bool installed);
void RB_StretchPicCmd(void** execState);

#endif
