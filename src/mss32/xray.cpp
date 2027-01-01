/*
 * X-ray of players for spectators and dead players (outline, glow, chams, health fill) and the head info depth test.
 * See xray_internal.h for the parts of the module.
 */

#include "xray.h"

#include <windows.h>
#include <d3d9.h>

#include "shared.h"
#include "cgame.h"
#include "hook.h"
#include "drawing.h"
#include "renderer.h"
#include "teamcolor.h"
#include "xray_internal.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/game.h"

// Protocol of the server that introduced x-ray and head info (1.4.7.x)
#define XRAY_PROTOCOL 7

// Debug build: everything is allowed. Release: the cvars that show enemies to a playing player are cheat protected.
#if DEBUG
#define XRAY_ALWAYS_ALLOWED true
#define XRAY_CHEAT_FLAG         0
#else
#define XRAY_ALWAYS_ALLOWED false
#define XRAY_CHEAT_FLAG         DVAR_CHEAT
#endif

// Styles of cg_xray: 0 = off, 1 = players drawn through walls, 2 = chams, 3 = outline, 4 = glow
// Styles of the states (cg_xraySpectator / Dead): 0 = none, 1 = outline, 2 = glow. Playing players never have x-ray (like CS:GO), only cg_xray.
dvar_t* cg_xray;                    // global override, all players in every state (sv_cheats, demo playback, debug build), 0 = the style of the state
dvar_t* cg_xraySpectator;           // real spectators, all players (like spec_show_xray in CS:GO, the server can control it)
dvar_t* cg_xrayDemo;                // demo playback, all players of the demo
dvar_t* cg_xrayVisibleDemo;         // the same as cg_xrayVisibleSpectator in demo playback
dvar_t* cg_xrayDead;                // dead players in the spectator session, only teammates
dvar_t* cg_xrayDeadMatch;           // the same while a match runs on the server (cgame_matchActive)
dvar_t* cg_xrayVisibleSpectator;    // cg_xrayVisibleSpectator / Dead - outline / glow also around the visible parts of players (also players
dvar_t* cg_xrayVisibleDead;         // in sight), 0 = only around the hidden parts
dvar_t* cg_xrayVisibleDeadMatch;    // the same as cg_xrayVisibleDead while a match runs
dvar_t* cg_xrayCenterFadeRadius;    // x-ray and head info of hidden players fade near the screen center (where we aim), so they do not cover an enemy there.
dvar_t* cg_xrayCenterFadeAlpha;     // Radius in the 640x480 virtual space (0 = off) and the alpha at the center.
dvar_t* cg_xrayOutlineWidth;        // outline: width of one ring in pixels (2 rings)
dvar_t* cg_xrayGlowIntensity;       // glow: strength of the big glow
dvar_t* cg_xrayGlowCoreIntensity;   // glow: strength of the lighter glow on top
dvar_t* cg_xrayHiddenThreshold;     // a part of a player is hidden only when it's this many units behind the world (feet in the ground are not hidden)
dvar_t* cg_xrayColorAllies;         // color of allies ("r g b" 0..1), empty = cg_teamColorAllies, then g_TeamColor_Allies
dvar_t* cg_xrayColorAxis;           // color of axis and free-for-all players, empty = cg_teamColorAxis, then g_TeamColor_Axis
dvar_t* cg_xrayHealth;              // health fill: the inside of a hurt player is filled from the bottom up to its health (100 = top), CoD2x servers only
dvar_t* cg_xrayHealthColor;         // color of the health fill ("r g b" 0..1), empty = red
dvar_t* cg_xrayHealthAlpha;         // opacity of the health fill
static dvar_t* ui_xrayUsed;         // for the menu (Options - Interface - X-ray): the page whose settings are used now, see xray_updateMenu

// Main thread (frontend): who is watching and what is shown, set by xray_frame
xrayViewer_e xray_viewer = XRAY_VIEWER_NONE;
static bool xray_showTeam[4];       // team_t of players that are shown
static vec4_t xray_teamColorVec[4]; // color of team_t
static bool xray_healthFill = false;    // health fill is on in this frame: cg_xrayHealth, chams / outline / glow and the server sends the player info
static bool xray_playerInfoSeen = false;    // a player with player info was in a snapshot since the client became active (see xray_playerInfoAvailable)
static int xray_mode = 0;                   // XRAY_* flags, 0 = off
static int xray_settingsCmdType = -1;       // our render command with xray_settings_t (renderer_registerCmd)



