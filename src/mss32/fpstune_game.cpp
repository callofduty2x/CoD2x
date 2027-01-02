#include "fpstune.h"
#include "fpstune_internal.h"

#include <stdio.h>

#include "shared.h"
#include "lagometer.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_math.h"
#include "../shared/cod2_entity.h"
#include "../shared/cod2_server.h"

// The game around the measuring of fpstune: the own server with the map, the scene in it and the cvars of the player that
// are changed meanwhile.

#define FPSTUNE_GAME_TYPE           "strat"     // zPAM: cheats are on, bots by scr_bots_add
#define FPSTUNE_GAME_TEAM_MENU      "team_britishgerman"    // team menu of the map
#define FPSTUNE_GAME_CLIENTS        12          // sv_maxclients needed
#define FPSTUNE_GAME_LIMIT_MIN      125         // FPS limits a zPAM server allows
#define FPSTUNE_GAME_LIMIT_MAX      250
// Times of the scene after the map is loaded, all in FPSTUNE_WARMUP_MS
#define FPSTUNE_GAME_VIEW_MS        500         // the view is set
#define FPSTUNE_GAME_SMOKE_MS       1000        // the smoke grenades are thrown
#define FPSTUNE_GAME_BOTS_MS        2500        // the bots are added (one every 0.25 s)
#define FPSTUNE_GAME_FREEZE_MS      9000        // the smoke is full and frozen

int fpstune_game_sceneStep;
static bool fpstune_game_saved;             // the cvars of the game are changed for the measuring
static int fpstune_game_maxFps;             // com_maxfps of the player
static int fpstune_game_playerMaxFps = -1;  // com_maxfps from before the map, when its zPAM server does not allow it, -1 = nothing to put back
static int fpstune_game_drawFps;            // cg_drawFPS of the player
static bool fpstune_game_barShown;          // the bar of the lagometer recording was started by the tuning
static char fpstune_game_type[32];          // g_gametype of the player
static int fpstune_game_clients;            // sv_maxclients of the player, 0 = not changed


// True when the own server has the map. The listen server may load a fixed version of it (mp_toujane_fix).
static bool fpstune_game_isServerOnMap()
{
    return sv_running->value.boolean && !strncasecmp(Dvar_GetString("mapname"), FPSTUNE_MAP, strlen(FPSTUNE_MAP));
}

/** True when the game runs its own server on the map and the player is in it. */
bool fpstune_game_isInMap()
{
    return clientState == CLIENT_STATE_ACTIVE && !demo_isPlaying && fpstune_game_isServerOnMap();
}

/**
 * True while the own server has the map and the player is in it or joins it, so also while the map loads again (the server
 * keeps running then). The address is needed too: "connect" to another server leaves the own server running.
 */
bool fpstune_game_isOnMapServer()
{
    return clientState >= CLIENT_STATE_CONNECTING && clc_serverAddress.type == NA_LOOPBACK && fpstune_game_isServerOnMap();
}

// Sets a cvar of the game of the type bool or int
static void fpstune_game_setDvar(const char* name, int value)
{
    dvar_t* dvar = Dvar_GetDvarByName(name);

    if (!dvar) {
        return;
    }
    if (dvar->type == DVAR_TYPE_BOOL) {
        Dvar_SetBool(dvar, value);
    } else {
        Dvar_SetInt(dvar, value);
    }
}

/** The FPS limit the player plays with, the one of a match when there is none. */
int fpstune_game_getPlayerLimit()
{
    int limit = Dvar_GetInt("com_maxfps");
    return limit < FPSTUNE_GAME_LIMIT_MIN || limit > FPSTUNE_GAME_LIMIT_MAX ? FPSTUNE_GAME_LIMIT_MAX : limit;
}

/**
 * Sets the FPS limit. Written directly: a zPAM server (also the own one in the strat mode) allows only 125 - 250 FPS
 * (g_competitive, competitive.cpp), the measuring runs without a limit on the own server only.
 */
