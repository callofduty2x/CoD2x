/*
 * Head info - nation icon, name and weapon over the players for spectators (and dead players over their teammates), like in CS:GO,
 * and the size of the game icons over the head.
 * The preview in the options menu (ownerdraw_teammates_preview.cpp) draws it with the same rules.
 */

#include "head.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#include "shared.h"
#include "cgame.h"
#include "drawing.h"
#include "teamcolor.h"
#include "text.h"
#include "xray.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_entity.h"
#include "../shared/cod2_math.h"
#include "../shared/cod2_player.h"
#include "../shared/cod2_server.h"
#include "../shared/cod2_weapon.h"

#define cg_drawCrosshairNames   (*((dvar_t**)0x0166bad8))   // bool, name of the teammate under the crosshair (CG_DrawCrosshairNames)

#define centity_voiceIconTime(cent) (*(int*)((char*)(cent) + 0x218))  // the talking icon (material at + 0x214) is shown until this time (CG_PlayerSprites)

#define HEAD_OFFHAND_TIME   5000    // the pulled grenade is forgotten after this time (ms), if the throw event is lost

// Elements of the head info, from the bottom up, and the states of the viewer. Value of the element cvars:
// 0 = off, 1 = only when visible (hidden behind the world per pixel, like the 3D nation icon of the game), 2 = also through walls.
// Spectators (and demo playback) see everybody, dead and playing players only their teammates, so it tells nothing about the enemies.
enum { HEAD_NATION_ICON, HEAD_NAME, HEAD_WEAPON_ICON, HEAD_WEAPON_NAME, HEAD_ELEMENTS };
// Dead and playing players have two sets of settings: the normal one, and the one used while a match runs on the server (sv_matchActive) - a
// public server has many players, their names and icons would cover the screen.
enum { HEAD_SPECTATOR, HEAD_DEAD, HEAD_ALIVE, HEAD_DEAD_MATCH, HEAD_ALIVE_MATCH, HEAD_DEMO, HEAD_STATES };

// The cvars of the states: <name>Spectator / Dead / Alive / DeadMatch / AliveMatch / Demo
static dvar_t* cg_headNationIcon[HEAD_STATES];     // the nation icon of the game (GSC self.headicon)
static dvar_t* cg_headName[HEAD_STATES];           // player name
static dvar_t* cg_headWeaponIcon[HEAD_STATES];     // icon of the weapon in the hands
static dvar_t* cg_headWeaponName[HEAD_STATES];     // name of the weapon in the hands
static dvar_t* cg_headNameScale;                   // size of the player name (and the weapon name)
static dvar_t* cg_headWeaponIconScale;             // size of the weapon icon
static dvar_t* cg_headIconScale;                   // size of all the game icons over the head (nation / script icon, killcam, lag, voice / chat), on top of their own size cvars, 0 = hidden
static dvar_t* cg_headOffset;                      // extra height over the head of the game icons and the head info (world units)
static dvar_t* cg_headMaxDistance;                 // not drawn for players further away (world units), 0 = always

// What is drawn over one player
struct headInfo_t {
    bool element[HEAD_ELEMENTS];    // drawn by the head info - it always has its place, so the elements above it never move
    bool depthTest[HEAD_ELEMENTS];  // only when visible: hidden behind the world per pixel, like the 3D nation icon of the game (not faded)
    bool gameNationIcon;            // the nation icon is drawn by the game (only when visible, nothing else is drawn), not by the head info
    bool needVisibility;            // the head visibility is needed for the center fade or the fallback of depthTest (see head_draw)
    bool hidden;                    // the head is not visible: the elements drawn through walls fade near the screen center (cg_xrayCenterFadeRadius)
};

// Icon sizes of the game, for the place of the head info above them (see CG_PlayerSprites). Registered by the cgame (CG_Init_Cgame_Cvars) after our
// init and registered again on every map load. Before the registration they can exist as string dvars (from the config).
static dvar_t* cg_scriptIconSize;
static dvar_t* cg_connectionIconSize;
static dvar_t* cg_voiceIconSize;
static dvar_t* cg_headIconMinScreenRadius;
static dvar_t* cg_constantSizeHeadIcons;

// Grenade (offhand weapon) pulled by the player
static struct { int weapon; int time; } head_offhand[MAX_CLIENTS];



/** State of the viewer for the element cvars (HEAD_SPECTATOR ...), -1 if the head info is not drawn. */
static int head_viewerState() {
    if (xray_viewer == XRAY_VIEWER_SPECTATOR)   return HEAD_SPECTATOR;
    if (xray_viewer == XRAY_VIEWER_DEMO)        return HEAD_DEMO;
    if (xray_viewer == XRAY_VIEWER_DEAD)        return cgame_matchActive ? HEAD_DEAD_MATCH : HEAD_DEAD;
    if (xray_viewer == XRAY_VIEWER_PLAYER)      return cgame_matchActive ? HEAD_ALIVE_MATCH : HEAD_ALIVE;
    return -1;
}