/** True if things drawn for hidden players fade near the screen center (cg_xrayCenterFadeRadius). Main thread. */
bool xray_centerFadeEnabled() {
    return cg_xrayCenterFadeRadius->value.decimal > 0;
}

/**
 * Alpha of the center fade of a thing drawn for a hidden player, by the closest point of its box to the screen center.
 * The box is relative to the screen center in the 640x480 virtual space. 1 if the fade is off.
 */
float xray_centerFadeAlpha(float x0, float y0, float x1, float y1) {
    float radius = cg_xrayCenterFadeRadius->value.decimal;
    if (radius <= 0)
        return 1.0f;
    float x = x0 > 0 ? x0 : x1 < 0 ? x1 : 0;
    float y = y0 > 0 ? y0 : y1 < 0 ? y1 : 0;
    return xray_centerFade(sqrtf(x * x + y * y) / radius, cg_xrayCenterFadeAlpha->value.decimal);
}



/**
 * Health level of the player for the health fill (RF_XRAY_HEALTH_SHIFT): its health part of the player height in XRAY_HEALTH_UNIT units over the origin,
 * 0 if it has full health or the server does not send the health (xray_healthFill is off then, see xray_playerInfoAvailable). The height is the top of the head (the head bone follows
 * the stance, lean and animations), or by the stance if the model has no head.
 */
static int xray_healthLevel(void* obj, centity_t* cent) {
    int clientNum = cent->nextState.clientNum;
    int health;
    playerInfo_t info;
    if (cg.snap && clientNum == cg.snap->ps.clientNum)
        health = cg.snap->ps.stats[0];     // the followed player is rebuilt from the playerState (stats[0] = health), it has no player info.
                                            // Only with a server that sends the player info of the others, so all players are filled the same way.
    else if (xray_getPlayerInfo(clientNum, &info))
        health = info.health;
    else
        return 0;
    if (health <= 0 || health >= PLAYERINFO_MAX_HEALTH)
        return 0;

    float height;
    vec3_t head;
    if (obj && CG_DObjGetWorldTagPos(scr_const_j_head, obj, cent, head))
        height = head[2] + 7.0f - cent->lerpOrigin[2];
    else if (cent->nextState.eFlags & EF_PRONE)
        height = 20.0f;
    else if (cent->nextState.eFlags & EF_CROUCHING)
        height = 50.0f;
    else
        height = 70.0f;
    if (height < 10.0f)
        height = 10.0f;

    int level = (int)(height * health / PLAYERINFO_MAX_HEALTH / XRAY_HEALTH_UNIT + 0.5f);
    return level < 1 ? 1 : level > RF_XRAY_HEALTH_MASK ? RF_XRAY_HEALTH_MASK : level;
}

// 004ce000    void* CG_AddCEntityToScene(struct GfxEntity* ent @ ecx, struct DObj* obj @ eax, struct centity_t* cent @ esi)
static void* CG_AddCEntityToScene(GfxEntity* ent, void* obj, centity_t* cent)
{
    // CoD2x: Tag the player for the renderer with his team
    int team = clientInfo[cent->nextState.clientNum].team & 3;
    if (xray_mode && xray_showTeam[team]) {
        ent->renderfx |= RF_XRAY | (team << RF_XRAY_TEAM_SHIFT);

        // Players are drawn with depth range 0..0.5, so their depth is lower than the depth of the world in front of them
        if (xray_mode & XRAY_THROUGH_WALLS)
            ent->renderfx |= RF_DEPTHHACK_HALF;

        // Health fill of a hurt player (needs the stencil marks of chams / outline / glow)
        if (xray_healthFill)
            ent->renderfx = (int32_t)((uint32_t)ent->renderfx | ((uint32_t)xray_healthLevel(obj, cent) << RF_XRAY_HEALTH_SHIFT));
    }
    // CoD2x: End

    // Call the original function
    void* ret;
    ASM_CALL(RETURN(ret), 0x004ce000, 0, ECX(ent), EAX(obj), ESI(cent));
    return ret;
}

static void* CG_AddCEntityToScene_Win32() {
    GfxEntity* ent;
    void* obj;
    centity_t* cent;
    ASM( movr, ent, "ecx" );
    ASM( movr, obj, "eax" );
    ASM( movr, cent, "esi" );

    return CG_AddCEntityToScene(ent, obj, cent);
}



