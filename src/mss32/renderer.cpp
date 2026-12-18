/*
 * Renderer services for CoD2x modules (film tweaks, picture in picture, x-ray, ...), see renderer.h.
 *
 * How it works (renderer DLL gfx_d3d_mp_x86_s.dll):
 *   - Render commands: the frontend adds commands into s_cmdlist, the backend (RB_ExecuteRenderCommands, maybe on the render
 *     thread) calls rb_renderCommandTable[id] for each of them in order, without a range check. The table has the 34 commands
 *     of the game (0 = end of the list .. 33 = RB_TouchAllImagesCmd) followed by only two zeros (ids 34, 35) and other data.
 *     CoD2x uses the id RENDERER_CMD_ID for all its commands: the command starts with the type of our command, and our
 *     backend function renderer_execCmd calls the function of the type.
 *   - Callbacks: R_RenderScene and R_EndFrame are replaced in the renderer function table gfx_funcs (filled by the engine
 *     after the renderer is loaded - checked every frame). The calls of R_ReleaseForShutdownOrReset (device destroyed or
 *     reset) are hooked, so all modules release their D3D objects before it.
 *   - Additional views (renderer_renderView): R_RenderScene is called once more with another refdef. Things to know:
 *     - A scene is not one block of render commands. Each pass (clear, depth, opaque, effects, ...) reserves one place in the
 *       commands once per frame ("delayed drawing") and the commands of every view for that pass are chained to it, so two
 *       scenes would be drawn interleaved pass by pass, and the clear of the frame would be done only once, full screen.
 *       R_DoneRenderingViews (called by the game once per frame after the HUD) closes the chains and resets the places.
 *       It is called before and after the view, so each scene is one complete block. The Direct3D 9 scene also opens a
 *       block for the rest of its view (closed by R_EndView at the end of the screen) - R_EndView is called before each.
 *     - The draw surfaces of a scene are a list in frontEndDataOut started by R_ClearScene (once per frame) and sorted in
 *       place by R_RenderScene, while its commands keep the start and count of the list. The view starts its own list
 *       after the surfaces so far, otherwise it would reorder the list of the main scene under its commands.
 *     - World surfaces are added once per scene number (R_ClearScene increases it) - the view gets a new number.
 *     - Models of entities are added only by the first scene that sees them (state 5) - they are set back to skinned (4),
 *       so the view adds them too and reuses the skinning of the frame (R_SkinXModel / R_SkinSceneDObj return for state > 3).
 *     - The view starts with the clear of the frame like the first view of a frame (D3D Clear of the current viewport).
 *       Our viewport command before the view sets the D3D viewport to its rectangle, so only the rectangle is cleared - the
 *       viewport command of the game (13) is not applied before that clear. Its full screen viewport command of the frame
 *       clear pass is changed to the rectangle too (call-site hook of R_AddCmdSetViewport). The Direct3D 9 scene also switches
 *       render targets (a switch resets the D3D viewport to the full target) - in a view the backend of the render target
 *       command sets the rectangle again, until our end of view command. After the views the viewport is
 *       set back to the main view for the 2D drawing, which keeps the last viewport.
 */

#include "renderer.h"
#include "v_smoke.h"

#include <windows.h>
#include <string.h>

#include "../shared/patch.h"
#include "../shared/logger.h"
#include "../shared/cod2_dvars.h"
#include "lagometer.h"


// Renderer functions, copied by the engine into the table gfx_funcs (0x0068a1e8) after the renderer is loaded
typedef void (__cdecl *R_RenderScene_t)(refdef_t* refdef);
#define gfx_funcs_R_RenderScene (*((R_RenderScene_t*)0x0068a27c))

typedef void (__cdecl *R_EndFrame_t)();
#define gfx_funcs_R_EndFrame    (*((R_EndFrame_t*)0x0068a2ac))

// Sets the origin and the scale of the level of detail of models from the refdef (CG_DrawActiveFrame, once per frame)
typedef void (__cdecl *R_SetLodOrigin_t)(const refdef_t* refdef);
#define gfx_funcs_R_SetLodOrigin (*((R_SetLodOrigin_t*)0x0068a394))   // 10025ab0

// The command id of all CoD2x commands, the first free id after the 34 commands of the game
#define RENDERER_CMD_ID         34

// 10032550 (gfx)    void RB_SetRenderTargetCmd(void** cmds)    rb_renderCommandTable[RC_SET_RENDER_TARGET]
#define RENDERER_RENDERTARGET_FUNC  0x00032550