/** Position of the world point on the screen, relative to the screen center in the 640x480 virtual space. False if behind the view. */
static bool head_worldToScreen(const vec3_t point, float* x, float* y) {
    refdef_t* rd = &cg.refdef;
    vec3_t delta;

    VectorSubtract(point, rd->vieworg, delta);
    float forward = DotProduct(delta, rd->viewaxis[0]);
    if (forward < 1.0f)
        return false;

    // viewaxis[1] points left, viewaxis[2] up
    float px = DotProduct(delta, rd->viewaxis[1]) / forward / tanf(rd->fov_x * (float)M_PI / 360.0f);
    float py = DotProduct(delta, rd->viewaxis[2]) / forward / tanf(rd->fov_y * (float)M_PI / 360.0f);

    // The virtual space is 480 units high, the width depends on the aspect ratio
    *x = -px * (rd->width / 2.0f) * 480.0f / rd->height;
    *y = -py * 240.0f;
    return true;
}

/** Weapon definition of the weapon index, NULL if invalid. */
static weaponDef_t* head_weaponDef(int weapon) {
    if (weapon <= 0 || weapon > bg_numWeapons)
        return NULL;
    return bg_weaponDefs[weapon];
}

/** Weapon the player has in the hands: the pulled grenade, nothing on a mounted MG, on a ladder or while mantling, otherwise the weapon. */
static int head_heldWeapon(centity_t* cent, clientInfo_t* ci) {
    int clientNum = cent->currentState.clientNum;
    if (head_offhand[clientNum].weapon && cg.time >= head_offhand[clientNum].time && cg.time - head_offhand[clientNum].time < HEAD_OFFHAND_TIME)
        return head_offhand[clientNum].weapon;

    if (cent->currentState.eFlags & (EF_TURRET_ACTIVE | EF_MANTLE))
        return 0;
    if (BG_GetConditionValue(ci, ANIM_COND_MOVETYPE, 0) & (1 << ANIM_MT_CLIMBUP | 1 << ANIM_MT_CLIMBDOWN))
        return 0;
    return cent->currentState.weapon;
}

/** Position of the head of the player (the head bone, follows the stance, lean and animations), or 61 units over the origin. */
static void head_getHeadPos(centity_t* cent, vec3_t pos) {
    void* dobj = Com_GetClientDObj(cent->nextState.number, centity_dobj(cent));
    if (!dobj || !CG_DObjGetWorldTagPos(scr_const_j_head, dobj, cent, pos)) {
        VectorCopy(cent->lerpOrigin, pos);
        pos[2] += 61;
    }
}

/** True if the head of the player is visible (nothing solid between the camera and the head). */
static bool head_isVisible(centity_t* cent) {
    vec3_t head;
    vec3_t zero = { 0, 0, 0 };
    trace_t trace;
    head_getHeadPos(cent, head);
    head[2] += 4;
    CG_TraceCapsule(&trace, cg.refdef.vieworg, zero, zero, head, cg.snap->ps.clientNum, 0x811);
    return trace.fraction >= 0.99f;
}

/**
 * What is drawn over the player for the current viewer. Returns false if the head info does not care about the player (not a shown player,
 * like enemies of a dead or playing player), then the game draws its icons as usual.
 */
