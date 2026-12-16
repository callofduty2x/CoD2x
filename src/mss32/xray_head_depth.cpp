/*
 * Head info depth test - elements of the head info set to "when visible" (cg_head* = 1) are hidden behind the world per pixel, like the 3D
 * nation icon of the game (a sprite drawn with the depth test, RB_DrawSpriteCmd). The 2D elements are drawn by the game as usual (CG_DrawRotatedPic,
 * UI_DrawText), they only pass a stencil test:
 *   1. MARK - a quad over the whole screen at the depth of the head point, tested against the depth of the scene, sets the stencil bit
 *      XRAY_STENCIL_HEAD where the point is in front of the world and clears it where it is behind
 *   2. TEST_ON / TEST_OFF - around the element, the stencil test passes only where the bit is set
 *   3. CLEAR - clears the bit after the head info
 * The steps are render commands in the order of the 2D drawing: stretch pics with the material xray_headMarker, which is never drawn - the
 * backend function of the command (RB_StretchPicCmd) does the step instead.
 */

#include "xray.h"

#include <windows.h>
#include <d3d9.h>

#include "shared.h"
#include "drawing.h"
#include "renderer.h"
#include "xray_internal.h"
#include "../shared/cod2_client.h"

enum { XRAY_HEAD_MARK = 1, XRAY_HEAD_TEST_ON, XRAY_HEAD_TEST_OFF, XRAY_HEAD_CLEAR };
#define XRAY_HEAD_ELEMENT_SPACE 0x1000  // free space of the render command list needed to start an element (element + TEST_OFF + CLEAR)

static int xray_headMarker;                         // address = material of the head info commands
static bool xray_headDepthInstalled = false;        // RB_StretchPicCmd is in the render command table
static bool xray_headStencil = false;               // the last MARK made the stencil bit (the test can be used)
static bool xray_headStencilUsed = false;           // the bit was set since the last CLEAR
static bool xray_headTestOn = false;                // TEST_ON changed the stencil states

// Stencil states of TEST_ON, the engine values are saved and put back by TEST_OFF
static const D3DRENDERSTATETYPE xray_headTestStates[] = {
    D3DRS_STENCILENABLE, D3DRS_STENCILFUNC, D3DRS_STENCILREF, D3DRS_STENCILMASK, D3DRS_STENCILWRITEMASK, D3DRS_TWOSIDEDSTENCILMODE,
};
static const DWORD xray_headTestValues[] = { TRUE, D3DCMP_EQUAL, XRAY_STENCIL_HEAD, XRAY_STENCIL_HEAD, 0, FALSE };
#define XRAY_HEAD_TEST_STATES   (int)(sizeof(xray_headTestStates) / sizeof(xray_headTestStates[0]))
static DWORD xray_headTestSaved[XRAY_HEAD_TEST_STATES];


/** Puts back the stencil states saved by TEST_ON, only those the engine did not change since (its state cache must stay right). */
static void xray_headTestOff(IDirect3DDevice9* device) {
    if (!xray_headTestOn)
        return;
    xray_headTestOn = false;
    for (int i = 0; i < XRAY_HEAD_TEST_STATES; i++) {
        DWORD value;
        if (SUCCEEDED(device->GetRenderState(xray_headTestStates[i], &value)) && value == xray_headTestValues[i])
            device->SetRenderState(xray_headTestStates[i], xray_headTestSaved[i]);
    }
}

/**
 * MARK: sets the stencil bit where the head point (in view space: x right, y up, z forward) is in front of the world and clears it elsewhere.
 * The depth of the point is projected with the projection matrix of the scene, the same as the world was drawn with (depth range 0..1).
 */
static void xray_headDepthMark(IDirect3DDevice9* device, float x, float y, float z) {
    xray_headStencil = false;
    const GfxViewParms* viewParms = backEnd.viewParms;
    if (!viewParms || !xray_checkStencil(device) || !xray_createStateBlock(device))
        return;

    // Row vector times the D3D projection matrix (the engine passes it to SetTransform(D3DTS_PROJECTION))
    const float (*proj)[4] = viewParms->projectionMatrix.m;
    float clipZ = x * proj[0][2] + y * proj[1][2] + z * proj[2][2] + proj[3][2];
    float clipW = x * proj[0][3] + y * proj[1][3] + z * proj[2][3] + proj[3][3];
    if (clipW <= 0)
        return;
    float depth = clipZ / clipW;
    depth = depth < 0 ? 0 : depth > 1 ? 1 : depth;

    renderer_stateSave(&xray_state, device);
    xray_setFlatColor(device);
    device->SetRenderState(D3DRS_ZENABLE, TRUE);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
    xray_setDepthBias(device, 0);
    device->SetRenderState(D3DRS_STENCILENABLE, TRUE);
    device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
    device->SetRenderState(D3DRS_STENCILREF, XRAY_STENCIL_HEAD);
    device->SetRenderState(D3DRS_STENCILWRITEMASK, XRAY_STENCIL_HEAD);
    device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE);    // in front of the world: set
    device->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_ZERO);      // behind: cleared (only this bit, by the write mask)
    xray_drawDepthQuad(device, depth);
    renderer_stateRestore(&xray_state, device);

    xray_headStencil = true;
    xray_headStencilUsed = true;
}