// 10025495  e856cbffff  call R_AddCmdSetViewport   (in the pass that clears the frame, before the first view of a frame)
#define RENDERER_SETVIEWPORT_CALL   0x00025495
#define RENDERER_SETVIEWPORT_FUNC   0x00021ff0

// 10012e70  e8fbf3ffff  call R_ReleaseForShutdownOrReset   (device shutdown)
// 1001385b  e810eaffff  call R_ReleaseForShutdownOrReset   (lost device reset)
static const unsigned int renderer_releaseCalls[] = { 0x00012e70, 0x0001385b };
#define RENDERER_RELEASE_FUNC       0x00012270
#define RENDERER_RELEASE_CALLS      (int)(sizeof(renderer_releaseCalls) / sizeof(renderer_releaseCalls[0]))

#define RENDERER_MAX_CMD_TYPES      16
#define RENDERER_MAX_CALLBACKS      8

// Header of our render commands, the data of the type follows
struct renderer_cmd_t {
    GfxCmdHeader header;    // id RENDERER_CMD_ID, byteCount = size of the command with the data
    int32_t type;           // renderer_registerCmd
};

// Type 0: viewport of an additional view
struct renderer_viewportCmdData_t {
    int32_t x, y, width, height;
};
static void renderer_viewportCmd(const void* data);
#define RENDERER_CMD_VIEWPORT       0

// Type 1: end of an additional view (no data)
static void renderer_viewEndCmd(const void* data);
#define RENDERER_CMD_VIEWEND        1

// Type 2: clip rectangle of the following drawing
struct renderer_clipCmdData_t {
    int32_t x, y, width, height;
};
static void renderer_clipCmd(const void* data);
#define RENDERER_CMD_CLIP           2

// Type 3: end of the clip rectangle (no data)
static void renderer_clipEndCmd(const void* data);
#define RENDERER_CMD_CLIPEND        3

// Free space of the render command list needed to start clipping, so there is room left for the command that ends it
#define RENDERER_CLIP_MIN_FREE      0x2000

static renderer_cmdFunc_t renderer_cmdFuncs[RENDERER_MAX_CMD_TYPES] = { renderer_viewportCmd, renderer_viewEndCmd, renderer_clipCmd, renderer_clipEndCmd };
static int renderer_numCmdTypes = 4;

// Frontend: a clip rectangle is set and its end command is not in the list yet
static bool renderer_clipOpen = false;

// Backend (render thread): the viewport of the additional view being drawn
static bool renderer_backendInView = false;
static renderer_viewportCmdData_t renderer_backendViewport;

// Callbacks of the modules, in the order of registration
template <typename F> struct renderer_callbacks_t {
    F funcs[RENDERER_MAX_CALLBACKS];
    int count;
    void add(F func) { if (count < RENDERER_MAX_CALLBACKS) funcs[count++] = func; }
};
static renderer_callbacks_t<renderer_sceneFunc_t> renderer_sceneCallbacks;
static renderer_callbacks_t<renderer_func_t> renderer_endFrameCallbacks;
static renderer_callbacks_t<renderer_func_t> renderer_releaseCallbacks;

// Patches in the renderer DLL
static unsigned int renderer_patchedGfx = 0;        // gfx_module_addr the patches are in, 0 = none

// Original renderer functions, saved when ours are put into gfx_funcs
static R_RenderScene_t renderer_gfxOriginalRenderScene = NULL;
static R_EndFrame_t renderer_gfxOriginalEndFrame = NULL;

// Frames given to the backend (R_EndFrame finished), see renderer_getEndFrames
static unsigned int renderer_endFrames = 0;

// Additional views
static bool renderer_inSceneCallbacks = false;      // renderer_renderView is allowed
static bool renderer_viewsRendered = false;         // the viewport must be set back to the main view
static bool renderer_viewsLastFrame = false;        // additional views were rendered in the last frame
static const refdef_t* renderer_view = NULL;        // view being rendered


// ======================================================================================================
// Render commands
// ======================================================================================================

/** Backend function of our command id, called by RB_ExecuteRenderCommands in the order of the commands. */
static void renderer_execCmd(void** execState) {
    const renderer_cmd_t* cmd = (const renderer_cmd_t*)*execState;
    *execState = (void*)((const char*)cmd + cmd->header.byteCount);

    // The quads collected before the command are drawn first, with their states
    renderer_flushTess();

    if (cmd->type >= 0 && cmd->type < renderer_numCmdTypes && renderer_cmdFuncs[cmd->type])
        renderer_cmdFuncs[cmd->type](cmd + 1);
}