static bool head_getInfo(centity_t* cent, headInfo_t* info) {
    memset(info, 0, sizeof(*info));

    int state = head_viewerState();
    if (state < 0)
        return false;

    clientInfo_t* ci = &clientInfo[cent->currentState.clientNum];
    if (cent->currentState.eType != ET_PLAYER || !(cent->currentValid & 1) || (cent->currentState.eFlags & EF_DEAD))
        return false;
    if (ci->infoValid != qtrue || ci->team == TEAM_SPECTATOR)
        return false;
    // Not the player we are (or we follow)
    if (cent->currentState.clientNum == cg.snap->ps.clientNum || cent->currentState.clientNum == cg.clientNum)
        return false;
    // Dead and playing players: only teammates (free-for-all players have none)
    int localTeam = clientInfo[cg.clientNum].team;
    if (state != HEAD_SPECTATOR && state != HEAD_DEMO && (localTeam == TEAM_NONE || ci->team != localTeam))
        return false;

    dvar_t** cvars[HEAD_ELEMENTS] = { cg_headNationIcon, cg_headName, cg_headWeaponIcon, cg_headWeaponName };
    int value[HEAD_ELEMENTS];
    bool anyVisibleOnly = false;
    bool anyThroughWalls = false;
    for (int e = 0; e < HEAD_ELEMENTS; e++) {
        value[e] = cvars[e][state]->value.integer;
        anyVisibleOnly |= value[e] == 1;
        anyThroughWalls |= value[e] == 2;
        // Every element that is on has its place, visible or not, so the stack does not change its height
        info->element[e] = value[e] != 0;
        // Only when visible: hidden behind the world per pixel by the renderer (see xray_headDepthTest)
        info->depthTest[e] = value[e] == 1;
    }
    // Visibility of the head is needed for the center fade of the elements drawn through walls, and for the elements drawn only when visible
    // if the renderer can not hide them per pixel (then they are drawn whole only when the head is visible, in their place).
    // The trace is done only by head_draw, CG_PlayerSprites does not need it.
    info->needVisibility = (anyThroughWalls && xray_centerFadeEnabled()) || (anyVisibleOnly && !xray_headDepthAvailable());

    // Nation icon only when visible and nothing else is on: the game draws it as usual (its 3D icon is hidden behind walls exactly).
    // With the name or the weapon it's drawn by the head info, in the right order. By the cvars only, so it does not move when the player hides.
    if (value[HEAD_NATION_ICON] == 1 && !value[HEAD_NAME] && !value[HEAD_WEAPON_ICON] && !value[HEAD_WEAPON_NAME]) {
        info->element[HEAD_NATION_ICON] = false;
        info->gameNationIcon = true;
    }

    // Too far: the head info draws nothing (the nation icon of the game stays as it is)
    if (cg_headMaxDistance->value.decimal > 0) {
        vec3_t delta;
        VectorSubtract(cent->lerpOrigin, cg.refdef.vieworg, delta);
        if (DotProduct(delta, delta) > cg_headMaxDistance->value.decimal * cg_headMaxDistance->value.decimal) {
            memset(info->element, 0, sizeof(info->element));
            memset(info->depthTest, 0, sizeof(info->depthTest));
            info->needVisibility = false;
        }
    }
    return true;
}

/** Value of the float dvar of the game, the default value if it does not exist yet or is not a float dvar yet. */
static float head_gameDvarFloat(dvar_t** dvar, const char* name, float defaultValue) {
    if (!*dvar)
        *dvar = Dvar_GetDvarByName(name);
    if (!*dvar || (*dvar)->type != DVAR_TYPE_FLOAT)
        return defaultValue;
    return (*dvar)->value.decimal;
}

/** Size cvar of a game icon (cg_scriptIconSize, cg_voiceIconSize, ...) scaled by cg_headIconScale. The engine draws the icon with the radius size + 10 world units. */
static float head_scaledIconSize(float size) {
    return (size + 10.0f) * cg_headIconScale->value.decimal - 10.0f;
}

/** Team of the followed player, as CG_PlayerSprites reads it (from the next snapshot). */
static int head_viewTeam() {
    snapshot_t* snap = cg.nextSnap ? cg.nextSnap : cg.snap;
    return clientInfo[snap->ps.clientNum].team;
}

/** Material name of the nation icon of the player (GSC self.headicon) if it's shown to us, the same rule as CG_PlayerSprites, NULL if none. */
static const char* head_nationIconName(centity_t* cent) {
    int viewTeam = head_viewTeam();
    int headIconTeam = cent->nextState.iHeadIconTeam;
    if (!cent->nextState.iHeadIcon || (headIconTeam && viewTeam != TEAM_SPECTATOR && viewTeam != headIconTeam))
        return NULL;
    const char* name = CL_GetConfigString(cent->nextState.iHeadIcon + 0x1e);
    return name[0] ? name : NULL;
}

/**
 * Top of the other icons the game draws over the head of a player with the head info (world units over the head bone), 0 if there is none.
 * The nation icon is drawn by the head info, the game draws one of the lag / chat icons (CG_PlayerSprites). An icon is centered 21 units over the head
 * and has the radius size + 10 world units, but at least cg_headIconMinScreenRadius of the screen height (CG_PlayerFloatSprite, CL_DrawSprite).
 */
static float head_gameIconsTop(centity_t* cent, const vec3_t head) {
    int viewTeam = head_viewTeam();
    int team = clientInfo[cent->nextState.clientNum].team;
    int eFlags = cent->nextState.eFlags;
    float size = -1;
    if (eFlags & EF_CONNECTION)     // connection problem icon (CG_PlayerSprites 004dbdcc: test al, al / jns)
        size = head_gameDvarFloat(&cg_connectionIconSize, "cg_connectionIconSize", 0);
    else if ((team == viewTeam || viewTeam == TEAM_SPECTATOR) && (centity_voiceIconTime(cent) > cg.time || (eFlags & EF_TALK)))
        size = head_gameDvarFloat(&cg_voiceIconSize, "cg_voiceIconSize", 0);
    float scale = cg_headIconScale->value.decimal;
    if (size < 0 || scale <= 0)
        return 0;

    // Radius of the icon in world units, made bigger by the engine for far players (both scaled by cg_headIconScale, see CG_PlayerFloatSprite)
    vec3_t delta;
    VectorSubtract(head, cg.refdef.vieworg, delta);
    float minRadius = scale * head_gameDvarFloat(&cg_headIconMinScreenRadius, "cg_headIconMinScreenRadius", 0.02f) * sqrtf(DotProduct(delta, delta)) * tanf(cg.refdef.fov_y * (float)M_PI / 360.0f) * 2;
    float radius = (size + 10) * scale > minRadius ? (size + 10) * scale : minRadius;

    return 21 + radius;
}

