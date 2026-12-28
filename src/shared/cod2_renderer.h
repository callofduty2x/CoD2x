#ifndef COD2_RENDERER_H
#define COD2_RENDERER_H

// Renderer DLL of the Windows client (gfx_d3d_mp_x86_s.dll, database base 0x10000000): structures, globals and functions
// CoD2x uses. The DLL is loaded at runtime (game start, vid_restart), all addresses are offsets from gfx_module_addr.
// The Windows build has no names - they are from the Mac build (symbols of its functions) and CoD4. Only the fields
// CoD2x knows are named, the rest is field_<offset>. The offsets are checked by the static_asserts under the structures.
// Client only, included only by src/mss32.

#include <stddef.h>
#include <stdint.h>
#include <d3d9.h>

#include "assembly.h"
#include "cod2_definitions.h"
#include "cod2_dvars.h"

extern unsigned int gfx_module_addr;   // base of the loaded renderer DLL (src/mss32/hook.cpp)


// ======================================================================================================
// Render commands
// ======================================================================================================

// Header of every render command (CoD4: GfxCmdHeader). The backend (RB_ExecuteRenderCommands) calls
// rb_renderCommandTable[id] and the function moves to the next command by byteCount.
struct GfxCmdHeader {
    uint16_t id;
    uint16_t byteCount;     // size of the command with its data
};
static_assert(sizeof(GfxCmdHeader) == 0x4, "sizeof(GfxCmdHeader)");

// Render command ids (rb_renderCommandTable)
#define RC_SET_RENDER_TARGET    0x0e    // RB_SetRenderTargetCmd
#define RC_STRETCH_PIC          0x0f    // RB_StretchPicCmd, added by R_AddCmdDrawStretchPic

#define CMDLIST_SIZE            0x30000

// Render commands being added by the frontend (s_cmdlist, inside the data of the frame - CoD4: GfxCmdArray)
struct GfxCmdArray {
    uint8_t cmds[CMDLIST_SIZE];     // the commands
    int32_t usedTotal;              // bytes of the commands
    int32_t usedCritical;           // extra size: the engine keeps the last 0x2000 bytes for its commands of the extra size
                                    // (R_BeginDelayedDrawing), R_AddCmd* check "CMDLIST_SIZE - usedTotal + usedCritical - 0x2000"
    GfxCmdHeader* lastCmd;          // last command added
};
static_assert(offsetof(GfxCmdArray, usedTotal) == 0x30000, "offsetof(GfxCmdArray, usedTotal)");
static_assert(offsetof(GfxCmdArray, usedCritical) == 0x30004, "offsetof(GfxCmdArray, usedCritical)");
static_assert(offsetof(GfxCmdArray, lastCmd) == 0x30008, "offsetof(GfxCmdArray, lastCmd)");

// Command 0x0f of R_AddCmdDrawStretchPic, read by RB_StretchPicCmd (1002efe0)
struct GfxCmdStretchPic {
    GfxCmdHeader header;
    void* material;
    float x, y, w, h;
    float s0, t0, s1, t1;
    uint32_t color;
};
static_assert(sizeof(GfxCmdStretchPic) == 0x2c, "sizeof(GfxCmdStretchPic)");
static_assert(offsetof(GfxCmdStretchPic, material) == 0x04, "offsetof(GfxCmdStretchPic, material)");
static_assert(offsetof(GfxCmdStretchPic, x) == 0x08, "offsetof(GfxCmdStretchPic, x)");
static_assert(offsetof(GfxCmdStretchPic, h) == 0x14, "offsetof(GfxCmdStretchPic, h)");


// ======================================================================================================
// Scene
// ======================================================================================================

// Draw surface of a scene, sorted by the sort key (R_DecomposeSort): the entity index is in it
struct GfxDrawSurf {
    uint32_t sortKey;
    void* surface;
};
static_assert(sizeof(GfxDrawSurf) == 0x8, "sizeof(GfxDrawSurf)");

// Arguments of DrawIndexedPrimitive in R_DrawIndexedPrimitive (10038a70)
struct GfxDrawPrimArgs {
    uint32_t minVertexIndex;
    uint32_t numVertices;
    uint32_t primCount;
    int32_t baseVertexIndex;
    uint32_t startIndex;
};
static_assert(sizeof(GfxDrawPrimArgs) == 0x14, "sizeof(GfxDrawPrimArgs)");

