/*
 * Colors of the teams picked by the player.
 *
 * Vanilla: the color of a team is the cvar g_TeamColor_Allies / g_TeamColor_Axis ("r g b", 0 .. 1) the scripts of the
 * server set. The game reads them by their name: for the text colors ^8 (allies) and ^9 (axis) and for the names and
 * icons cgame draws in the color of a team.
 *
 * The server can not be overridden by the player: g_TeamColor_* are registered by the game with DVAR_CONFIG (0x100), the
 * server sends them in the config strings 142 .. 333 at every map start (the stock _scoreboard.gsc sets the color of the
 * nation of the map: americans green, british blue, russians red, germans grey) and cgame copies them over the cvars of
 * the player (0x004d0750, CG_Init) - players kept their own color by binding "set g_TeamColor_Allies ..." to keys.
 *
 * CoD2x: with cg_teamColorCustom 1 the colors cg_teamColorAllies / cg_teamColorAxis of the player are used instead
 * (saved in the config). The lookups of the game are replaced at their call sites, CoD2x code uses teamcolor_getDvar:
 * x-ray (its team colors are also the names over the head, drawing.cpp) and the radar.
 * It changes only the screen of the player, so it is not tied to the version of the server.
 */

#include "teamcolor.h"

#include <string.h>

#include "shared.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_player.h"


static dvar_t* cg_teamColorCustom = NULL;  // 0 = the colors of the server (original), 1 = the own colors below
static dvar_t* cg_teamColorAllies = NULL;  // own color of allies ("r g b" 0 .. 1)
static dvar_t* cg_teamColorAxis = NULL;    // own color of axis


/**
 * The cvar with the color of the team ("r g b", read with Dvar_StringToColor): the own one with cg_teamColorCustom, else
 * the one of the server. NULL without both.
 */
dvar_t* teamcolor_getDvar(int team)
{
    if (cg_teamColorCustom && cg_teamColorCustom->value.boolean) {
        dvar_t* own = team == TEAM_ALLIES ? cg_teamColorAllies : team == TEAM_AXIS ? cg_teamColorAxis : NULL;
        if (own && own->value.string[0])
            return own;
    }
    if (team == TEAM_ALLIES)
        return Dvar_GetDvarByName("g_TeamColor_Allies");
    if (team == TEAM_AXIS)
        return Dvar_GetDvarByName("g_TeamColor_Axis");
    return NULL;
}

/** Called instead of Dvar_GetDvarByName where the game looks up the color of a team. */
// 004373a0    struct dvar_s* Dvar_GetDvarByName(char* name)
static dvar_t* teamcolor_getDvarByName(const char* name)
{
    if (!strcmp(name, "g_TeamColor_Allies"))
        return teamcolor_getDvar(TEAM_ALLIES);
    if (!strcmp(name, "g_TeamColor_Axis"))
        return teamcolor_getDvar(TEAM_AXIS);
    return Dvar_GetDvarByName(name);
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void teamcolor_init()
{
    enum dvarFlags_e flags = (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET);
    cg_teamColorCustom = Dvar_RegisterBool("cg_teamColorCustom", false, flags);
    // The defaults of the game (G_RegisterDvars), so the own colors start from something
    cg_teamColorAllies = Dvar_RegisterString("cg_teamColorAllies", "0.5 0.5 1", flags);
    cg_teamColorAxis = Dvar_RegisterString("cg_teamColorAxis", "1 0.5 0.5", flags);
}

/** Called before the entry point is called. Used to patch the memory. */
void teamcolor_patch()
{
    // 004033c0: colors of the text codes ^8 and ^9, updated every frame (CL_Frame)
    patch_call(0x004033c6, (unsigned int)teamcolor_getDvarByName);
    patch_call(0x0040340b, (unsigned int)teamcolor_getDvarByName);

    // 004d9e50: color of a team in cgame
    patch_call(0x004d9e88, (unsigned int)teamcolor_getDvarByName);
}