/**
 * Radius of the game icon (size cvar like cg_scriptIconSize) on the screen in the 640x480 virtual space, drawn at the world point, the same as the
 * game draws it (CG_PlayerFloatSprite, RB_TessEntity): the radius size + 10 world units scaled by cg_headIconScale, but at least
 * cg_headIconMinScreenRadius (also scaled) of the screen height. With cg_constantSizeHeadIcons it's (size + 10) * 0.0043 of the screen height.
 * So the size depends only on the size cvar, cg_headIconScale and the distance. 0 if hidden or behind the view.
 */
static float head_iconScreenRadius(float size, const vec3_t point) {
    float scale = cg_headIconScale->value.decimal;
    if (scale <= 0)
        return 0;
    float radius = (size + 10.0f) * scale;

    if (!cg_constantSizeHeadIcons)
        cg_constantSizeHeadIcons = Dvar_GetDvarByName("cg_constantSizeHeadIcons");
    if (cg_constantSizeHeadIcons && cg_constantSizeHeadIcons->type == DVAR_TYPE_BOOL && cg_constantSizeHeadIcons->value.boolean)
        return radius * 0.0043f * 480.0f;

    // Part of the screen height: the radius projected at the depth of the point
    vec3_t delta;
    VectorSubtract(point, cg.refdef.vieworg, delta);
    float depth = DotProduct(delta, cg.refdef.viewaxis[0]);
    if (depth < 1.0f)
        return 0;
    float part = radius / (2 * depth * tanf(cg.refdef.fov_y * (float)M_PI / 360.0f));
    float minPart = scale * head_gameDvarFloat(&cg_headIconMinScreenRadius, "cg_headIconMinScreenRadius", 0.02f);
    return (part > minPart ? part : minPart) * 480.0f;
}

/** Point over the player's head where the head info starts (its bottom), above the icons of the game. */
static void head_getPoint(centity_t* cent, vec3_t point) {
    head_getHeadPos(cent, point);

    // The offset moves the game icons too (CG_PlayerFloatSprite)
    point[2] += cg_headOffset->value.decimal;
    float icons = head_gameIconsTop(cent, point);
    point[2] += icons > 0 ? icons + 2 : 10;    // just above the game icons, or just over the head
}

/**
 * Alpha of the element of the head info with the box (relative to the screen center in the 640x480 virtual space): drawn through walls for a hidden
 * player it fades near the screen center (by the closest point of the box), so it does not cover an enemy we aim at. A visible player is not faded,
 * an element drawn only when visible neither (its hidden pixels are not drawn).
 */
static float head_fade(const headInfo_t* info, int element, float x0, float y0, float x1, float y1) {
    return info->hidden && !info->depthTest[element] ? xray_centerFadeAlpha(x0, y0, x1, y1) : 1.0f;
}

/**
 * Start of drawing of the element, its place is kept whatever this returns. An element drawn only when visible is hidden behind the world per pixel
 * at the depth of the head info point (the stencil test of xray_headDepthTest), marked = the point is already tested for this player.
 * If the renderer can not do it, the element is drawn whole only when the head is visible. False if it's not drawn now.
 */
static bool head_beginElement(const headInfo_t* info, int element, const vec3_t point, bool* marked) {
    if (!info->depthTest[element])
        return true;
    if (!xray_headDepthAvailable())
        return !info->hidden;
    return xray_headDepthTest(point, marked);
}

/** End of drawing of the element started by head_beginElement (when it returned true). */
static void head_endElement(const headInfo_t* info, int element) {
    if (info->depthTest[element] && xray_headDepthAvailable())
        xray_headDepthTestEnd();
}