int renderer_registerCmd(renderer_cmdFunc_t func) {
    if (renderer_numCmdTypes >= RENDERER_MAX_CMD_TYPES)
        return -1;
    renderer_cmdFuncs[renderer_numCmdTypes] = func;
    return renderer_numCmdTypes++;
}

bool renderer_cmdsAvailable() {
    return renderer_patchedGfx && renderer_patchedGfx == gfx_module_addr && rb_renderCommandTable[RENDERER_CMD_ID] == (void*)renderer_execCmd;
}

/**
 * Space for a command at the end of the render command list. Like R_AddCmd* of the game, but 4 bytes are always left
 * for the end of the list that R_EndFrame_Internal adds.
 */
void* renderer_addCmd(int type, int dataSize) {
    if (!renderer_cmdsAvailable() || type < 0 || type >= renderer_numCmdTypes || dataSize < 0)
        return NULL;
    GfxCmdArray* list = s_cmdlist;
    if (!list)
        return NULL;
    int size = ((int)sizeof(renderer_cmd_t) + dataSize + 3) & ~3;
    int used = list->usedTotal;
    if (size > 0xffff || CMDLIST_SIZE - used < size + 4)
        return NULL;
    renderer_cmd_t* cmd = (renderer_cmd_t*)(list->cmds + used);
    // Not added to the extra size (usedCritical): the engine keeps the last 0x2000 bytes for its commands of the extra size
    // (R_BeginDelayedDrawing), R_AddCmd* check only "0x30000 - used + extra - 0x2000", not the end of the list - our
    // commands in the extra size would let them write past it
    list->usedTotal = used + size;
    list->lastCmd = &cmd->header;

    memset(cmd, 0, size);
    cmd->header.id = RENDERER_CMD_ID;
    cmd->header.byteCount = (uint16_t)size;
    cmd->type = type;
    return cmd + 1;
}


// ======================================================================================================
// Clip rectangle
// ======================================================================================================

/**
 * Backend of the clip command: turns on the scissor test of Direct3D with the rectangle. The game never uses the scissor
 * test (it is off all the time), so everything drawn until the end command is cut by the rectangle - the quads of the
 * texts and materials (drawn by the next RB_EndSurface, at the latest before the end command) and our own commands.
 */
static void renderer_clipCmd(const void* data) {
    const renderer_clipCmdData_t* cmd = (const renderer_clipCmdData_t*)data;

    // Direct3D refuses a rectangle that is not inside the render target
    RECT rect = { cmd->x, cmd->y, cmd->x + cmd->width, cmd->y + cmd->height };
    if (rect.left < 0) rect.left = 0;
    if (rect.top < 0) rect.top = 0;
    if (rect.right > dx_targetWidth) rect.right = dx_targetWidth;
    if (rect.bottom > dx_targetHeight) rect.bottom = dx_targetHeight;
    if (rect.right < rect.left) rect.right = rect.left;
    if (rect.bottom < rect.top) rect.bottom = rect.top;

    d3d9_device->SetScissorRect(&rect);
    d3d9_device->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
}

static void renderer_clipEndCmd(const void* data) {
    (void)data;
    d3d9_device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
}

bool renderer_setClip(int x, int y, int width, int height) {
    if (renderer_clipOpen)
        return false;
    GfxCmdArray* list = s_cmdlist;
    if (!list || CMDLIST_SIZE - list->usedTotal < RENDERER_CLIP_MIN_FREE)
        return false;

    renderer_clipCmdData_t* cmd = (renderer_clipCmdData_t*)renderer_addCmd(RENDERER_CMD_CLIP, sizeof(renderer_clipCmdData_t));
    if (!cmd)
        return false;
    cmd->x = x;
    cmd->y = y;
    cmd->width = width;
    cmd->height = height;
    renderer_clipOpen = true;
    return true;
}

void renderer_clearClip() {
    // The list can be full by now (the rest of the frame is not drawn then): R_EndFrame adds the command as the first
    // one of the next frame, the clip must not stay
    if (renderer_clipOpen && renderer_addCmd(RENDERER_CMD_CLIPEND, 0))
        renderer_clipOpen = false;
}


