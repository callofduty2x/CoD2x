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
 * Player colors - in a match every player of a team has its own color, sent in the entity state of the player (see playercolor.h). Used for
 * teammates of a dead or playing player: the name over the head (head.cpp) and the arrow on the compass (drawing.cpp). The player sees his
 * own color as an arrow in the middle of the compass. Spectators (and demo playback) see both teams, they keep the team colors.
 */

#include "teamcolor.h"

#include <string.h>

#include "shared.h"
#include "xray.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_player.h"
#include "../shared/cod2_server.h"
#include "../shared/game.h"
#include "../shared/playercolor.h"


static dvar_t* cg_teamColorCustom = NULL;  // 0 = the colors of the server (original), 1 = the own colors below
static dvar_t* cg_teamColorAllies = NULL;  // own color of allies ("r g b" 0 .. 1)
static dvar_t* cg_teamColorAxis = NULL;    // own color of axis

// Colors of the indexes sent by the server, the most distinct first (a team has usually 5 players), then for substitutes
static const float teamcolor_playerPalette[][3] = {
    { 1.00f, 0.20f, 0.20f },    // red
    { 0.20f, 0.90f, 0.20f },    // green
    { 0.20f, 0.50f, 1.00f },    // blue
    { 1.00f, 1.00f, 0.30f },    // yellow
    { 0.90f, 0.45f, 0.00f },    // orange
    { 0.75f, 0.40f, 1.00f },    // purple
    { 1.00f, 0.45f, 0.75f },    // pink
    { 0.20f, 0.95f, 0.85f },    // cyan
    { 1.00f, 1.00f, 1.00f },    // white
    { 0.70f, 0.50f, 0.30f },    // brown
};
#define TEAMCOLOR_PLAYER_PALETTE (int)(sizeof(teamcolor_playerPalette) / sizeof(teamcolor_playerPalette[0]))

static int teamcolor_playerIndex[MAX_CLIENTS];   // last known color index of every client, PLAYERCOLOR_NONE = none (team color)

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
 * Color of the player if it's a teammate of a dead or playing player (or the player himself) and has a color in the match, alpha 1. False
 * otherwise, then the caller uses its usual color.
 */
bool teamcolor_getPlayerColor(int clientNum, vec4_t color)
{
    if (clientNum < 0 || clientNum >= MAX_CLIENTS || teamcolor_playerIndex[clientNum] == PLAYERCOLOR_NONE)
        return false;
    if (xray_viewer != XRAY_VIEWER_DEAD && xray_viewer != XRAY_VIEWER_PLAYER)
        return false;
    int localTeam = clientInfo[cg.clientNum].team;
    if (localTeam != TEAM_AXIS && localTeam != TEAM_ALLIES)
        return false;
    clientInfo_t* ci = &clientInfo[clientNum];
    if (ci->infoValid != qtrue || ci->team != localTeam)
        return false;

    const float* rgb = teamcolor_playerPalette[teamcolor_playerIndex[clientNum] % TEAMCOLOR_PLAYER_PALETTE];
    color[0] = rgb[0];
    color[1] = rgb[1];
    color[2] = rgb[2];
    color[3] = 1.0f;
    return true;
}


/**
 * Reads the colors of the players in the snapshot from their entity state (the own one from the playerState), once per frame. A player out of
 * the snapshot keeps its last color until he leaves the server: the compass shows also far teammates, their position comes in
 * ps.iCompassFriendInfo without an entity.
 * Nobody has a color when not in game or on a server older than PLAYERCOLOR_PROTOCOL (vanilla and older CoD2x servers look like vanilla).
 */
void teamcolor_frame()
{
    bool server = clientState == CLIENT_STATE_ACTIVE && g_cod2x->value.integer >= PLAYERCOLOR_PROTOCOL;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!server || !clientInfo[i].infoValid) {
            teamcolor_playerIndex[i] = PLAYERCOLOR_NONE;
            continue;
        }
        centity_t* cent = &cg_entities[i];
        if (!(cent->currentValid & 1) || cent->currentState.eType != ET_PLAYER)
            continue;
        // A value that is not 0 and has no index is from the killcam (see playercolor_unpack), the last color is still right
        int index = playercolor_unpack(cent->currentState.playerColor);
        if (index != PLAYERCOLOR_NONE || cent->currentState.playerColor == 0)
            teamcolor_playerIndex[i] = index;
    }

    // The player himself, or the one he follows: his entity is not in the snapshot
    if (server && cg.snap) {
        int clientNum = cg.snap->ps.clientNum;
        if (clientNum >= 0 && clientNum < MAX_CLIENTS && clientInfo[clientNum].infoValid)
            teamcolor_playerIndex[clientNum] = playercolor_unpack(cg.snap->ps.playerColor);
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