/** Head info: nation icon, name, weapon icon and weapon name over the players, like in CS:GO. Called in CG_Draw2D, under the HUD. */
static void head_draw() {
    if (xray_viewer == XRAY_VIEWER_NONE)
        return;

    // Text scale 0.2 and the weapon icon 2.4 lines high at scale 1
    float scale = 0.2f * cg_headNameScale->value.decimal;
    float lineHeight = (float)UI_TextHeight(fontNormal, scale) * 0.75f;  // the font line is taller than the letters
    float iconUnit = (float)UI_TextHeight(fontNormal, 0.2f) * 0.75f * 2.4f;
    float iconHeight = iconUnit * cg_headWeaponIconScale->value.decimal;
    float nationSize = head_gameDvarFloat(&cg_scriptIconSize, "cg_scriptIconSize", 0);
    const float alpha = 0.85f;  // of the icons and the weapon name
    bool depthTested = false;   // a point was marked for the depth test, the mark is cleared at the end

    for (int i = 0; i < MAX_CLIENTS; i++) {
        centity_t* cent = &cg_entities[i];
        headInfo_t info;
        if (!head_getInfo(cent, &info))
            continue;
        if (!info.element[HEAD_NATION_ICON] && !info.element[HEAD_NAME] && !info.element[HEAD_WEAPON_ICON] && !info.element[HEAD_WEAPON_NAME])
            continue;
        clientInfo_t* ci = &clientInfo[cent->currentState.clientNum];
        info.hidden = info.needVisibility && !head_isVisible(cent);

        vec3_t point;
        head_getPoint(cent, point);

        float x, y;
        if (!head_worldToScreen(point, &x, &y))
            continue;

        weaponDef_t* weaponDef = info.element[HEAD_WEAPON_ICON] || info.element[HEAD_WEAPON_NAME] ? head_weaponDef(head_heldWeapon(cent, ci)) : NULL;

        // Elements set to only when visible are hidden behind the world per pixel at the depth of the point, see head_beginElement
        bool marked = false;

        // Nation icon of the game (GSC self.headicon), then the game does not draw it (CG_PlayerSprites).
        // The same size as the icon drawn by the game, whatever else is drawn.
        const char* nationIcon = info.element[HEAD_NATION_ICON] ? head_nationIconName(cent) : NULL;
        float nationHeight = nationIcon ? head_iconScreenRadius(nationSize, point) * 2 : 0;
        if (nationIcon && nationHeight > 0) {
            if (head_beginElement(&info, HEAD_NATION_ICON, point, &marked)) {
                materialHandle_t* icon = CG_RegisterMaterialNoMip(nationIcon, MATERIAL_TYPE_DEFAULT);
                vec4_t color = { 1.0f, 1.0f, 1.0f, alpha * head_fade(&info, HEAD_NATION_ICON, x - nationHeight / 2, y - nationHeight, x + nationHeight / 2, y) };
                CG_DrawRotatedPic(x - nationHeight / 2, y - nationHeight, nationHeight, nationHeight, HORIZONTAL_ALIGN_CENTER, VERTICAL_ALIGN_CENTER, 0, color, icon);
                head_endElement(&info, HEAD_NATION_ICON);
            }
            y -= nationHeight + 2;
        }

        // Player name in the team color (teammates in their player color when they have one), without its color codes
        // (player names are colored only on the scoreboard)
        if (info.element[HEAD_NAME]) {
            if (head_beginElement(&info, HEAD_NAME, point, &marked)) {
                char name[sizeof(ci->name)];
                strip_text_codes(ci->name, name, sizeof(name), text_usesCoD2xCodes());
                vec4_t teamColor;
                if (!teamcolor_getPlayerColor(cent->currentState.clientNum, teamColor))
                    xray_getTeamColor(ci->team, teamColor);
                float width = (float)UI_TextWidth(name, INT_MAX, fontNormal, scale);
                teamColor[3] *= head_fade(&info, HEAD_NAME, x - width / 2, y - lineHeight, x + width / 2, y);
                UI_DrawText(name, INT_MAX, fontNormal, x - width / 2, y, HORIZONTAL_ALIGN_CENTER, VERTICAL_ALIGN_CENTER, scale, teamColor, TEXT_STYLE_SHADOWED);
                head_endElement(&info, HEAD_NAME);
            }
            y -= lineHeight + 1;
        }

        // The killfeed icon (side view), or the HUD icon if the weapon has none (some grenades)
        if (weaponDef && info.element[HEAD_WEAPON_ICON] && iconHeight > 0) {
            const char* iconName = weaponDef->killIcon;
            bool wide = weaponDef->wideKillIcon;
            if (!iconName[0]) {
                iconName = weaponDef->hudIcon;
                wide = false;
            }
            if (iconName[0]) {
                if (head_beginElement(&info, HEAD_WEAPON_ICON, point, &marked)) {
                    materialHandle_t* icon = CG_RegisterMaterialNoMip(iconName, MATERIAL_TYPE_DEFAULT);
                    float iconWidth = wide ? iconHeight * 2 : iconHeight;
                    vec4_t color = { 1.0f, 1.0f, 1.0f, alpha * head_fade(&info, HEAD_WEAPON_ICON, x - iconWidth / 2, y - iconHeight, x + iconWidth / 2, y) };
                    CG_DrawRotatedPic(x - iconWidth / 2, y - iconHeight, iconWidth, iconHeight, HORIZONTAL_ALIGN_CENTER, VERTICAL_ALIGN_CENTER, 0, color, icon);
                    head_endElement(&info, HEAD_WEAPON_ICON);
                }
                y -= iconHeight + 1;
            }
        }

        // Weapon name
        if (weaponDef && info.element[HEAD_WEAPON_NAME] && weaponDef->displayName[0]) {
            if (head_beginElement(&info, HEAD_WEAPON_NAME, point, &marked)) {
                char name[64];
                strip_text_codes(SEH_LocalizeTextMessage(weaponDef->displayName, "weapon name", 0), name, sizeof(name), text_usesCoD2xCodes());
                float nameWidth = (float)UI_TextWidth(name, INT_MAX, fontNormal, scale * 0.8f);
                vec4_t color = { 1.0f, 1.0f, 1.0f, alpha * head_fade(&info, HEAD_WEAPON_NAME, x - nameWidth / 2, y - lineHeight * 0.8f, x + nameWidth / 2, y) };
                UI_DrawText(name, INT_MAX, fontNormal, x - nameWidth / 2, y, HORIZONTAL_ALIGN_CENTER, VERTICAL_ALIGN_CENTER, scale * 0.8f, color, TEXT_STYLE_SHADOWED);
                head_endElement(&info, HEAD_WEAPON_NAME);
            }
        }

        depthTested |= marked;
    }

    // The stencil mark of the depth test is cleared, after all the head info is drawn
    if (depthTested)
        xray_headDepthClear();
}