void fpstune_game_setMaxFps(int value)
{
    dvar_t* dvar = Dvar_GetDvarByName("com_maxfps");

    if (dvar) {
        dvar->value.integer = value;
        dvar->latchedValue.integer = value;
    }
}

/**
 * The zPAM server of the tuning changed an FPS limit it does not allow (competitive_frame), also when the tuning was
 * stopped. It is put back when such a limit is allowed again: the player left the map.
 */
void fpstune_game_restorePlayerMaxFps()
{
    if (fpstune_game_playerMaxFps < 0 || clientState != CLIENT_STATE_DISCONNECTED || fpstune_isRunning()) {
        return;
    }
    dvar_t* dvar = Dvar_GetDvarByName("com_maxfps");
    if (fpstune_game_playerMaxFps < dvar->limits.integer.min || fpstune_game_playerMaxFps > dvar->limits.integer.max) {
        return;
    }
    // Another value was chosen by the player meanwhile
    if (dvar->value.integer == FPSTUNE_GAME_LIMIT_MAX) {
        Dvar_SetInt(dvar, fpstune_game_playerMaxFps);
    }
    fpstune_game_playerMaxFps = -1;
}

/** Starts the map, also when the player is in it: the same scene every time. */
void fpstune_game_startMap()
{
    int maxFps = Dvar_GetInt("com_maxfps");
    if (maxFps != fpstune_limit) {
        fpstune_game_playerMaxFps = maxFps;
    }
    fpstune_game_sceneStep = 0;

    // The game type and the number of players are put back at the end. Both are latched: after a tuning the value is still
    // the one of the tuning, the player's one waits for the next map.
    snprintf(fpstune_game_type, sizeof(fpstune_game_type), "%s", Dvar_GetDvarByName("g_gametype")->latchedValue.string);
    fpstune_game_clients = 0;
    int clients = Dvar_GetDvarByName("sv_maxclients")->latchedValue.integer;
    if (clients < FPSTUNE_GAME_CLIENTS) {
        fpstune_game_clients = clients;
        Cbuf_AddText(va("set sv_maxclients %i\n", FPSTUNE_GAME_CLIENTS));
    }
    Cbuf_AddText("set g_gametype " FPSTUNE_GAME_TYPE "\nmap " FPSTUNE_MAP "\n");
}

/** The game is prepared for the measuring: no FPS limit, the FPS counter is drawn, the bar of the lagometer recording is shown. */
void fpstune_game_prepare()
{
    if (!fpstune_game_saved) {
        fpstune_game_saved = true;
        fpstune_game_maxFps = Dvar_GetInt("com_maxfps");
        fpstune_game_drawFps = Dvar_GetInt("cg_drawFPS");
        fpstune_game_barShown = lagometer_record_startLight();
        // Nobody touches the computer for minutes: the display must not be turned off and the computer must not sleep
        SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    }
    if (!fpstune_game_drawFps) {
        fpstune_game_setDvar("cg_drawFPS", 1);      // "Simple"
    }
    fpstune_game_setMaxFps(0);
}

/** The cvars of the game are put back as the player had them. */
void fpstune_game_restore()
{
    if (fpstune_game_saved) {
        fpstune_game_saved = false;
        SetThreadExecutionState(ES_CONTINUOUS);
        fpstune_game_setMaxFps(fpstune_game_maxFps);
        fpstune_game_setDvar("cg_drawFPS", fpstune_game_drawFps);
        if (fpstune_game_barShown) {
            lagometer_record_stopLight();
        }
    }
    // Used by the next map the player starts
    if (fpstune_game_type[0]) {
        Cbuf_AddText(va("set g_gametype %s\n", fpstune_game_type));
        fpstune_game_type[0] = '\0';
    }
    if (fpstune_game_clients) {
        Cbuf_AddText(va("set sv_maxclients %i\n", fpstune_game_clients));
        fpstune_game_clients = 0;
    }
}

