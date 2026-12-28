#ifndef RENDERER_H
#define RENDERER_H

/*
 * Services CoD2x modules use to draw in the renderer DLL (gfx_d3d_mp_x86_s.dll) - own render commands, callbacks after
 * the scene / at the end of the frame / before the device is released, additional views of the world and helpers for
 * the D3D state of the device. The engine structures, globals and functions of the renderer are in
 * ../shared/cod2_renderer.h. See renderer.cpp for how it works.
 */

#include <stdint.h>
#include <d3d9.h>

#include "shared.h"

// Device callbacks installed by CoD2x while the smoke renderer is active.
using renderer_reset_t = HRESULT (WINAPI*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using renderer_depth_t = HRESULT (WINAPI*)(IDirect3DDevice9*, IDirect3DSurface9*);
using renderer_viewport_t = HRESULT (WINAPI*)(IDirect3DDevice9*, const D3DVIEWPORT9*);
using renderer_indexed_t = HRESULT (WINAPI*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
bool renderer_smokeDevice(IDirect3DDevice9*, renderer_reset_t, renderer_depth_t, renderer_viewport_t, renderer_indexed_t,
    renderer_reset_t&, renderer_depth_t&, renderer_viewport_t&, renderer_indexed_t&);
void renderer_restoreSmokeDevice();
#include "hook.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_renderer.h"


/**
 * Renderer backend: draws the quads collected so far, before a command changes the device state (the check before
 * RB_EndSurface is inlined in the render commands of the game).
 */
inline void renderer_flushTess() {
    if (tess_numIndexes || tess_field_24)
        RB_EndSurface();
}


// ======================================================================================================
// CoD2x renderer services
// ======================================================================================================

/**
 * Own render commands. All of them use one free command id of the game (the table has room for only two more), the type
 * picks the backend function. Register the type once in *_init, add commands in the frontend (main thread). The backend
 * function gets the data of the command after the collected quads were drawn (RB_EndSurface), in the order of the commands.
 */
typedef void (*renderer_cmdFunc_t)(const void* data);
int renderer_registerCmd(renderer_cmdFunc_t func);          // type of the command, -1 if there is no free type
void* renderer_addCmd(int type, int dataSize);              // zeroed data of a new command, NULL if not available (list full, renderer not hooked)
bool renderer_cmdsAvailable();                              // the commands are in the renderer (the next frame runs them)

/**
 * Clip rectangle of the 2D drawing (frontend, main thread): everything drawn between renderer_setClip and renderer_clearClip
 * - texts, materials and own render commands - is cut by the rectangle (real screen pixels). One rectangle at a time.
 * renderer_setClip returns false if clipping is not available (the caller then has to draw only what fits).
 */
bool renderer_setClip(int x, int y, int width, int height);
void renderer_clearClip();

/**
 * Called after the frontend R_RenderScene of the view of the player (CG_DrawActive), before the 2D drawing - only when
 * the scene was drawn (not with r_norefresh or without a world). Callbacks run in the order of registration and may add
 * commands and render additional views (renderer_renderView). Commands added before a view apply to the scenes so far:
 * film tweaks (registered first) color only the main scene, not the views of picture in picture.
 */
typedef void (*renderer_sceneFunc_t)(const refdef_t* refdef);
void renderer_addSceneCallback(renderer_sceneFunc_t func);

/** Called before the frontend R_EndFrame - the commands added here are the last ones of the frame (after HUD, menus, console). */
typedef void (*renderer_func_t)();
void renderer_addEndFrameCallback(renderer_func_t func);

/** Number of frames given to the backend so far: + 2 since a command was added = the backend has run it. */
unsigned int renderer_getEndFrames();

/**
 * Called before the D3D device is reset or destroyed (R_ReleaseForShutdownOrReset) - release all D3D objects created
 * in the default pool, the device can not be reset while they exist. May run on the render thread.
 */
void renderer_addReleaseCallback(renderer_func_t func);

/**
 * Renders one more view of the world into its viewport (view->x, y, width, height in pixels), drawn over the scenes
 * rendered so far. Only from a scene callback. False if the view was not rendered.
 */
bool renderer_renderView(refdef_t* view);


/**
 * D3D states changed by a module in the backend (render thread), saved before and put back after: the engine caches its
 * states and does not set them again, so everything must be exactly as before (a missing vertex declaration stops drawing
 * of everything that uses it). The state block records the list of states once (renderer_stateCreate), each save captures
 * their engine values. The vertex declaration is saved separately - a recorded SetFVF would restore FVF 0 instead of the
 * engine declaration. Release it in the release callback (renderer_addReleaseCallback).
 */
struct renderer_stateBlock_t {
    IDirect3DStateBlock9* block;                // NULL = not created yet
    IDirect3DVertexDeclaration9* savedDecl;     // engine vertex declaration (not in the state block)
    DWORD savedFVF;
};
typedef void (*renderer_stateRecordFunc_t)(IDirect3DDevice9* device);
bool renderer_stateCreate(renderer_stateBlock_t* state, IDirect3DDevice9* device, renderer_stateRecordFunc_t record);
void renderer_stateSave(renderer_stateBlock_t* state, IDirect3DDevice9* device);
void renderer_stateRestore(renderer_stateBlock_t* state, IDirect3DDevice9* device);
void renderer_stateRelease(renderer_stateBlock_t* state);

/** Textured quad (D3DFVF_XYZRHW | D3DFVF_TEX1) over the pixels x0, y0 .. x1, y1 at the depth z, render states are set by the caller. */
void renderer_drawQuad(IDirect3DDevice9* device, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1);


void renderer_rendered();
void renderer_frame();
void renderer_unload();

#endif
