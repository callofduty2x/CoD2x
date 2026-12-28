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
 * x-ray (its team colors are also the names over the head, head.cpp) and the radar.
 * It changes only the screen of the player, so it is not tied to the version of the server.
 *
 * Player colors - the scripts of the server can give every player his own color (see playercolor.h). The server sends the ones of the mates of
 * the player, who they are is only its decision. Used by a dead or playing player: the name over the head (head.cpp) and the arrow on the compass
 * (drawing.cpp). The player sees his own color as an arrow in the middle of the compass. Spectators (and demo playback) see both teams, they
 * keep the team colors.
 */

#include "teamcolor.h"

#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "client_data.h"
#include "xray.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_player.h"
#include "../shared/cod2_server.h"
#include "../shared/data_format.h"


static dvar_t* cg_teamColorCustom = NULL;  // 0 = the colors of the server (original), 1 = the own colors below
static dvar_t* cg_teamColorAllies = NULL;  // own color of allies ("r g b" 0 .. 1)
static dvar_t* cg_teamColorAxis = NULL;    // own color of axis

static struct { bool set; float rgb[3]; } teamcolor_players[MAX_CLIENTS];   // colors of the mates, not set = the color of the team


/** The cvar with the color the player has set for the team (cg_teamColorCustom), NULL = he has not. */
dvar_t* teamcolor_getOwnDvar(int team)
{
    if (!cg_teamColorCustom || !cg_teamColorCustom->value.boolean)
        return NULL;
    dvar_t* own = team == TEAM_ALLIES ? cg_teamColorAllies : team == TEAM_AXIS ? cg_teamColorAxis : NULL;
    return own && own->value.string[0] ? own : NULL;
}

/**
 * The cvar with the color of the team ("r g b", read with Dvar_StringToColor): the own one with cg_teamColorCustom, else
 * the one of the server. NULL without both.
 */
dvar_t* teamcolor_getDvar(int team)
{
    if (dvar_t* own = teamcolor_getOwnDvar(team))
        return own;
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

/**
 * Color of the player if it's a mate of a dead or playing player (or the player himself) and the server has given him one, alpha 1. False
 * otherwise, then the caller uses its usual color.
 */
bool teamcolor_getPlayerColor(int clientNum, vec4_t color)
{
    if (clientNum < 0 || clientNum >= MAX_CLIENTS || !teamcolor_players[clientNum].set || clientInfo[clientNum].infoValid != qtrue)
        return false;
    if (xray_viewer != XRAY_VIEWER_DEAD && xray_viewer != XRAY_VIEWER_PLAYER)
        return false;
    memcpy(color, teamcolor_players[clientNum].rgb, sizeof(teamcolor_players[clientNum].rgb));
    color[3] = 1.0f;
    return true;
}

#if DEBUG
/** Color the server sent for the player as "rrggbb", "-" = he has none or he is not a mate. Printed by the commands for the tests. */
std::string teamcolor_getPlayerText(int clientNum)
{
    if (clientNum < 0 || clientNum >= MAX_CLIENTS || !teamcolor_players[clientNum].set)
        return "-";
    return data_format_makeColor(teamcolor_players[clientNum].rgb);
}
#endif


/**
 * Reads the colors of the mates when the server sent new ones (SERVER_DATA_TEAM_COLORS, teams_format.h). Nobody has a color in the menus and on
 * a server that does not send them (vanilla and older CoD2x).
 */
void teamcolor_frame()
{
    static int change = -1;         // also in the first frame
    if (!client_data_isNew(SERVER_DATA_TEAM_COLORS, &change))
        return;
    for (auto& player : teamcolor_players)
        player.set = false;
    for (const std::string& record : data_format_split(client_data_get(SERVER_DATA_TEAM_COLORS), ',')) {
        std::vector<std::string> fields = data_format_split(record, '.');
        int clientNum;
        if (fields.size() >= 2 && sscanf(fields[0].c_str(), "%d", &clientNum) == 1 && clientNum >= 0 && clientNum < MAX_CLIENTS)
            teamcolor_players[clientNum].set = data_format_parseColor(fields[1], teamcolor_players[clientNum].rgb);
    }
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