/** CLEAR: clears the stencil bit on the whole screen. */
static void xray_headStencilClear(IDirect3DDevice9* device) {
    xray_headStencil = false;
    if (!xray_headStencilUsed || !xray_createStateBlock(device))
        return;
    xray_headStencilUsed = false;

    renderer_stateSave(&xray_state, device);
    xray_setFlatColor(device);
    xray_clearStencil(device, XRAY_STENCIL_HEAD);
    renderer_stateRestore(&xray_state, device);
}

/** Turns the head info test off and clears its stencil bit if the 2D drawing left them on (its last commands were not executed). */
void xray_headDepthReset() {
    if (!xray_headTestOn && !xray_headStencilUsed)
        return;
    IDirect3DDevice9* device = d3d9_device;
    renderer_flushTess();
    xray_headTestOff(device);
    xray_headStencilClear(device);
}

/** Does one step of the head info depth test, called by the backend in the order of the render commands. */
static void xray_headDepthCmd(int op, float x, float y, float z) {
    IDirect3DDevice9* device = d3d9_device;

    // The quads collected before the step are drawn with the states before it
    renderer_flushTess();

    switch (op) {
        case XRAY_HEAD_MARK:
            xray_headTestOff(device);
            xray_headDepthMark(device, x, y, z);
            break;

        case XRAY_HEAD_TEST_ON:
            if (!xray_headStencil || xray_headTestOn)
                break;
            for (int i = 0; i < XRAY_HEAD_TEST_STATES; i++) {
                if (FAILED(device->GetRenderState(xray_headTestStates[i], &xray_headTestSaved[i])))
                    return;     // nothing is changed yet, the element is drawn without the test
            }
            for (int i = 0; i < XRAY_HEAD_TEST_STATES; i++)
                device->SetRenderState(xray_headTestStates[i], xray_headTestValues[i]);
            xray_headTestOn = true;
            break;

        case XRAY_HEAD_TEST_OFF:
            xray_headTestOff(device);
            break;

        case XRAY_HEAD_CLEAR:
            xray_headTestOff(device);
            xray_headStencilClear(device);
            break;
    }
}


// 1002efe0 (gfx)    void RB_StretchPicCmd(void** execState)
void RB_StretchPicCmd(void** execState)
{
    // CoD2x: Steps of the head info depth test are stretch pics with the marker material (see xray_headDepthTest), they are not drawn
    const GfxCmdStretchPic* cmd = (const GfxCmdStretchPic*)*execState;
    if (cmd->material == &xray_headMarker) {
        // x = step, y, w, h = head point in view space
        xray_headDepthCmd((int)cmd->x, cmd->y, cmd->w, cmd->h);
        *execState = (void*)((const char*)cmd + cmd->header.byteCount);
        return;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, (gfx_module_addr + 0x0002efe0), 1, PUSH(execState));
}

/** RB_StretchPicCmd was put into the render command table (xray_rendered) or taken out (xray_unload). */
void xray_headDepthSetInstalled(bool installed) {
    xray_headDepthInstalled = installed;
    if (installed) {
        xray_headStencil = false;
        xray_headStencilUsed = false;
        xray_headTestOn = false;
    }
}


/** Adds a step of the head info depth test to the render commands. */
static void xray_addHeadDepthCmd(int op, float x, float y, float z) {
    static const float color[4] = { 1, 1, 1, 1 };
    R_AddCmdDrawStretchPic((float)op, x, y, z, 0, 0, 0, 0, color, &xray_headMarker);
}

/** True if the renderer can hide head info elements behind the world per pixel (xray_headDepthTest), it needs the stencil buffer. */
bool xray_headDepthAvailable() {
    return xray_headDepthInstalled && xray_hasStencil;
}

/**
 * Head info element drawn next is hidden behind the world per pixel, as if it was at the depth of the world point (the head info point
 * of the player). Marked = the depth of this point is already in the stencil (the next element of the same player), set to true.
 * Call xray_headDepthTestEnd after the element and xray_headDepthClear after the head info. False if the element can not be drawn (the render
 * command list is almost full, the end of the test could not be added).
 */
bool xray_headDepthTest(const vec3_t point, bool* marked) {
    // Free space as R_AddCmd* computes it. The test is started only when the whole element (a pic or a name, a few hundred bytes at most)
    // and its closing TEST_OFF and CLEAR commands surely fit, so the test can never stay on because the end was dropped.
    GfxCmdArray* list = s_cmdlist;
    if (!xray_headDepthAvailable() || !list)
        return false;
    int space = CMDLIST_SIZE - list->usedTotal + list->usedCritical - 0x2000;
    if (space < XRAY_HEAD_ELEMENT_SPACE)
        return false;

    if (!*marked) {
        // View space of D3D: x right, y up, z forward (viewaxis[1] points left)
        vec3_t delta;
        VectorSubtract(point, cg.refdef.vieworg, delta);
        xray_addHeadDepthCmd(XRAY_HEAD_MARK, -DotProduct(delta, cg.refdef.viewaxis[1]), DotProduct(delta, cg.refdef.viewaxis[2]), DotProduct(delta, cg.refdef.viewaxis[0]));
        *marked = true;
    }
    xray_addHeadDepthCmd(XRAY_HEAD_TEST_ON, 0, 0, 0);
    return true;
}

/** End of the head info element drawn with xray_headDepthTest. */
void xray_headDepthTestEnd() {
    xray_addHeadDepthCmd(XRAY_HEAD_TEST_OFF, 0, 0, 0);
}

/** End of the head info, clears the stencil bit if xray_headDepthTest marked any point. */
void xray_headDepthClear() {
    xray_addHeadDepthCmd(XRAY_HEAD_CLEAR, 0, 0, 0);
}