// ======================================================================================================
// Callbacks
// ======================================================================================================

void renderer_addSceneCallback(renderer_sceneFunc_t func) { renderer_sceneCallbacks.add(func); }
void renderer_addEndFrameCallback(renderer_func_t func) { renderer_endFrameCallbacks.add(func); }

/**
 * Number of frames given to the backend so far (R_EndFrame finished). R_EndFrame gives the commands of the frame to the
 * render thread (r_smp_backend) only after it has finished the frame before, so when this number is 2 higher than when a
 * command was added, the backend has run it. Without the render thread the commands run in R_EndFrame itself.
 * Use it to free objects of render commands instead of R_SyncRenderThread outside of the engine's own places: its event
 * is the one that gives the frame to the render thread too, called right after R_EndFrame the render thread can wake up
 * only once for both and the main thread waits for it forever (the freeze watchdog of freeze.cpp then).
 */
unsigned int renderer_getEndFrames() { return renderer_endFrames; }
void renderer_addReleaseCallback(renderer_func_t func) { renderer_releaseCallbacks.add(func); }

/** Releases the D3D objects of all modules. */
static void renderer_releaseModules() {
    for (int i = 0; i < renderer_releaseCallbacks.count; i++)
        renderer_releaseCallbacks.funcs[i]();
}


// ======================================================================================================
// Additional views
// ======================================================================================================

/**
 * Renderer frontend: adds the render command 13 that sets the D3D viewport in pixels. The game adds it only once per frame,
 * full screen, before the clear of the frame (the scene commands set the viewport of their view, the 2D drawing keeps the last one).
 */
// 10021ff0 (gfx)    void R_AddCmdSetViewport(int32_t x, int32_t y, int32_t width, int32_t height)
static void R_AddCmdSetViewport(int x, int y, int width, int height)
{
    // CoD2x: an additional view clears only its rectangle
    if (renderer_view) {
        x = renderer_view->x;
        y = renderer_view->y;
        width = renderer_view->width;
        height = renderer_view->height;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, (gfx_module_addr + RENDERER_SETVIEWPORT_FUNC), 4, PUSH(x), PUSH(y), PUSH(width), PUSH(height));
}

/**
 * Backend of the viewport command: sets the D3D viewport to the rectangle of the view right away. The clear of the frame
 * (RB_ClearScreenCmd) asks for the viewport of the full render target and clears the current D3D viewport, but the engine
 * sets the device only when the wanted viewport differs from the last one it set (dxState.viewport). That one is set to the
 * full render target here, so the clear keeps our rectangle. Without it, after another view it would be the rectangle of
 * that view, the clear would set the full viewport and wipe the screen.
 */
static void renderer_setViewViewport() {
    const renderer_viewportCmdData_t* cmd = &renderer_backendViewport;
    D3DVIEWPORT9 viewport = { (DWORD)cmd->x, (DWORD)cmd->y, (DWORD)cmd->width, (DWORD)cmd->height, 0.0f, 1.0f };
    d3d9_device->SetViewport(&viewport);

    dx_viewport[0] = 0;
    dx_viewport[1] = 0;
    dx_viewport[2] = dx_targetWidth;
    dx_viewport[3] = dx_targetHeight;
}

static void renderer_viewportCmd(const void* data) {
    renderer_backendViewport = *(const renderer_viewportCmdData_t*)data;
    renderer_backendInView = true;
    renderer_setViewViewport();
}

static void renderer_viewEndCmd(const void* data) {
    (void)data;
    renderer_backendInView = false;
}

/**
 * Backend of the render command 14: sets the render target (RB_SetRenderTarget). Setting another D3D render target resets
 * the D3D viewport to the full target and the engine marks the full target as the current viewport. The Direct3D 9 scene
 * starts the frame with a switch to another screen sized target (depth pass) and a full clear - in an additional view
 * that would clear and draw over the whole screen. In a view the rectangle of the view is set again after the switch,
 * for the targets of the screen size (not for smaller ones like shadow maps).
 */
// 10032550 (gfx)    void RB_SetRenderTargetCmd(void** cmds)
static void RB_SetRenderTargetCmd(void** execState)
{
    // Call the original function
    ASM_CALL(RETURN_VOID, (gfx_module_addr + RENDERER_RENDERTARGET_FUNC), 1, PUSH(execState));

    // CoD2x: keep the rectangle of the additional view
    if (renderer_backendInView &&
        dx_targetWidth == dx_renderTargets[0].width && dx_targetHeight == dx_renderTargets[0].height)
        renderer_setViewViewport();
    // CoD2x: End
}