/**
 * The head info point of the player like head_draw computes it (its bottom, above the icons of the game): in the world, on the
 * screen (units of the 640x480 screen from its center) and its distance in front of the camera. False if behind the camera.
 * For the tests (debug command headpoint), it does not check whether the head info shows the player.
 */
bool head_testPoint(int clientNum, vec3_t point, float* screenX, float* screenY, float* depth) {
    if (clientNum < 0 || clientNum >= MAX_CLIENTS)
        return false;
    head_getPoint(&cg_entities[clientNum], point);
    vec3_t delta;
    VectorSubtract(point, cg.refdef.vieworg, delta);
    *depth = DotProduct(delta, cg.refdef.viewaxis[0]);
    return head_worldToScreen(point, screenX, screenY);
}

/**
 * True if the name under the crosshair of the game (CG_DrawCrosshairNames) is not drawn, because the head info draws the name of that player.
 * Runs the crosshair scan of the game (CG_ScanForCrosshairEntity) like CG_DrawCrosshairNames does, so the target is the current one.
 * Nothing is scanned when the game would not scan either (crosshair names off, third person) or the head name is off for the viewer.
 */
static bool head_hidesCrosshairName() {
    int state = head_viewerState();
    if (state < 0)
        return false;
    if (!cg_headName[state]->value.integer)
        return false;
    if (!cg_drawCrosshairNames->value.boolean || cg.in_thirdperson)
        return false;

    CG_ScanForCrosshairEntity();

    int clientNum = cg.crosshairClientNum;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS)
        return false;

    // The same rules as head_draw: the name is drawn if the player is shown and the name is on (not too far)
    headInfo_t info;
    return head_getInfo(&cg_entities[clientNum], &info) && info.element[HEAD_NAME];
}



// 004c97c0    void CG_DrawCrosshairNames()
static void CG_DrawCrosshairNames() {
    // CoD2x: Name and weapon over the players for spectators (and dead players over their teammates)
    head_draw();
    // CoD2x: End

    // CoD2x: The name under the crosshair is not drawn when the head info draws the name of that player (the crosshair scan is already done)
    if (head_hidesCrosshairName())
        return;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004c97c0);
}


// 004dbcc0    void CG_PlayerSprites(struct centity_t* cent @ eax)
static void CG_PlayerSprites(centity_t* cent)
{
    // CoD2x: Size of the nation icon scaled by cg_headIconScale (the engine also places the next icon by it), set only for this call -
    // the dvar is registered again on map load and must keep its own value
    if (!cg_scriptIconSize)
        cg_scriptIconSize = Dvar_GetDvarByName("cg_scriptIconSize");
    float savedSize = 0;
    bool setSize = cg_scriptIconSize && cg_scriptIconSize->type == DVAR_TYPE_FLOAT;
    if (setSize) {
        savedSize = cg_scriptIconSize->value.decimal;
        cg_scriptIconSize->value.decimal = head_scaledIconSize(savedSize);
    }
    // CoD2x: End

    // CoD2x: For players of the head info the game draws the nation icon only if it's set to be drawn only when visible and nothing else is on,
    // otherwise it's hidden or drawn by the head info (in the right order with the name)
    headInfo_t info;
    int savedHeadIcon = cent->nextState.iHeadIcon;
    bool hideHeadIcon = head_getInfo(cent, &info) && !info.gameNationIcon;
    if (hideHeadIcon)
        cent->nextState.iHeadIcon = 0;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004dbcc0, 0, EAX(cent));

    // CoD2x: Back to the head icon of the player
    if (hideHeadIcon)
        cent->nextState.iHeadIcon = savedHeadIcon;
    // CoD2x: End

    // CoD2x: Back to the value of the dvar
    if (setSize)
        cg_scriptIconSize->value.decimal = savedSize;
    // CoD2x: End
}

