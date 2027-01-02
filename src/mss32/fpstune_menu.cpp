#include "fpstune.h"
#include "fpstune_internal.h"

#include "shared.h"
#include "drawing.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_menu.h"

// Menus of fpstune: the buttons over the game (ui_mp/cod2x_fpstune.menu) and the popups of Options - Graphics that choose
// the test (ui_mp/cod2x_options_graphics.menu).

#define FPSTUNE_MENU_NAME           "cod2x_fpstune"
#define FPSTUNE_MENU_POPUPS         "cod2x_fpstune_"    // the names of the popups start with it

// Buttons of the menu, ui_fpstune
enum {
    FPSTUNE_MENU_NONE,          // the menu is closed
    FPSTUNE_MENU_RUNNING,       // Cancel
    FPSTUNE_MENU_RESULT,        // Close, Run Again (nothing was changed)
    FPSTUNE_MENU_CHANGED,       // Save, Restore, Run Again
};

static dvar_t* ui_fpstune;                  // buttons of the menu, FPSTUNE_MENU_*
static dvar_t* ui_fpstune_goal;             // the test chosen in the popups: goal, length and the rows of Advanced
static dvar_t* ui_fpstune_length;
static dvar_t* ui_fpstune_timer;
static dvar_t* ui_fpstune_sleep;
static dvar_t* ui_fpstune_priority;
static dvar_t* ui_fpstune_processors;
static dvar_t* ui_fpstune_times[FPSTUNE_LENGTHS];   // texts of the popups: how long the goal takes with every length
static dvar_t* ui_fpstune_total;            // ... and the test of Advanced, "-" = nothing to measure


// Name of the menu that has the focus, "" = none is open
static const char* fpstune_menu_getFocusedName()
{
    menuDef_t* focused = (cls_keyCatchers & KEYCATCH_UI) ? Menu_GetFocused(ui_displayContext) : NULL;
    return focused && focused->window.name ? focused->window.name : "";
}

/** The goal chosen in the popup, FPSTUNE_GOAL_*. */
int fpstune_menu_getGoal()
{
    return ui_fpstune_goal->value.integer;
}

/** The test chosen in the popup Advanced. */
fpstune_test_t fpstune_menu_getAdvanced()
{
    fpstune_test_t test = { ui_fpstune_goal->value.integer, ui_fpstune_length->value.integer, ui_fpstune_timer->value.integer, {} };

    test.settings[FPSTUNE_TIMER] = test.resolutions != FPSTUNE_RESOLUTIONS_NONE;
    test.settings[FPSTUNE_LIMITER] = ui_fpstune_sleep->value.boolean;
    test.settings[FPSTUNE_PRIORITY] = ui_fpstune_priority->value.boolean;
    test.settings[FPSTUNE_AFFINITY] = ui_fpstune_processors->value.boolean;
    return test;
}

// Text of a popup: how long the test takes, in steps of 10 seconds, "-" = there is nothing to choose from
static void fpstune_menu_setTimeText(dvar_t* dvar, const fpstune_test_t* test)
{
    int seconds = (fpstune_test_getSeconds(test, fpstune_game_getPlayerLimit()) + 9) / 10 * 10;
    const char* text = seconds ? va("%i:%02i min", seconds / 60, seconds % 60) : "-";

    if (strcmp(dvar->value.string, text)) {
        Dvar_SetString(dvar, text);
    }
}

/** The times of the tests while one of the popups that choose the test is open. */
void fpstune_menu_updatePopups()
{
    if (!ui_fpstune_total || fpstune_isRunning() ||
        strncasecmp(fpstune_menu_getFocusedName(), FPSTUNE_MENU_POPUPS, strlen(FPSTUNE_MENU_POPUPS))) {
        return;
    }
    for (int length = 0; length < FPSTUNE_LENGTHS; length++) {
        fpstune_test_t preset = fpstune_test_getPreset(fpstune_menu_getGoal(), length);
        fpstune_menu_setTimeText(ui_fpstune_times[length], &preset);
    }
    fpstune_test_t advanced = fpstune_menu_getAdvanced();
    fpstune_menu_setTimeText(ui_fpstune_total, &advanced);
}