/**
 * Draws the active effects for the camera of the effects system, used instead of FX_DrawScheduledEffects in additional
 * views. FX_DrawScheduledEffects is meant to run once per frame: it frees and adds effects, updates the active lists and
 * appends to the list of drawn effects that is reset only once per frame - running it again for a view changed the state
 * of the effects (a crash on map_restart, when the effects are restarted). Like the draw part of FX_DrawAll, without the
 * sort: each effect is culled by the camera (vtable + 0x0c) and drawn (vtable + 0x10), nothing is changed.
 */
static void renderer_drawEffects() {
    typedef bool (__thiscall *FxCull_t)(void* effect);
    typedef void (__thiscall *FxDraw_t)(void* effect);

    if (!fx_enable || !fx_enable->value.boolean || !fx_draw || !fx_draw->value.boolean)
        return;
    bool cull = fx_cull && fx_cull->value.boolean;

    void** lists[2] = { fx_effects, fx_boltEffects };
    int counts[2] = { fx_effectsCount, fx_boltEffectsCount };
    for (int l = 0; l < 2; l++) {
        if (!lists[l])
            continue;
        for (int i = 0; i < counts[l]; i++) {
            void* effect = lists[l][i];
            void** vtable = *(void***)effect;
            if (cull && ((FxCull_t)vtable[0x0c / 4])(effect))
                continue;
            ((FxDraw_t)vtable[0x10 / 4])(effect);
        }
    }
}

/** Target of the call instruction at the offset in the renderer DLL, 0 if it is not a call. */
static unsigned int renderer_callTarget(unsigned int offset) {
    unsigned int call = gfx_module_addr + offset;
    return *(unsigned char*)call == 0xe8 ? call + 5 + *(int32_t*)(call + 1) : 0;
}

bool renderer_renderView(refdef_t* view) {
    if (!renderer_inSceneCallbacks || !renderer_gfxOriginalRenderScene || !renderer_cmdsAvailable() ||
        renderer_callTarget(RENDERER_SETVIEWPORT_CALL) != (unsigned int)R_AddCmdSetViewport)
        return false;
    GfxBackEndData* frontEnd = frontEndDataOut;
    if (!frontEnd || view->width <= 0 || view->height <= 0)
        return false;

    // The scenes so far as one finished block, the view starts new chains after it. The Direct3D 9 scene leaves the last
    // block of its view open (closed by the game at the end of the screen) - it is closed first, otherwise its jump would
    // be issued without a target and the backend would crash. The commands added after it are drawn in order.
    R_EndView(0);
    R_DoneRenderingViews();

    // The clear of the frame at the start of the view clears only its rectangle - without the command it would wipe the screen
    renderer_viewportCmdData_t* viewport = (renderer_viewportCmdData_t*)renderer_addCmd(RENDERER_CMD_VIEWPORT, sizeof(renderer_viewportCmdData_t));
    if (!viewport)
        return false;
    viewport->x = view->x;
    viewport->y = view->y;
    viewport->width = view->width;
    viewport->height = view->height;

    // Own list of draw surfaces after the ones of the previous scenes, like R_ClearScene does for a frame
    scene_drawSurfs = &frontEnd->drawSurfs[frontEnd->drawSurfCount];
    scene_numDrawSurfs = 0;
    // New scene number, the world surfaces already added by the main scene are marked with the old one
    scene_number++;
    // Level of detail of the models by the camera of the view (R_SkinXModel picks the LOD by the distance from the LOD origin)
    gfx_funcs_R_SetLodOrigin(view);

    // Models of entities added (5) or skinned (4) by the previous scenes are added only by the first scene that sees them,
    // with its level of detail - back to new (0): the view computes the bounds and skins them again with its own LOD and
    // adds their surfaces. R_UpdateXModelBounds starts only from 0 (it waits on 1 for another thread), the skinned
    // surfaces of the previous scenes stay valid (the skinning allocates new ones).
    int numSceneEnts = scene_numSceneEnts;
    if (numSceneEnts > SCENE_ENT_MAX)
        numSceneEnts = SCENE_ENT_MAX;
    for (int i = 0; i < numSceneEnts; i++) {
        int32_t* state = &scene_sceneEnts[i].state;
        if (*state == 4 || *state == 5)
            *state = 0;
    }

    // The effects drawn by the scene (FX_DrawScheduledEffects) face the camera of the effects system and are culled by it -
    // set to the main view by CG_DrawActiveFrame, so the sprites of the view would face the main camera
    CL_FX_AdjustCamera(view);

    // The effects are only drawn again for the view, their state is updated once per frame by the main scene
    void* drawScheduledEffects = cod2_funcs_FX_DrawScheduledEffects;
    cod2_funcs_FX_DrawScheduledEffects = (void*)renderer_drawEffects;

    renderer_view = view;
    renderer_gfxOriginalRenderScene(view);
    R_EndView(0);
    R_DoneRenderingViews();
    renderer_addCmd(RENDERER_CMD_VIEWEND, 0);
    renderer_view = NULL;

    cod2_funcs_FX_DrawScheduledEffects = drawScheduledEffects;

    renderer_viewsRendered = true;
    return true;
}