// Data of the frame being built by the frontend (frontEndDataOut, CoD4: GfxBackEndData)
struct GfxBackEndData {
    int32_t field_00;
    int32_t drawSurfCount;              // draw surfaces of the frame (all its scenes)
    GfxDrawSurf drawSurfs[0x10000];     // the draw surfaces of the frame (0x10000 in the Mac build)
};
static_assert(offsetof(GfxBackEndData, drawSurfCount) == 0x04, "offsetof(GfxBackEndData, drawSurfCount)");
static_assert(offsetof(GfxBackEndData, drawSurfs) == 0x08, "offsetof(GfxBackEndData, drawSurfs)");

// Entity of a scene (model of an entity: player, script model, ...)
struct GfxEntity {
    int32_t reType;
    int32_t renderfx;           // RF_* flags, see below
    char field_08[0x34];
    vec3_t origin;
    char field_48[0x2c];
};
static_assert(sizeof(GfxEntity) == 0x74, "sizeof(GfxEntity)");
static_assert(offsetof(GfxEntity, renderfx) == 0x04, "offsetof(GfxEntity, renderfx)");
static_assert(offsetof(GfxEntity, origin) == 0x3c, "offsetof(GfxEntity, origin)");

// GfxEntity.renderfx flags read by the renderer (RB_RenderDrawSurfList, same as RF_DEPTHHACK in Quake 3):
// 0x08 = viewmodel (custom near clip + depth range 0..0.2), 0x10 = depth range 0..0.5
#define RF_DEPTHHACK_HALF       0x10

// State of a scene entity, one per GfxEntity of the frame (scene_sceneEnts)
struct GfxSceneEntity {
    char field_00[0x0c];
    int32_t state;              // 0-1 new, 2 bounds done, 3 skinning, 4 skinned, 5 surfaces added (skipped by later scenes)
    char field_10[0x24];
};
static_assert(sizeof(GfxSceneEntity) == 0x34, "sizeof(GfxSceneEntity)");
static_assert(offsetof(GfxSceneEntity, state) == 0x0c, "offsetof(GfxSceneEntity, state)");

#define SCENE_ENT_MAX           2046

// Row-major D3D matrix (row vector times the matrix)
struct GfxMatrix {
    float m[4][4];
};
static_assert(sizeof(GfxMatrix) == 0x40, "sizeof(GfxMatrix)");

// View of a scene, filled by R_SetViewParmsForScene (Mac build) from the refdef
struct GfxViewParms {
    vec3_t origin;                          // refdef vieworg
    vec3_t axis[3];                         // refdef viewaxis
    int32_t x, y, width, height;            // refdef viewport in pixels
    float field_40;                         // 0
    float field_44;                         // 1
    GfxMatrix viewMatrix;                   // passed to SetTransform(D3DTS_VIEW), only rotates and moves
    GfxMatrix projectionMatrix;             // passed to SetTransform(D3DTS_PROJECTION), infinite perspective
    GfxMatrix viewProjectionMatrix;
    GfxMatrix inverseViewProjectionMatrix;
    float field_148;                        // r_znear_depthhack
};
static_assert(sizeof(GfxViewParms) == 0x14c, "sizeof(GfxViewParms)");
static_assert(offsetof(GfxViewParms, viewMatrix) == 0x48, "offsetof(GfxViewParms, viewMatrix)");
static_assert(offsetof(GfxViewParms, projectionMatrix) == 0x88, "offsetof(GfxViewParms, projectionMatrix)");

// MaterialTechniqueType passed to RB_RenderDrawSurfList
#define TECHNIQUE_LIT           6       // opaque world and models


// ======================================================================================================
// Backend
// ======================================================================================================