/** Color of the cvar ("r g b"), the team color dvar of the game if the cvar is empty. */
static void xray_readColor(dvar_t* dvar, dvar_t* gameDvar, float r, float g, float b, vec4_t color) {
    color[0] = r; color[1] = g; color[2] = b;
    if (dvar->value.string[0])
        Dvar_StringToColor(dvar, (float (*)[4])color);
    else if (gameDvar)
        Dvar_StringToColor(gameDvar, (float (*)[4])color);
    color[3] = 1.0f;
}

/** Color of the players of the team (team_t), free-for-all players have the axis color. */
void xray_getTeamColor(int team, vec4_t color) {
    memcpy(color, xray_teamColorVec[team & 3], sizeof(vec4_t));
}

/**
 * The color the x-ray uses for its color cvar (cg_xrayColorAllies / cg_xrayColorAxis), also while the cvar is empty: the color of
 * the team then. False for another cvar.
 */
bool xray_getCvarColor(const char* name, vec4_t color) {
    if (!strcmp(name, cg_xrayColorAllies->name))
        xray_getTeamColor(TEAM_ALLIES, color);
    else if (!strcmp(name, cg_xrayColorAxis->name))
        xray_getTeamColor(TEAM_AXIS, color);
    else
        return false;
    return true;
}

/**
 * Health, weapons and grenades of the player from its entity state in the current snapshot (sent by CoD2x servers, also in demos recorded on them,
 * see playerinfo.h). False if the player is not in the snapshot or the server does not send it.
 * Our own player (or the followed one) is rebuilt from the playerState by the client, use cg.snap->ps for it.
 * Sent since protocol 7; not gated by g_cod2x, the 0xC1 signature tells the data apart.
 */
bool xray_getPlayerInfo(int clientNum, playerInfo_t* info) {
    if (clientNum < 0 || clientNum >= 64)
        return false;
    centity_t* cent = &cg_entities[clientNum];
    if (!(cent->currentValid & 1) || cent->currentState.eType != ET_PLAYER)
        return false;
    return playerinfo_unpack(&cent->currentState, info);
}

/**
 * True if the server sends the player info (CoD2x protocol 7+), so the health fill is used. Older CoD2x servers and stock servers do not send it - then
 * no player is filled, not even the followed one (its health is in the playerState), so x-ray looks the same for all players and as before the fill.
 * It's known by the protocol of the server (g_cod2x), in a demo without it in the recorded system info by a player with player info in a snapshot since
 * the client became active (connect, map change and demo start go through the loading states).
 */
static bool xray_playerInfoAvailable() {
    if (clientState != CLIENT_STATE_ACTIVE) {
        xray_playerInfoSeen = false;
        return false;
    }
    if (g_cod2x && g_cod2x->value.integer >= PLAYERINFO_PROTOCOL)
        return true;
    if (!xray_playerInfoSeen) {
        playerInfo_t info;
        for (int i = 0; i < 64 && !xray_playerInfoSeen; i++)
            xray_playerInfoSeen = xray_getPlayerInfo(i, &info);
    }
    return xray_playerInfoSeen;
}

/** Tells the menu which page of the X-ray options has the settings used now, "none" when none is used (not in game, an older server). */
static void xray_updateMenu() {
    const char* used = "none";
    if (xray_viewer == XRAY_VIEWER_DEMO)
        used = "demo";
    else if (xray_viewer == XRAY_VIEWER_SPECTATOR)
        used = "spectator";
    else if (xray_viewer == XRAY_VIEWER_DEAD || xray_viewer == XRAY_VIEWER_PLAYER)
        used = cgame_matchActive ? "match" : "public";
    if (strcmp(ui_xrayUsed->value.string, used) != 0)
        Dvar_SetString(ui_xrayUsed, used);
}

