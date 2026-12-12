/*
 * The game behind the menus in a match.
 *
 * Vanilla: while a fullscreen menu is open (the main menu, its background bg), SCR_UpdateScreenInternal runs the frame of
 * cgame without drawing it (CG_DrawActiveFrame(0)) and the menus are drawn over the picture of ui_mp/background.menu - in a
 * match the game can not be seen while the Options are changed.
 *
 * CoD2x: in a match (clientState ACTIVE) with Show Game, SCR_UpdateScreenInternal is told that no fullscreen menu is
 * open, so it draws the game (CG_DrawActiveFrame(1)) and the menus over it. Only this call is changed - the keys and the
 * other uses of a fullscreen menu stay. The picture of the background is hidden by ui_background_hide (the
 * background_image of ui_mp/background.menu).
 *
 * Show Game: the toggle button of the Options in a match (ui_showGame, the buttons are chosen by ui_options_showGame). It
 * also turns off the darkening of the Options (ui_background_dim, set by the buttons) and hides the preview of the
 * section (ui_options_previewShown in place of ui_options_preview), to see a change of the filmtweaks on the game.
 */

#include "menu_background.h"

#include "shared.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"

static dvar_t* ui_showGame = NULL;
static dvar_t* ui_background_hide = NULL;
static dvar_t* ui_options_showGame = NULL;
static dvar_t* ui_options_previewShown = NULL;


/** True when the game is drawn behind the menus: Show Game in a match. */
static bool menu_background_showGame()
{
    // The hook can run before the cvar is registered
    if (!ui_showGame || clientState != CLIENT_STATE_ACTIVE)
        return false;
    return ui_showGame->value.boolean;
}

// 005422f0    int32_t Menus_AnyFullScreenVisible(void* dc @ ecx)
// Hooked in SCR_UpdateScreenInternal (0x0041495a): no fullscreen menu while the game is drawn behind the menus
static int __fastcall Menus_AnyFullScreenVisible_SCR(void* dc)
{
    // CoD2x: the game behind the menus
    if (menu_background_showGame())
        return 0;
    // CoD2x: End

    // Call the original function
    return ((int (__fastcall*)(void*))0x005422f0)(dc);
}


/** Called every frame on frame start. */
void menu_background_frame()
{
    if (!ui_showGame)
        return;

    bool inMatch = clientState == CLIENT_STATE_ACTIVE;

    // Show Game ends with the match, the darkening of the Options comes back
    if (ui_showGame->value.boolean && !inMatch)
    {
        Dvar_SetBool(ui_showGame, false);
        Dvar_SetFromStringByName("ui_background_dim", "1");
    }

    // The picture of the background is hidden while the game is drawn behind it
    bool hide = menu_background_showGame();
    if (ui_background_hide->value.boolean != hide)
        Dvar_SetBool(ui_background_hide, hide);

    // The buttons of Show Game: 0 none (not in a match), 1 Show Game, 2 Hide Game
    int button = !inMatch ? 0 : ui_showGame->value.boolean ? 2 : 1;
    if (ui_options_showGame->value.integer != button)
        Dvar_SetInt(ui_options_showGame, button);

    // The preview of the section, hidden by Show Game
    const char* preview = ui_showGame->value.boolean ? "0" : Dvar_GetString("ui_options_preview");
    if (strcmp(ui_options_previewShown->value.string, preview) != 0)
        Dvar_SetString(ui_options_previewShown, preview);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void menu_background_init()
{
    ui_showGame = Dvar_RegisterBool("ui_showGame", false, (enum dvarFlags_e)0);
    ui_background_hide = Dvar_RegisterBool("ui_background_hide", false, (enum dvarFlags_e)0);
    ui_options_showGame = Dvar_RegisterInt("ui_options_showGame", 0, 0, 2, (enum dvarFlags_e)0);
    ui_options_previewShown = Dvar_RegisterString("ui_options_previewShown", "0", (enum dvarFlags_e)0);
}

/** Called before the entry point is called. Used to patch the memory. */
void menu_background_patch()
{
    patch_call(0x0041495a, (unsigned int)Menus_AnyFullScreenVisible_SCR);   // call Menus_AnyFullScreenVisible (ecx = menu_data)
}
