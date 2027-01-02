#include "drawing.h"

#include <float.h>

#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "demo.h"
#include "error.h"
#include "fpstune.h"
#include "lagometer.h"
#include "radar.h"
#include "system_trace.h"
#include "teamcolor.h"
#include "window.h"
#include "shared.h"

#define cg_hudCompassSize           (*((dvar_t**)0x0166bb34))

vec4_t colWhite			    = { 1, 1, 1, 1 };
vec4_t colBlack			    = { 0, 0, 0, 1 };
vec4_t colGreen			    = { 0, 1, 0, 1 };
vec4_t colBlue			    = { 0, 0, 1, 1 };


dvar_t* cg_drawSpectatedPlayerName = NULL;
dvar_t* cg_drawCompass = NULL;
dvar_t* cg_hudCompassOffsetX = NULL;
dvar_t* cg_hudCompassOffsetY = NULL;
dvar_t* cg_debugBullets = NULL;



/**
 * Drawing of the text "following" and player name in top center of the screen when spectating.
 */
int CG_DrawFollow() {

    if (!cg_drawSpectatedPlayerName->value.boolean) {
        return 0;
    }

    int drawed = 0;
    ASM_CALL(RETURN(drawed), 0x004cba90);
    return drawed;
}

struct compass_hud_data {
    float x;
    float y;
    float w;
    float h;
    horizontalAlign_e horizontalAlign;
    verticalAlign_e verticalAlign;
};

/** Drawing of the rotating image of compass */
void CG_DrawPlayerCompass(void* shader, vec4_t* color) {
    compass_hud_data* data; ASM__movr(data, "esi");

    radar_draw();

    if (!cg_drawCompass->value.boolean)
        return;

    data->x += cg_hudCompassOffsetX->value.decimal;
    data->y += cg_hudCompassOffsetY->value.decimal;

    ASM_CALL(RETURN_VOID, 0x004c5400, 2, ESI(data), PUSH(shader), PUSH(color));
}

/** Drawing of the objectives on the compass. */
void CG_DrawPlayerCompassObjectives(compass_hud_data* data, vec4_t* color) {

    if (!cg_drawCompass->value.boolean)
        return;

    data->x += cg_hudCompassOffsetX->value.decimal;
    data->y += cg_hudCompassOffsetY->value.decimal;

    ASM_CALL(RETURN_VOID, 0x004c5620, 2, PUSH(data), PUSH(color));
}

/**
 * Arrow of the player himself in the middle of the compass, in his player color - the teammates see it over his head and on their
 * compass, he had no way to know it. Only when the script has given him one (see teamcolor.cpp). Smaller than the arrows of
 * teammates, it always points up: the compass turns with the player. When following a teammate it is the arrow of the teammate.
 */
static void drawing_ownCompassArrow(const compass_hud_data* data, float colorAlpha) {
    vec4_t color;
    if (!cg.snap || !teamcolor_getPlayerColor(cg.snap->ps.clientNum, color))
        return;

    float alpha = CG_FadeHudMenu(hud_fade_compass, cg_compassFadeTime, (int32_t)(hud_fade_compass->value.decimal * 1000.0f));
    if (alpha > colorAlpha)
        alpha = colorAlpha;
    if (alpha <= 0.0f)
        return;
    color[3] = alpha;

    // The compass grows up and to the right with cg_hudCompassSize, the arrow of a teammate is 10 x 10
    float scale = cg_hudCompassSize->value.decimal;
    float centerX = data->x + data->w * scale * 0.5f;
    float centerY = data->y + data->h - data->h * scale * 0.5f;
    float size = 7.0f * scale;
    materialHandle_t* material = CG_RegisterMaterialNoMip("compass_friendly_w", MATERIAL_TYPE_DEFAULT);
    UI_DrawHandlePic(centerX - size * 0.5f, centerY - size * 0.5f, size, size,
        data->horizontalAlign, data->verticalAlign, color, material);
}