/** Called every frame on frame start. */
void xray_frame() {
    // cg_xray: 1 = players through walls, 2 = chams, 3 = outline, 4 = glow
    static const int modes[] = { 0, XRAY_THROUGH_WALLS, XRAY_CHAMS, XRAY_OUTLINE, XRAY_GLOW };
    // States: 1 = outline, 2 = glow
    static const int stateModes[] = { 0, XRAY_OUTLINE, XRAY_GLOW };

    // Who is watching: a real spectator, a demo (watched like a spectator, with its own settings), a dead player in the spectator session (following teammates)
    // or a playing player
    xray_viewer = XRAY_VIEWER_NONE;
    xray_mode = 0;
    bool visibleParts = false;

    // X-ray and head info are used only on servers since XRAY_PROTOCOL (1.4.7.x), on older servers spectators and dead
    // players see the game like vanilla. Always with sv_cheats, in demo playback and in debug build.
    bool allowed = XRAY_ALWAYS_ALLOWED || demo_isPlaying || sv_cheats->value.boolean || g_cod2x->value.integer >= XRAY_PROTOCOL;

    if (allowed && clientState == CLIENT_STATE_ACTIVE && cg.snap) {
        int team = clientInfo[cg.clientNum].team;
        // Spectating = following somebody else or flying free; a playing player is never a spectator, even if his client info still says so
        bool spectating = cg.snap->ps.clientNum != cg.clientNum || (cg.snap->ps.pm_flags & PMF_SPECTATING);
        if (demo_isPlaying)
            xray_viewer = XRAY_VIEWER_DEMO;
        else if (team == TEAM_SPECTATOR && spectating)
            xray_viewer = XRAY_VIEWER_SPECTATOR;
        else if (spectating)
            xray_viewer = XRAY_VIEWER_DEAD;
        else
            xray_viewer = XRAY_VIEWER_PLAYER;

        // Spectators see everybody, dead players only their teammates, so it tells nothing about the enemies. Playing players have no x-ray (like CS:GO).
        // The global override shows everybody in every state, only with sv_cheats, in demo playback or in debug build.
        bool cheats = XRAY_ALWAYS_ALLOWED || demo_isPlaying || sv_cheats->value.boolean;
        bool all = true;
        dvar_t* style = NULL;
        dvar_t* visible = NULL;
        if (xray_viewer == XRAY_VIEWER_SPECTATOR) {
            style = cg_xraySpectator;
            visible = cg_xrayVisibleSpectator;
        } else if (xray_viewer == XRAY_VIEWER_DEMO) {
            style = cg_xrayDemo;
            visible = cg_xrayVisibleDemo;
        } else if (xray_viewer == XRAY_VIEWER_DEAD) {
            style = cgame_matchActive ? cg_xrayDeadMatch : cg_xrayDead;
            visible = cgame_matchActive ? cg_xrayVisibleDeadMatch : cg_xrayVisibleDead;
            all = false;
        } else {
            all = false;
        }
        if (cheats && cg_xray->value.integer) {
            xray_mode = modes[cg_xray->value.integer];
            all = true;
        } else if (style)
            xray_mode = stateModes[style->value.integer];
        visibleParts = visible && visible->value.boolean;

        xray_showTeam[TEAM_NONE] = all;                         // free-for-all players have no teammates
        xray_showTeam[TEAM_AXIS] = all || team == TEAM_AXIS;
        xray_showTeam[TEAM_ALLIES] = all || team == TEAM_ALLIES;
        xray_showTeam[TEAM_SPECTATOR] = false;
    }
    xray_updateMenu();

    // Team colors
    // The team colors of the player (cg_teamColorAllies / cg_teamColorAxis) come before the ones of the game
    xray_readColor(cg_xrayColorAllies, teamcolor_getDvar(TEAM_ALLIES), 0.2f, 0.4f, 1.0f, xray_teamColorVec[TEAM_ALLIES]);
    xray_readColor(cg_xrayColorAxis, teamcolor_getDvar(TEAM_AXIS), 1.0f, 0.2f, 0.2f, xray_teamColorVec[TEAM_AXIS]);
    memcpy(xray_teamColorVec[TEAM_NONE], xray_teamColorVec[TEAM_AXIS], sizeof(vec4_t));
    memcpy(xray_teamColorVec[TEAM_SPECTATOR], xray_teamColorVec[TEAM_ALLIES], sizeof(vec4_t));

    // Health fill: only with chams / outline / glow (it uses their stencil marks) and with a server that sends the health
    bool playerInfo = xray_playerInfoAvailable();   // every frame, it resets when the client is not active
    xray_healthFill = playerInfo && cg_xrayHealth->value.boolean && (xray_mode & (XRAY_CHAMS | XRAY_MASK));

    // Settings of this frame for the backend, the command is before all scenes of the frame
    xray_settings_t* settings = (xray_settings_t*)renderer_addCmd(xray_settingsCmdType, sizeof(xray_settings_t));
    if (!settings)
        return;
    settings->mode = xray_mode;
    settings->visibleParts = visibleParts;
    settings->healthFill = xray_healthFill;

    // Near plane for the hidden threshold
    static dvar_t* r_znear = NULL;
    if (!r_znear)
        r_znear = Dvar_GetDvarByName("r_znear");
    settings->zNear = (r_znear && r_znear->type == DVAR_TYPE_FLOAT) ? r_znear->value.decimal : 4.0f;

    settings->hiddenThreshold = cg_xrayHiddenThreshold->value.decimal;
    settings->centerFadeRadius = cg_xrayCenterFadeRadius->value.decimal;
    settings->centerFadeAlpha = cg_xrayCenterFadeAlpha->value.decimal;
    settings->outlineWidth = cg_xrayOutlineWidth->value.decimal;
    settings->glowIntensity = cg_xrayGlowIntensity->value.decimal;
    settings->glowCoreIntensity = cg_xrayGlowCoreIntensity->value.decimal;
    for (int i = 0; i < 4; i++)
        settings->teamColor[i] = D3DCOLOR_COLORVALUE(xray_teamColorVec[i][0], xray_teamColorVec[i][1], xray_teamColorVec[i][2], 1.0f);

    // Health fill color, premultiplied by its alpha
    vec4_t health;
    xray_readColor(cg_xrayHealthColor, NULL, 1.0f, 0.0f, 0.0f, health);
    float alpha = cg_xrayHealthAlpha->value.decimal;
    settings->healthColor = D3DCOLOR_COLORVALUE(health[0] * alpha, health[1] * alpha, health[2] * alpha, alpha);
}