// Turns the view of the player to the world angles (see debug_input_setViewAngles)
static void fpstune_game_setViewAngles(float pitch, float yaw)
{
    playerState_t* ps = &cg.predictedPlayerState;

    cl_viewangles[PITCH] = AngleNormalize180(pitch - SHORT2ANGLE(ps->delta_angles[PITCH]));
    cl_viewangles[YAW] = AngleNormalize180(yaw - SHORT2ANGLE(ps->delta_angles[YAW]));
}

// Drops a smoke grenade to the place, it starts to smoke when it lies on the ground
static void fpstune_game_throwSmoke(float x, float y, float z)
{
    static const char* names[] = { "c_smoke_grenade_british_mp", "c_smoke_grenade_german_mp", "c_smoke_grenade_american_mp", "c_smoke_grenade_russian_mp",
        "smoke_grenade_british_mp", "smoke_grenade_german_mp", "smoke_grenade_american_mp", "smoke_grenade_russian_mp" };
    float start[3] = { x, y, z };
    float velocity[3] = { 0, 0, -100 };
    int clientNum = cg.predictedPlayerState.clientNum;

    if (clientNum < 0 || clientNum >= 64) {
        return;
    }
    for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++) {
        int weapon = G_GetWeaponIndexForName(names[i]);
        if (weapon) {
            fire_grenade(&g_entities[clientNum], start, velocity, weapon, 300);
            return;
        }
    }
}

/**
 * Builds the scene step by step in the time since the map is loaded. The view is held every frame, so the mouse does
 * not turn it.
 */
void fpstune_game_updateScene(int msec)
{
    // View from above a roof over a street of the map, the bots of one team are under it
    const float viewOrigin[3] = { -450, 850, 520 };
    const float viewPitch = 28, viewYaw = 33;

    if (strcasecmp(Dvar_GetString("g_gametype"), FPSTUNE_GAME_TYPE)) {
        return;     // no zPAM: the plain map is measured
    }
    if (fpstune_game_sceneStep < 1) {
        fpstune_game_sceneStep = 1;
        Cbuf_AddText("openscriptmenu " FPSTUNE_GAME_TEAM_MENU " spectator\n");
    }
    if (fpstune_game_sceneStep < 2 && msec >= FPSTUNE_GAME_VIEW_MS) {
        fpstune_game_sceneStep = 2;
        Cbuf_AddText(va("setviewpos %i %i %i %i\n", (int)viewOrigin[0], (int)viewOrigin[1], (int)viewOrigin[2], (int)viewYaw));
    }
    if (fpstune_game_sceneStep < 3 && msec >= FPSTUNE_GAME_SMOKE_MS) {
        fpstune_game_sceneStep = 3;
        fpstune_game_throwSmoke(140, 1230, 250);
        fpstune_game_throwSmoke(370, 1400, 250);
    }
    // zPAM adds no bots (or only some) in the first moments of a map
    if (fpstune_game_sceneStep < 4 && msec >= FPSTUNE_GAME_BOTS_MS) {
        fpstune_game_sceneStep = 4;
        Cbuf_AddText(va("set scr_bots_add %i\n", FPSTUNE_BOTS));
    }
    if (fpstune_game_sceneStep < 5 && msec >= FPSTUNE_GAME_FREEZE_MS) {
        fpstune_game_sceneStep = 5;
        fpstune_game_setDvar("fx_freeze", 1);
    }
    if (fpstune_game_sceneStep >= 2) {
        fpstune_game_setViewAngles(viewPitch, viewYaw);
    }
}

/** Lets the smoke go and removes the bots (not needed when the player leaves the map: the server ends). */
void fpstune_game_removeScene(bool leaving)
{
    if (!fpstune_game_sceneStep) {
        return;
    }
    fpstune_game_sceneStep = 0;
    fpstune_game_setDvar("fx_freeze", 0);
    if (!leaving) {
        Cbuf_AddText("set scr_bots_removeAll 1\n");
    }
}

/** The tuning is closed: the scene is removed, or the map is left. */
void fpstune_game_end(bool leaveMap)
{
    fpstune_game_removeScene(leaveMap);
    if (leaveMap) {
        Cbuf_AddText("disconnect\n");
    }
}