/** Drawing of the players on the compass. */
void CG_DrawCompassFriendlies(compass_hud_data* data, vec4_t* color) {
    if (!cg_drawCompass->value.boolean)
        return;

    data->x += cg_hudCompassOffsetX->value.decimal;
    data->y += cg_hudCompassOffsetY->value.decimal;

    ASM_CALL(RETURN_VOID, 0x004dafe0, 2, PUSH(data), PUSH(color));

    drawing_ownCompassArrow(data, (*color)[3]); // over the arrows of the teammates, they are bigger
}

// 004c2300    void CG_DrawRotatedPicPhysical(float x, float y, float w, float h, float rotation, float* color, void* material)
static void CG_DrawRotatedPicPhysical(float x, float y, float w, float h, float rotation, float* color, void* material)
{
    // CoD2x: Arrow of a teammate in its player color, drawn with a white copy of the arrow (objective_friendly is green).
    // Hooked only for the friendly arrow in CG_DrawCompassFriendlies (004db83a). The client of the arrow is the loop counter of the caller,
    // a local next to the color it passes: color = &[esp+0x80] (004db818), client = [esp+0x50] (004db36e). The loop also keeps a pointer
    // into the compass entries of the clients, [esp+0x58] = 0x151a65c + client * 0x1c - when both locals do not agree, the call did
    // not come from that loop (the arrow keeps its usual color).
    int clientNum = *(int*)((char*)color - 0x30);
    uintptr_t entry = *(uintptr_t*)((char*)color - 0x28);
    vec4_t playerColor;
    if (entry == 0x0151a65c + (uintptr_t)clientNum * 0x1c && teamcolor_getPlayerColor(clientNum, playerColor)) {
        playerColor[3] = color[3];
        color = playerColor;
        material = CG_RegisterMaterialNoMip("compass_friendly_w", MATERIAL_TYPE_DEFAULT);
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004c2300, 7, PUSH(x), PUSH(y), PUSH(w), PUSH(h), PUSH(rotation), PUSH(color), PUSH(material));
}

/** Draws the background for the compass. */
void __cdecl CG_DrawPlayerCompassBack(void* shader, vec4_t* color) {
    compass_hud_data* data; ASM__movr(data, "esi");

    if (!cg_drawCompass->value.boolean)
        return;

    data->x += cg_hudCompassOffsetX->value.decimal;
    data->y += cg_hudCompassOffsetY->value.decimal;

    ASM_CALL(RETURN_VOID, 0x004c5510, 2, ESI(data), PUSH(shader), PUSH(color));
}


void CG_BulletHitEvent() {
    int32_t clientNum;
    int32_t sourceEntityNum;
    vec3_t* end;

    ASM__movr(clientNum, "eax");
    ASM__movr(sourceEntityNum, "ecx");
    ASM__movr(end, "esi");

    // CoD2x: Debug bullets
    if (cg_debugBullets->value.boolean) {
        Com_Printf("CG_BulletHitEvent called: clientNum=%d, sourceEntityNum=%d, end=(%.2f, %.2f, %.2f)\n", clientNum, sourceEntityNum, (*end)[0], (*end)[1], (*end)[2]);

        CL_AddDebugCrossPoint(*end, 3, colorRed, 1000, 0, 0);

        vec3_t start;
        int result = CG_CalcMuzzlePoint(start, clientNum, sourceEntityNum);

        if (result) {
            CL_AddDebugLine(start, *end, colorYellow, 1000, 0, 0);
        }
    }
    // CoD2x: End

    ASM_CALL(RETURN_VOID, 0x004d7a50, 0, EAX(clientNum), ECX(sourceEntityNum), ESI(end));
}


// Help web page removed, fixed crash when getting translations
void Sys_DirectXFatalError() {
    // CoD2x: reported, freeze detection stopped while the box is shown
    error_fatalMessageBox(NULL, "DirectX(R) encountered an unrecoverable error.", "DirectX Error", MB_OK | MB_ICONERROR);
    system_trace_stop(); // of a running lagometer recording, it can not be stopped when the process ends
    // CoD2x: End
    ExitProcess(-1);
}