/** Backend: the settings of the frame from xray_frame, before all scenes of the frame. */
static void xray_settingsCmd(const void* data) {
    memcpy(&xray_rb, data, sizeof(xray_rb));
}

// Calls in the renderer DLL replaced by x-ray (offsets from the DLL base), the hooks are in xray_render.cpp
static const struct { unsigned int offset; void* hook; } xray_gfxCalls[] = {
    { 0x0000885a, (void*)R_FilterEntityIntoCells_r },       // 1000885a  e8a1fdffff  call R_FilterEntityIntoCells_r   (DPVS add of a model entity: draw now on -1, otherwise only when its cell is visible)
    { 0x0002fd89, (void*)RB_RenderDrawSurfList_Win32 },     // 1002fd89  e8c2faffff  call RB_RenderDrawSurfList   (in RB_DrawSurfsCmd)
    { 0x0003a554, (void*)R_DrawIndexedPrimitive_Win32 },    // 1003a554  e817e5ffff  call R_DrawIndexedPrimitive   (in RB_DrawTechnique)
    { 0x0003a56c, (void*)R_DrawIndexedPrimitive_Win32 },    // 1003a56c  e8ffe4ffff  call R_DrawIndexedPrimitive   (in RB_DrawTechnique)
};
#define XRAY_GFX_CALLS  (int)(sizeof(xray_gfxCalls) / sizeof(xray_gfxCalls[0]))
static void* xray_gfxOriginal[XRAY_GFX_CALLS];      // original targets of the calls, put back on unload
static void* xray_gfxOriginalStretchPicCmd = NULL;  // original rb_renderCommandTable[RC_STRETCH_PIC]
static unsigned int xray_gfxPatched = 0;            // base of the renderer DLL the patches are in, 0 = none

/** Called when the game loaded the renderer DLL (game start, vid_restart). */
void xray_rendered() {
    for (int i = 0; i < XRAY_GFX_CALLS; i++)
        xray_gfxOriginal[i] = patch_call(gfx_module_addr + xray_gfxCalls[i].offset, (unsigned int)xray_gfxCalls[i].hook);

    // 10190554  rb_renderCommandTable[0x0f] = RB_StretchPicCmd   (the only call: RB_ExecuteRenderCommands, call [id * 4 + rb_renderCommandTable])
    xray_gfxOriginalStretchPicCmd = rb_renderCommandTable[RC_STRETCH_PIC];
    patch_int32((unsigned int)&rb_renderCommandTable[RC_STRETCH_PIC], (int32_t)RB_StretchPicCmd);
    xray_gfxPatched = gfx_module_addr;

    xray_headDepthSetInstalled(true);
}