// ======================================================================================================
// Hooks
// ======================================================================================================

// 10025b90 (gfx)    void R_RenderScene(struct refdef_t* refdef)
static void R_RenderScene(refdef_t* refdef)
{
    // CoD2x: the scene adds no commands when the renderer skips it (r_norefresh, no world)
    v_smoke_scene(refdef);
    GfxCmdArray* list = s_cmdlist;
    int usedBefore = list ? list->usedTotal : 0;

    // With additional views the effects must spawn also where the main view does not look: the scene updates the effects
    // (FX_DrawScheduledEffects) and an effect spawns its elements only when the previous frame of the main view could see
    // them (FxHelper::CullSpherePreviousFrame). No planes of the previous frame = nothing culled. The drawing of the main
    // view uses the planes of the current frame, it stays the same.
    FxHelper* fxHelper = fx_helper;
    int prevPlanes = 0;
    bool fxNoPrevCull = renderer_viewsLastFrame && fxHelper;
    renderer_viewsLastFrame = false;
    if (fxNoPrevCull) {
        prevPlanes = fxHelper->prevFramePlaneCount;
        fxHelper->prevFramePlaneCount = 0;
    }
    // CoD2x: End

    renderer_gfxOriginalRenderScene(refdef);

    // CoD2x: End of the effects without culling by the previous frame
    if (fxNoPrevCull && fxHelper == fx_helper && fxHelper->prevFramePlaneCount == 0)
        fxHelper->prevFramePlaneCount = prevPlanes;
    // CoD2x: End

    // CoD2x: callbacks of the modules after the scene, before the 2D drawing
    if (!list || list != s_cmdlist || list->usedTotal == usedBefore)
        return;
    renderer_inSceneCallbacks = true;
    for (int i = 0; i < renderer_sceneCallbacks.count; i++)
        renderer_sceneCallbacks.funcs[i](refdef);
    renderer_inSceneCallbacks = false;

    // After additional views back to the main view: the viewport (the 2D drawing keeps the last one), the effects camera
    // and the level of detail
    if (renderer_viewsRendered) {
        renderer_viewsRendered = false;
        renderer_viewsLastFrame = true;
        R_AddCmdSetViewport(refdef->x, refdef->y, refdef->width, refdef->height);
        CL_FX_AdjustCamera(refdef);
        gfx_funcs_R_SetLodOrigin(refdef);
    }
    // CoD2x: End
}

// 10022390 (gfx)    void R_EndFrame()
static void R_EndFrame()
{
    // CoD2x: callbacks of the modules - their commands are the last ones of the frame
    if (rg_registered) {
        for (int i = 0; i < renderer_endFrameCallbacks.count; i++)
            renderer_endFrameCallbacks.funcs[i]();
    }
    // CoD2x: End

    // CoD2x: the lagometer measures the time the main thread waits here for the graphics card
    lagometer_renderBegin();
    // CoD2x: End

    renderer_gfxOriginalEndFrame();

    // CoD2x: see above
    lagometer_renderEnd();
    // CoD2x: End

    // CoD2x: counted after the frame was given to the backend (renderer_getEndFrames)
    renderer_endFrames++;
    // CoD2x: End

    // CoD2x: a clip rectangle whose end did not fit into the commands of the frame is ended by the first command of the next one
    renderer_clearClip();
    // CoD2x: End
}