// The buttons for the state of the tuning, FPSTUNE_MENU_*. Only while the player is in the map.
static int fpstune_menu_getButtons()
{
    if (!fpstune_game_isInMap()) {
        return FPSTUNE_MENU_NONE;
    }
    switch (fpstune_state) {
        case FPSTUNE_WARMUP:
        case FPSTUNE_TESTING:
        case FPSTUNE_SWEEP:
            return FPSTUNE_MENU_RUNNING;
        case FPSTUNE_RESULT:
            if (!fpstune_finished) {
                return FPSTUNE_MENU_NONE;
            }
            return fpstune_restorable ? FPSTUNE_MENU_CHANGED : FPSTUNE_MENU_RESULT;
        default:
            return FPSTUNE_MENU_NONE;
    }
}

/**
 * The menu with the buttons over the game, while the player is in the map of the tuning. While it measures it is the
 * only menu: the menus the server opens for a new player (server info, team) are closed, the player sees the game.
 * With the result another menu the player opened (ESC) stays.
 */
void fpstune_menu_update()
{
    // Also when the tuning ended: the menu is closed
    if (!ui_fpstune || (fpstune_state == FPSTUNE_IDLE && ui_fpstune->value.integer == FPSTUNE_MENU_NONE)) {
        return;
    }

    int buttons = fpstune_menu_getButtons();
    if (ui_fpstune->value.integer != buttons) {
        Dvar_SetInt(ui_fpstune, buttons);
    }

    bool open = !strcasecmp(fpstune_menu_getFocusedName(), FPSTUNE_MENU_NAME);
    if (buttons == FPSTUNE_MENU_NONE) {
        if (open) {
            UI_SetActiveMenu(0);
        }
        return;
    }
    if (open) {
        return;
    }
    if (cls_keyCatchers & KEYCATCH_UI) {
        if (buttons != FPSTUNE_MENU_RUNNING && Menu_GetFocused(ui_displayContext)) {
            return;
        }
        UI_SetActiveMenu(0);
    }
    CL_SetKeyCatchers(cls_keyCatchers | KEYCATCH_UI);
    Menus_OpenByName(FPSTUNE_MENU_NAME, ui_displayContext);
}

/** Registers the cvars of the menus. */
void fpstune_menu_init()
{
    ui_fpstune = Dvar_RegisterInt("ui_fpstune", FPSTUNE_MENU_NONE, FPSTUNE_MENU_NONE, FPSTUNE_MENU_CHANGED, (enum dvarFlags_e)0);

    // The popups. Not saved: the choice stays until the game is closed
    const enum dvarFlags_e flags = DVAR_CHANGEABLE_RESET;
    ui_fpstune_goal = Dvar_RegisterInt("ui_fpstune_goal", FPSTUNE_GOAL_STABLE, 0, FPSTUNE_GOALS - 1, flags);
    ui_fpstune_length = Dvar_RegisterInt("ui_fpstune_length", FPSTUNE_LENGTH_NORMAL, 0, FPSTUNE_LENGTHS - 1, flags);
    ui_fpstune_timer = Dvar_RegisterInt("ui_fpstune_timer", FPSTUNE_RESOLUTIONS_LIST, 0, FPSTUNE_RESOLUTIONS_FINE, flags);
    ui_fpstune_sleep = Dvar_RegisterBool("ui_fpstune_sleep", true, flags);
    ui_fpstune_priority = Dvar_RegisterBool("ui_fpstune_priority", true, flags);
    ui_fpstune_processors = Dvar_RegisterBool("ui_fpstune_processors", true, flags);
    ui_fpstune_times[FPSTUNE_LENGTH_SHORT] = Dvar_RegisterString("ui_fpstune_time_short", "", flags);
    ui_fpstune_times[FPSTUNE_LENGTH_NORMAL] = Dvar_RegisterString("ui_fpstune_time_normal", "", flags);
    ui_fpstune_times[FPSTUNE_LENGTH_LONG] = Dvar_RegisterString("ui_fpstune_time_long", "", flags);
    ui_fpstune_total = Dvar_RegisterString("ui_fpstune_total", "-", flags);
}