// State of the backend (backEnd, the database type r_backend - 0x36b60 bytes)
struct r_backend {
    char field_000[0x3c4];
    GfxEntity* entities;            // entities of the scene being drawn (RB_RenderDrawSurfList)
    GfxViewParms* viewParms;        // view of the drawn scene, also used by the sprites among the 2D commands (RB_DrawSpriteCmd)
    char field_3cc[0x74];
    GfxEntity* currentEntity;       // NULL outside of RB_RenderDrawSurfList
};
static_assert(offsetof(r_backend, entities) == 0x3c4, "offsetof(r_backend, entities)");
static_assert(offsetof(r_backend, viewParms) == 0x3c8, "offsetof(r_backend, viewParms)");
static_assert(offsetof(r_backend, currentEntity) == 0x440, "offsetof(r_backend, currentEntity)");

// Render target of the device (CoD4: GfxRenderTarget), 0 = back buffer
struct GfxRenderTarget {
    void* field_00;
    IDirect3DSurface9* surface;
    void* field_08;
    int32_t width;
    int32_t height;
};
static_assert(sizeof(GfxRenderTarget) == 0x14, "sizeof(GfxRenderTarget)");
static_assert(offsetof(GfxRenderTarget, width) == 0x0c, "offsetof(GfxRenderTarget, width)");
static_assert(offsetof(GfxRenderTarget, height) == 0x10, "offsetof(GfxRenderTarget, height)");


// ======================================================================================================
// Effects system of the game (exe), see FX_DrawAll (004a0a30)
// ======================================================================================================

// theFxHelper: camera of the effects system (FxHelper::AdjustCamera)
struct FxHelper {
    char field_00[0x90];
    float prevFramePlanes[6][4];    // frustum planes of the previous frame
    int32_t prevFramePlaneCount;    // FxHelper::CullSpherePreviousFrame (0049b300) culls by them, 0 = nothing culled
};
static_assert(offsetof(FxHelper, prevFramePlaneCount) == 0xf0, "offsetof(FxHelper, prevFramePlaneCount)");

#define fx_enable               (*((dvar_t**)0x00609fd8))
#define fx_draw                 (*((dvar_t**)0x0096b610))
#define fx_cull                 (*((dvar_t**)0x0096b648))
#define fx_effects              (*((void***)0x005d7680))   // active effects (not bolted to a model)
#define fx_effectsCount         (*((int*)0x01183880))      // drawn part of fx_effects (set by FX_DrawScheduledEffects)
#define fx_boltEffects          (*((void***)0x005d767c))   // active effects bolted to a model
#define fx_boltEffectsCount     (*((int*)0x0117c7a0))
#define fx_helper               (*((FxHelper**)0x005d7684))


// ======================================================================================================
// Globals
// ======================================================================================================

#define d3d9_device             (*((IDirect3DDevice9**)(gfx_module_addr + 0x001d1bf8)))
#define rg_registered           (*((bool*)(gfx_module_addr + 0x001d4d00)))        // rg, first byte: renderer initialized (R_EndFrame does nothing without it)
#define tess_numIndexes         (*((int*)(gfx_module_addr + 0x009817d0)))          // tess + 0x14, quads collected for the current material
#define tess_field_24           (*((int*)(gfx_module_addr + 0x009817e0)))          // tess + 0x24, other primitives collected (RB_EndSurface draws both)
#define s_cmdlist               (*((GfxCmdArray**)(gfx_module_addr + 0x00438780))) // render commands being added
#define rb_renderCommandTable   ((void**)(gfx_module_addr + 0x00190518))            // backend functions by command id (RB_ExecuteRenderCommands)
#define backEnd                 (*((r_backend*)(gfx_module_addr + 0x00981800)))

// Backend state of the device (dxState)
#define dx_targetWidth          (*((int*)(gfx_module_addr + 0x009ba51c)))          // size of the current render target, RB_ClearScreenCmd clears this viewport
#define dx_targetHeight         (*((int*)(gfx_module_addr + 0x009ba520)))
#define dx_viewport             ((int*)(gfx_module_addr + 0x009ba530))             // viewport x, y, width, height - last viewport set to the device (1003ed10 sets it only when it differs)
#define dx_renderTargets        ((GfxRenderTarget*)(gfx_module_addr + 0x001d4820)) // render targets by GfxRenderTargetId