// 10012270 (gfx)    void R_ReleaseForShutdownOrReset()
static void R_ReleaseForShutdownOrReset()
{
    // CoD2x: The device can not be reset or destroyed while the modules hold its objects
    renderer_releaseModules();
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, (gfx_module_addr + RENDERER_RELEASE_FUNC), 0);
}


// ======================================================================================================
// D3D state helpers (backend)
// ======================================================================================================

/**
 * Creates the state block with the states set by record (once, true if it exists). The values set by record are only
 * placeholders: the engine state is kept in case the driver applies them while recording. The viewport is recorded too.
 */
bool renderer_stateCreate(renderer_stateBlock_t* state, IDirect3DDevice9* device, renderer_stateRecordFunc_t record) {
    if (state->block)
        return true;

    D3DVIEWPORT9 viewport;
    device->GetViewport(&viewport);

    IDirect3DStateBlock9* engineState = NULL;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &engineState)))
        return false;

    device->BeginStateBlock();
    record(device);
    device->SetViewport(&viewport);

    if (FAILED(device->EndStateBlock(&state->block)))
        state->block = NULL;

    engineState->Apply();
    engineState->Release();
    return state->block != NULL;
}

/** Saves the engine values of all states of the state block and the vertex declaration. */
void renderer_stateSave(renderer_stateBlock_t* state, IDirect3DDevice9* device) {
    state->block->Capture();
    device->GetVertexDeclaration(&state->savedDecl);
    device->GetFVF(&state->savedFVF);
}

/** Restores the engine values saved by renderer_stateSave. */
void renderer_stateRestore(renderer_stateBlock_t* state, IDirect3DDevice9* device) {
    state->block->Apply();
    if (state->savedDecl) {
        device->SetVertexDeclaration(state->savedDecl);
        state->savedDecl->Release();
        state->savedDecl = NULL;
    } else {
        device->SetFVF(state->savedFVF);
    }
}

/** Releases the state block, must be done before the device is reset or destroyed. */
void renderer_stateRelease(renderer_stateBlock_t* state) {
    if (state->block) { state->block->Release(); state->block = NULL; }
}

void renderer_drawQuad(IDirect3DDevice9* device, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1) {
    float quad[4][6] = { // x, y, z, rhw, u, v (-0.5 maps the pixel centers to the texel centers)
        { x0 - 0.5f, y0 - 0.5f, z, 1, u0, v0 },
        { x1 - 0.5f, y0 - 0.5f, z, 1, u1, v0 },
        { x0 - 0.5f, y1 - 0.5f, z, 1, u0, v1 },
        { x1 - 0.5f, y1 - 0.5f, z, 1, u1, v1 },
    };
    device->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
}


// ======================================================================================================
// Module
// ======================================================================================================

/** Called when the game loaded the renderer DLL (game start, vid_restart). */
void renderer_rendered() {
    renderer_patchedGfx = gfx_module_addr;

    // Our patches may already be there when this runs again for the same DLL (hot reload)
    void** slot = &rb_renderCommandTable[RENDERER_CMD_ID];
    if (*slot == NULL)
        patch_int32((unsigned int)slot, (int32_t)renderer_execCmd);
    else if (*slot != (void*)renderer_execCmd)
        logger_add("Renderer: render command %d is already used, CoD2x render commands are not available", RENDERER_CMD_ID);

    void** renderTargetSlot = &rb_renderCommandTable[RC_SET_RENDER_TARGET];
    if (*renderTargetSlot == (void*)(gfx_module_addr + RENDERER_RENDERTARGET_FUNC))
        patch_int32((unsigned int)renderTargetSlot, (int32_t)RB_SetRenderTargetCmd);
    else if (*renderTargetSlot != (void*)RB_SetRenderTargetCmd)
        logger_add("Renderer: unexpected render target command, additional views may draw over the screen");

    unsigned int target = renderer_callTarget(RENDERER_SETVIEWPORT_CALL);
    if (target == gfx_module_addr + RENDERER_SETVIEWPORT_FUNC)
        patch_call(gfx_module_addr + RENDERER_SETVIEWPORT_CALL, (unsigned int)R_AddCmdSetViewport);
    else if (target != (unsigned int)R_AddCmdSetViewport) {
        logger_add("Renderer: unexpected code at the viewport call, additional views are not available");
    }

    for (int i = 0; i < RENDERER_RELEASE_CALLS; i++)
        patch_call(gfx_module_addr + renderer_releaseCalls[i], (unsigned int)R_ReleaseForShutdownOrReset);
}