static void CG_PlayerSprites_Win32() {
    centity_t* cent;
    ASM( movr, cent, "eax" );

    CG_PlayerSprites(cent);
}


// 004dbba0    void CG_PlayerFloatSprite(struct centity_t* cent @ esi, void* material, float size, int32_t height, uint8_t constantSize)
static void CG_PlayerFloatSprite(centity_t* cent, void* material, float size, int height, int constantSize, bool nationIcon)
{
    // CoD2x: All icons over the head are scaled by cg_headIconScale (0 = hidden) and moved by the head info offset. The minimum screen size
    // (cg_headIconMinScreenRadius, keeps far icons readable) is scaled too, otherwise a smaller icon would stay the same at a distance.
    // The size of the nation icon is already scaled (cg_scriptIconSize in CG_PlayerSprites).
    float scale = cg_headIconScale->value.decimal;
    if (scale <= 0)
        return;
    if (!nationIcon)
        size = head_scaledIconSize(size);
    height += (int)cg_headOffset->value.decimal;

    head_gameDvarFloat(&cg_headIconMinScreenRadius, "cg_headIconMinScreenRadius", 0);
    float savedMinRadius = 0;
    bool setMinRadius = cg_headIconMinScreenRadius && cg_headIconMinScreenRadius->type == DVAR_TYPE_FLOAT;
    if (setMinRadius) {
        savedMinRadius = cg_headIconMinScreenRadius->value.decimal;
        cg_headIconMinScreenRadius->value.decimal *= scale;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004dbba0, 4, ESI(cent), PUSH(material), PUSH(size), PUSH(height), PUSH(constantSize));

    // CoD2x: Back to the value of the dvar
    if (setMinRadius)
        cg_headIconMinScreenRadius->value.decimal = savedMinRadius;
    // CoD2x: End
}

static void CG_PlayerFloatSprite_Win32(void* material, float size, int height, int constantSize) {
    centity_t* cent;
    ASM( movr, cent, "esi" );

    CG_PlayerFloatSprite(cent, material, size, height, constantSize, false);
}

// The call of the nation icon (script head icon)
static void CG_PlayerFloatSprite_NationIcon_Win32(void* material, float size, int height, int constantSize) {
    centity_t* cent;
    ASM( movr, cent, "esi" );

    CG_PlayerFloatSprite(cent, material, size, height, constantSize, true);
}


// 004e0980    void CG_EntityEvent(int32_t event @ eax, struct centity_t* cent @ ecx)
static void CG_EntityEvent(int event, centity_t* cent)
{
    // CoD2x: Remember the grenade pulled by a player, until it's thrown
    int number = cent->nextState.number;
    if (number >= 0 && number < MAX_CLIENTS) {
        if (event == EV_PREP_OFFHAND) {
            head_offhand[number].weapon = cent->nextState.eventParm;
            head_offhand[number].time = cg.time;
        } else if (event == EV_USE_OFFHAND) {
            head_offhand[number].weapon = 0;
        }
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004e0980, 0, EAX(event), ECX(cent));
}

static void CG_EntityEvent_Win32() {
    int event;
    centity_t* cent;
    ASM( movr, event, "eax" );
    ASM( movr, cent, "ecx" );

    CG_EntityEvent(event, cent);
}