/** Called before the DLL is unloaded (hot reload), after renderer_unload (it released the D3D objects). Puts back the renderer patches. */
void xray_unload() {
    if (xray_gfxPatched && xray_gfxPatched == gfx_module_addr) {
        for (int i = 0; i < XRAY_GFX_CALLS; i++)
            patch_call(gfx_module_addr + xray_gfxCalls[i].offset, (unsigned int)xray_gfxOriginal[i]);
        patch_int32((unsigned int)&rb_renderCommandTable[RC_STRETCH_PIC], (int32_t)xray_gfxOriginalStretchPicCmd);
    }
    xray_gfxPatched = 0;
    xray_headDepthSetInstalled(false);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void xray_init() {
    enum dvarFlags_e flags = (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET);  // not saved to the config
    // The x-ray of a dead player, of a spectator and of a demo are settings of the Options (Interface - X-ray), saved to the config
    enum dvarFlags_e savedFlags = (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET);

    // Styles of cg_xray: 0 = off, 1 = players drawn through walls, 2 = chams, 3 = outline, 4 = glow
    cg_xray =                   Dvar_RegisterInt("cg_xray", 0, 0, 4, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET | XRAY_CHEAT_FLAG));
    // Styles of the states: 0 = none, 1 = outline, 2 = glow (playing players have no x-ray)
    cg_xraySpectator =          Dvar_RegisterInt("cg_xraySpectator", 2, 0, 2, savedFlags);
    cg_xrayDemo =               Dvar_RegisterInt("cg_xrayDemo", 2, 0, 2, savedFlags);
    cg_xrayDead =               Dvar_RegisterInt("cg_xrayDead", 0, 0, 2, savedFlags);    // off: a public server has many players
    cg_xrayDeadMatch =          Dvar_RegisterInt("cg_xrayDeadMatch", 2, 0, 2, savedFlags);
    // Outline / glow also around the visible parts of players (players in sight too), 0 = only around the hidden parts
    cg_xrayVisibleSpectator =   Dvar_RegisterBool("cg_xrayVisibleSpectator", false, savedFlags);
    cg_xrayVisibleDemo =        Dvar_RegisterBool("cg_xrayVisibleDemo", false, savedFlags);
    cg_xrayVisibleDead =        Dvar_RegisterBool("cg_xrayVisibleDead", false, savedFlags);
    cg_xrayVisibleDeadMatch =   Dvar_RegisterBool("cg_xrayVisibleDeadMatch", false, savedFlags);
    // X-ray and head info of hidden players fade near the screen center: radius in the 640x480 virtual space (0 = off), alpha at the center
    cg_xrayCenterFadeRadius =   Dvar_RegisterFloat("cg_xrayCenterFadeRadius", 80.0f, 0.0f, 320.0f, flags);
    cg_xrayCenterFadeAlpha =    Dvar_RegisterFloat("cg_xrayCenterFadeAlpha", 0.15f, 0.0f, 1.0f, flags);

    cg_xrayHiddenThreshold =    Dvar_RegisterFloat("cg_xrayHiddenThreshold", 24.0f, 0.0f, 256.0f, flags);
    cg_xrayOutlineWidth =       Dvar_RegisterFloat("cg_xrayOutlineWidth", 1.5f, 0.5f, 4.0f, flags);
    cg_xrayGlowIntensity =      Dvar_RegisterFloat("cg_xrayGlowIntensity", 1.0f, 0.0f, 4.0f, flags);
    cg_xrayGlowCoreIntensity =  Dvar_RegisterFloat("cg_xrayGlowCoreIntensity", 0.5f, 0.0f, 2.0f, flags);
    // The colors are a setting of the Options too (Interface - X-ray), saved
    cg_xrayColorAllies =        Dvar_RegisterString("cg_xrayColorAllies", "", savedFlags);
    cg_xrayColorAxis =          Dvar_RegisterString("cg_xrayColorAxis", "", savedFlags);
    // Health fill: the inside of a hurt player is filled from the bottom up to its health (CoD2x servers send the health of all players)
    cg_xrayHealth =             Dvar_RegisterBool("cg_xrayHealth", true, flags);
    cg_xrayHealthColor =        Dvar_RegisterString("cg_xrayHealthColor", "", flags);
    cg_xrayHealthAlpha =        Dvar_RegisterFloat("cg_xrayHealthAlpha", 0.8f, 0.0f, 1.0f, flags);

    ui_xrayUsed =               Dvar_RegisterString("ui_xrayUsed", "none", (enum dvarFlags_e)0);

    // The device can not be reset or destroyed while we hold its objects
    renderer_addReleaseCallback(xray_releaseResources);
    xray_settingsCmdType = renderer_registerCmd(xray_settingsCmd);
}

/** Called before the entry point is called. Used to patch the memory. */
void xray_patch() {
    // 004dc816  e8e517ffff  call CG_AddCEntityToScene   (in CG_Player)
    patch_call(0x004dc816, (unsigned int)CG_AddCEntityToScene_Win32);
}