/** This function is called after all 2D drawing is done */
void drawing_end(int num) {

    //UI_DrawText("CoD2x Mod", INT_MAX, fontNormal, 10.0f, 50.0f, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, 1.0f, colWhite, TEXT_STYLE_NORMAL);

    demo_drawing();
    lagometer_record_draw();    // bar of the recording (command "lagometer"), in the game and in the menus, over the HUD
    fpstune_draw();             // state of the tuning (command "fpstune")

    uint32_t addr = *(uint32_t*)0x0068a2b8;
    ASM_CALL(RETURN_VOID, addr, 1, PUSH(num));
}



/** Cursor of the UI menus in real screen pixels, with the precision of a pixel (window_getMenuCursor). */
void drawing_getMenuCursor(float* x, float* y)
{
    // The cursor is drawn with the fullscreen aligns (UI_Refresh)
    float w = 0.0f, h = 0.0f;
    window_getMenuCursor(x, y);
    CalcScreenPlacement(x, y, &w, &h, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_FULLSCREEN);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void drawing_init() {
    cg_drawSpectatedPlayerName = Dvar_RegisterBool("cg_drawSpectatedPlayerName", true, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    // Saved to the config: settings of the player (options menu, HUD)
    cg_drawCompass = Dvar_RegisterBool("cg_drawCompass", true, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    cg_hudCompassOffsetX = Dvar_RegisterFloat("cg_hudCompassOffsetX", 0.0f, -DRAWING_MAX_SCREEN_WIDTH, DRAWING_MAX_SCREEN_WIDTH, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    cg_hudCompassOffsetY = Dvar_RegisterFloat("cg_hudCompassOffsetY", 0.0f, -480.0f, 480.0f, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    // cg_hudCompassSize has a slider: registered like cgame does (CG_RegisterDvars), so it is a number also out of a match.
    // The sliders and their values work only with float cvars - the value next to a slider of an integer cvar crashes the
    // game (it reads the number as a text), a text of the config has no value.
    Dvar_RegisterFloat("cg_hudCompassSize", 1.0f, 0.0f, FLT_MAX, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    // A cvar of cgame too: until it is registered, its default is the value of the config and the options menu can not reset it
    Dvar_RegisterInt("cg_cursorHints", 4, 0, 4, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));

    cg_debugBullets = Dvar_RegisterBool("cg_debugBullets", false, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET | DVAR_CHEAT));
}

/** Called before the entry point is called. Used to patch the memory. */
void drawing_patch() {
    patch_call(0x004cbdce, (unsigned int)CG_DrawFollow);

    patch_call(0x004c6870, (unsigned int)CG_DrawPlayerCompass);
    patch_call(0x004c6884, (unsigned int)CG_DrawPlayerCompassBack);
    patch_call(0x004c6898, (unsigned int)CG_DrawPlayerCompassObjectives);
    patch_call(0x004c68e8, (unsigned int)CG_DrawCompassFriendlies);
    patch_call(0x004db83a, (unsigned int)CG_DrawRotatedPicPhysical);    // 004db83a  call CG_DrawRotatedPicPhysical   (friendly arrow in CG_DrawCompassFriendlies)

    patch_call(0x004d7bce, (unsigned int)CG_BulletHitEvent);

    // Make tracers visible also for 1st person view
    //patch_byte(0x004d7a91, 0x74); // Always jump
    //patch_byte(0x004d7a89, 0xeb); // Always jump

    // Improve DirectX error message
    patch_int32(0x0040fcf5 + 4, (unsigned int)Sys_DirectXFatalError);

    // Patch end view func
    patch_call(0x00414a8c, (unsigned int)drawing_end);
    patch_nop(0x00414a8c + 5, 1); // Nop rest of the call function, because its calling through pointer
}