/** Called every frame on frame start. The engine fills gfx_funcs after the renderer is loaded (game start, vid_restart). */
void renderer_frame() {
    if (!gfx_module_addr || renderer_patchedGfx != gfx_module_addr)
        return;

    if (gfx_funcs_R_RenderScene && gfx_funcs_R_RenderScene != R_RenderScene) {
        renderer_gfxOriginalRenderScene = gfx_funcs_R_RenderScene;
        gfx_funcs_R_RenderScene = R_RenderScene;
    }
    if (gfx_funcs_R_EndFrame && gfx_funcs_R_EndFrame != R_EndFrame) {
        renderer_gfxOriginalEndFrame = gfx_funcs_R_EndFrame;
        gfx_funcs_R_EndFrame = R_EndFrame;
    }
}

/**
 * Called before the DLL is unloaded (hot reload), before the other renderer modules unload: waits until the render thread
 * finished the frame with our commands, releases the D3D objects of the modules and removes the patches.
 */
void renderer_unload() {
    if (gfx_funcs_R_RenderScene == R_RenderScene)
        gfx_funcs_R_RenderScene = renderer_gfxOriginalRenderScene;
    if (gfx_funcs_R_EndFrame == R_EndFrame)
        gfx_funcs_R_EndFrame = renderer_gfxOriginalEndFrame;

    if (renderer_patchedGfx && renderer_patchedGfx == gfx_module_addr) {
        // The render thread may still draw the previous frame with our commands and objects
        R_SyncRenderThread();
        renderer_releaseModules();

        if (renderer_cmdsAvailable())
            patch_int32((unsigned int)&rb_renderCommandTable[RENDERER_CMD_ID], 0);
        if (rb_renderCommandTable[RC_SET_RENDER_TARGET] == (void*)RB_SetRenderTargetCmd)
            patch_int32((unsigned int)&rb_renderCommandTable[RC_SET_RENDER_TARGET], gfx_module_addr + RENDERER_RENDERTARGET_FUNC);
        if (renderer_callTarget(RENDERER_SETVIEWPORT_CALL) == (unsigned int)R_AddCmdSetViewport)
            patch_call(gfx_module_addr + RENDERER_SETVIEWPORT_CALL, gfx_module_addr + RENDERER_SETVIEWPORT_FUNC);
        for (int i = 0; i < RENDERER_RELEASE_CALLS; i++)
            patch_call(gfx_module_addr + renderer_releaseCalls[i], gfx_module_addr + RENDERER_RELEASE_FUNC);
    }
    renderer_patchedGfx = 0;
}

// CoD2x owns the D3D device hooks. Save the previous handlers and only undo
// slots that are still ours when the renderer releases this device.
namespace {
struct DeviceSlot {
    void** slot;
    void* original;
    void* hook;
};
DeviceSlot smokeSlots[4]{};

template<typename Function>
void installDeviceSlot(DeviceSlot& entry, void** slot, Function hook, Function& original) {
    entry = {slot, *slot, reinterpret_cast<void*>(hook)};
    original = reinterpret_cast<Function>(entry.original);
    patch_int32((uintptr_t)slot, (int32_t)entry.hook);
}
}

void renderer_restoreSmokeDevice() {
    for (auto& s : smokeSlots) {
        if (s.slot && *s.slot == s.hook)
            patch_int32((uintptr_t)s.slot, (int32_t)s.original);
        s = {};
    }
}

bool renderer_smokeDevice(IDirect3DDevice9* device, renderer_reset_t reset, renderer_depth_t depth,
    renderer_viewport_t viewport, renderer_indexed_t indexed, renderer_reset_t& oldReset,
    renderer_depth_t& oldDepth, renderer_viewport_t& oldViewport, renderer_indexed_t& oldIndexed) {
    if (!device || device != d3d9_device)
        return false;
    void** table = *reinterpret_cast<void***>(device);
    if (smokeSlots[0].slot == table + 16)
        return true;
    renderer_restoreSmokeDevice();
    installDeviceSlot(smokeSlots[0], table + 16, reset, oldReset);
    installDeviceSlot(smokeSlots[1], table + 39, depth, oldDepth);
    installDeviceSlot(smokeSlots[2], table + 47, viewport, oldViewport);
    installDeviceSlot(smokeSlots[3], table + 82, indexed, oldIndexed);
    return true;
}