/** Called only once on game start after common inicialization. Registers the cvars of the head info. */
void head_init() {
    enum dvarFlags_e flags = (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET);  // not saved to the config

    // The engine keeps the name pointer of a dvar (it does not copy the name), so the names are string literals - a name built in
    // a local buffer is gone after this function, the dvar can not be found by its name then (set creates another dvar)
    static const char* nationIconNames[HEAD_STATES] = { "cg_headNationIconSpectator", "cg_headNationIconDead", "cg_headNationIconAlive",
        "cg_headNationIconDeadMatch", "cg_headNationIconAliveMatch", "cg_headNationIconDemo" };
    static const char* playerNameNames[HEAD_STATES] = { "cg_headNameSpectator", "cg_headNameDead", "cg_headNameAlive",
        "cg_headNameDeadMatch", "cg_headNameAliveMatch", "cg_headNameDemo" };
    static const char* weaponIconNames[HEAD_STATES] = { "cg_headWeaponIconSpectator", "cg_headWeaponIconDead", "cg_headWeaponIconAlive",
        "cg_headWeaponIconDeadMatch", "cg_headWeaponIconAliveMatch", "cg_headWeaponIconDemo" };
    static const char* weaponNameNames[HEAD_STATES] = { "cg_headWeaponNameSpectator", "cg_headWeaponNameDead", "cg_headWeaponNameAlive",
        "cg_headWeaponNameDeadMatch", "cg_headWeaponNameAliveMatch", "cg_headWeaponNameDemo" };

    // Elements per state: 0 = off, 1 = only when the player is visible, 2 = also through walls. The normal ones (Dead, Alive) are like vanilla:
    // only the nation icon. In a match there are the name and the weapon instead of it.
    static const int nationIcon[HEAD_STATES] = { 0, 1, 1, 0, 0, 0 };
    static const int playerName[HEAD_STATES] = { 2, 0, 0, 2, 2, 2 };
    static const int weaponIcon[HEAD_STATES] = { 2, 0, 0, 2, 2, 2 };
    static const int weaponName[HEAD_STATES] = { 0, 0, 0, 0, 0, 0 };
    for (int i = 0; i < HEAD_STATES; i++) {
        // Settings of the player for every state (Options - Interface - X-ray), saved to the config
        enum dvarFlags_e stateFlags = (enum dvarFlags_e)(flags | DVAR_ARCHIVE);
        cg_headNationIcon[i] = Dvar_RegisterInt(nationIconNames[i], nationIcon[i], 0, 2, stateFlags);
        cg_headName[i] = Dvar_RegisterInt(playerNameNames[i], playerName[i], 0, 2, stateFlags);
        cg_headWeaponIcon[i] = Dvar_RegisterInt(weaponIconNames[i], weaponIcon[i], 0, 2, stateFlags);
        cg_headWeaponName[i] = Dvar_RegisterInt(weaponNameNames[i], weaponName[i], 0, 2, stateFlags);
    }

    // The sizes are settings of the player too (Options - Interface - X-ray), saved to the config
    enum dvarFlags_e sizeFlags = (enum dvarFlags_e)(flags | DVAR_ARCHIVE);
    cg_headNameScale =          Dvar_RegisterFloat("cg_headNameScale", 1.0f, 0.3f, 3.0f, sizeFlags);
    cg_headWeaponIconScale =    Dvar_RegisterFloat("cg_headWeaponIconScale", 1.0f, 0.0f, 3.0f, sizeFlags);
    cg_headIconScale =          Dvar_RegisterFloat("cg_headIconScale", 1.0f, 0.0f, 10.0f, sizeFlags);
    cg_headOffset =             Dvar_RegisterFloat("cg_headOffset", 0.0f, -64.0f, 128.0f, flags);
    cg_headMaxDistance =        Dvar_RegisterFloat("cg_headMaxDistance", 0.0f, 0.0f, 10000.0f, flags);
}

/** Called before the entry point is called. Used to patch the memory. */
void head_patch() {
    patch_call(0x004cbd36, (unsigned int)CG_DrawCrosshairNames);
    patch_call(0x004cbd6b, (unsigned int)CG_DrawCrosshairNames);

    patch_call(0x004cbc7b, (unsigned int)CG_PlayerSprites_Win32); // 004cbc7b  call CG_PlayerSprites   (in CG_DrawPlayerSprites)

    // CG_PlayerFloatSprite calls in CG_PlayerSprites
    patch_call(0x004dbd69, (unsigned int)CG_PlayerFloatSprite_NationIcon_Win32);    // 004dbd69  e832feffff  call CG_PlayerFloatSprite   (script head icon)
    patch_call(0x004dbdb7, (unsigned int)CG_PlayerFloatSprite_Win32);               // 004dbdb7  e8e4fdffff  call CG_PlayerFloatSprite   (you in killcam)
    patch_call(0x004dbded, (unsigned int)CG_PlayerFloatSprite_Win32);               // 004dbded  e8aefdffff  call CG_PlayerFloatSprite   (connection problem)
    patch_call(0x004dbe4f, (unsigned int)CG_PlayerFloatSprite_Win32);               // 004dbe4f  e84cfdffff  call CG_PlayerFloatSprite   (talking / chat)
    patch_call(0x004e0393, (unsigned int)CG_EntityEvent_Win32); // 004e0393  e8e8050000  call CG_EntityEvent   (predicted player events)
    patch_call(0x004e1ac6, (unsigned int)CG_EntityEvent_Win32); // 004e1ac6  e8b5eeffff  call CG_EntityEvent   (event entities)
    patch_call(0x004e1b4f, (unsigned int)CG_EntityEvent_Win32); // 004e1b4f  e82ceeffff  call CG_EntityEvent   (entity events)
}