// Scene being built by the frontend (R_ClearScene resets it once per frame)
#define frontEndDataOut         (*((GfxBackEndData**)(gfx_module_addr + 0x001da9e0)))  // data of the frame
#define scene_number            (*((int*)(gfx_module_addr + 0x008cc300)))          // scene counter - world surfaces and static models are added once per scene number
#define scene_numSceneEnts      (*((int*)(gfx_module_addr + 0x008cc30c)))          // scene entities of the frame (models of entities: players, script models, ...)
#define sceneEntities           (*((GfxEntity**)(gfx_module_addr + 0x008cc310)))   // entities of the scene being built
#define scene_numDrawSurfs      (*((int*)(gfx_module_addr + 0x008cc8b8)))          // draw surfaces added for the scene, sorted in place by R_RenderScene
#define scene_drawSurfs         (*((GfxDrawSurf**)(gfx_module_addr + 0x008cc8bc))) // first draw surface of the scene (in frontEndDataOut)
#define scene_sceneEnts         ((GfxSceneEntity*)(gfx_module_addr + 0x008cc8c4))  // GfxSceneEntity[SCENE_ENT_MAX]

// Renderer dvars
#define r_gamma                 (*((dvar_t**)(gfx_module_addr + 0x001ce62c)))
#define r_ignoreHwGamma         (*((dvar_t**)(gfx_module_addr + 0x001ce700)))

// Game functions called by the renderer (cod2_funcs, the table the game gives to the renderer, gfx 101d49d8)
#define cod2_funcs_FX_DrawScheduledEffects (*((void**)(gfx_module_addr + 0x001d4ca4)))   // 004a2950, called by R_RenderScene (10025770)


// ======================================================================================================
// Functions
// ======================================================================================================

// Renderer backend: draws the quads collected for the current material (tess) with its render states and empties the collection.
// The render commands call it when the material changes, or before they change the device state.
// 1003ad30 (gfx)    struct shaderCommands_t* RB_EndSurface()
inline void RB_EndSurface() {
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x0003ad30), 0);
}

// Renderer backend: draws the debug drawings of the frame in the world - debug polygons, the debug lines of the renderer and
// of the game (CL_AddDebugLine, given by R_LocateDebugLines) and the debug texts (CL_AddDebugString). RB_ExecuteRenderCommands
// calls it after all the render commands (so over the HUD), only with a drawn scene (backEnd.viewParms) and developer 1 / 2.
// It can be called more than once in a frame. The name is the one of CoD4, the function has no name in Binary Ninja yet.
// 10034d00 (gfx)    int32_t sub_10034d00(struct GfxViewParms* viewParms @ eax)
inline void RB_DrawDebug(GfxViewParms* viewParms) {
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x00034d00), 0, EAX(viewParms));
}

// Renderer frontend: waits until the render thread (r_smp_backend) has finished the frame it is drawing, once per frame
// (the engine's wait function, cod2_funcs, at most 4 s). Does nothing before the renderer is initialized.
// 10020fc0 (gfx)    void R_SyncRenderThread()
inline void R_SyncRenderThread() {
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x00020fc0), 0);
}

// Renderer frontend: finishes the delayed drawing of all views of the frame. Each pass of a scene (clear, depth, opaque,
// effects, ...) reserves one place in the render commands once per frame and the commands of every view for that pass are
// chained to it, so the views are drawn pass by pass. This closes all the chains and resets the places, the next scene
// starts new ones after the commands added so far. Called by SCR_UpdateFrame after the HUD (R_EndView), once per frame.
// 10013360 (gfx)    void R_DoneRenderingViews()     (jumps to 10029950)
inline void R_DoneRenderingViews() {
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x00013360), 0);
}

// Renderer frontend: ends the delayed drawing of the view. The Direct3D 9 scene (10025430) ends with one more delayed
// block for the view (everything drawn after the scene - the HUD, menus, console) that stays open until this call; it
// closes the block (return command, the jump before the block skips it) and adds an empty one for the last pass.
// Only blocks that are open are closed, the Direct3D 7 scene leaves none. Called by SCR_DrawScreenField with view 0
// at the end of the screen, before R_DoneRenderingViews issues the blocks.
// 10013310 (gfx)    void R_EndView(int32_t view)
inline void R_EndView(int view) {
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x00013310), 1, PUSH(view));
}

#endif
