#include "antiwallhack.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "antiwallhack_internal.h"
#include "cod2_common.h"
#include "cod2_math.h"
#include "cod2_dvars.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_xanim.h"
#include "cod2_weapon.h"
#include "cod2_server.h"


// The rule of the test: when unsure, the target is visible. A wrongly visible enemy only gives a wallhack a bit more,
// a wrongly hidden enemy is invisible for an honest player.
//
// The test of a pair (viewer, target), cheapest step first - the first step that knows the answer ends it:
//   1. team        players of one team always see each other
//   2. map         the visibility of the map (PVS) says the places can not see each other
//   3. unchanged   the pair was hidden in its last test and none of the two moved since
//   4. big box     the whole box around the target is behind one brush of the map (a proof, not a sample)
//   5. last ray    the ray that reached the target the last time reaches it again
//   6. rays        from the 2 eyes of the viewer to the eye, the weapon and the 3 body boxes of the target
//
// Viewer: his real eye, and the eye where his velocity takes him until the snapshot is on his screen.
// Target: his eye, 3 points on his weapon and 3 boxes (head, upper body, legs) put together of his place, eye, view and
// stance - his model is not posed. A moving target has all of it once more, one server frame ahead.

#define ANTIWALLHACK_LATENCY_BASE   60      // ms the viewer moves before he gets the snapshot, without his ping: one snapshot interval + reserve
#define ANTIWALLHACK_LATENCY_MAX    260     // ms, limit of base + ping of the viewer
#define ANTIWALLHACK_TARGET_MAX_MOVE 40.0f  // units, a longer move of the target in one server frame is a teleport
#define ANTIWALLHACK_MAX_PASSES     8       // max see-through surfaces (glass, foliage) one ray goes through
#define ANTIWALLHACK_WEAPON_LENGTH  26.0f   // units to the muzzle, for a weapon whose model has no tag_flash

#define ANTIWALLHACK_BOUNDS_MARGIN      8.0f    // the box around all the points of a player is this much bigger on every side
#define ANTIWALLHACK_OCCLUDER_TRIES     3       // brushes tried for the big box
#define ANTIWALLHACK_OCCLUDER_WALKS     16      // searches of the map for a brush the big box can cost for one eye
#define ANTIWALLHACK_UNCHANGED_DISTANCE 1.0f    // an eye or a point that moved less from its place of the last change did not move

// 1: players a client can not see are sent to him only as a frozen copy for their sounds (antiwallhack_snapshot.cpp)
static dvar_t* sv_antiWallhack;

// 0 = off, 1 = all the pairs are tested every server frame and the commands antiwallhack_status / antiwallhack_perf print
// the result and the cost, 2 = also the overlay on the listen server (boxes of the players as seen by the local player and
// the cost as text), 3 = also prints every change visible <-> hidden of every pair, 4 = also prints every pair of a real
// player every server frame (antiwallhack_frame: ...). See antiwallhack_debug.cpp.
dvar_t* sv_antiWallhack_debug;

antiwallhackPlayer_t antiwallhack_players[MAX_CLIENTS];
int antiwallhack_frameNum;
int antiwallhack_playerFrame[MAX_CLIENTS];

// State of a pair, [viewer][target] (the ones other files use are described in antiwallhack_internal.h)
int antiwallhack_pairFrame[MAX_CLIENTS][MAX_CLIENTS];
bool antiwallhack_visible[MAX_CLIENTS][MAX_CLIENTS];
bool antiwallhack_seen[MAX_CLIENTS][MAX_CLIENTS];
uint16_t antiwallhack_lastRay[MAX_CLIENTS][MAX_CLIENTS];
static int antiwallhack_visibleUntil[MAX_CLIENTS][MAX_CLIENTS]; // svs_time until the target is visible
static int antiwallhack_fullFrame[MAX_CLIENTS][MAX_CLIENTS];    // frame of the last test that found it hidden, 0 = none since it was seen
static bool antiwallhack_boxHidden[MAX_CLIENTS][MAX_CLIENTS];   // the big box hid the target in its last test
static int antiwallhack_sightHit[MAX_CLIENTS][MAX_CLIENTS][ANTIWALLHACK_RAYS];  // what blocked every ray the last time (number of CM_BoxSightTrace, 0 = nothing / not known)
static int antiwallhack_occluder[MAX_CLIENTS][MAX_CLIENTS][ANTIWALLHACK_EYES];  // the brush the big box was behind the last time, for every eye

// By the map, until another one is loaded (antiwallhack_checkMap)
static float antiwallhack_weaponLengths[256];   // by weapon: how far the muzzle is in its model, 0 = not looked up yet
static uint8_t* antiwallhack_hitKinds;          // by hit number of CM_BoxSightTrace: 0 = not known yet, 1 = blocks the sight, 2 = see-through
static int antiwallhack_hitKindsSize;

int antiwallhack_traces;
int antiwallhack_tracesSeeThrough;


/**
 * Another map can be loaded: the numbers of the brushes of the last one mean nothing in it. Called every server frame.
 */
static void antiwallhack_checkMap()
{
    static const void* brushes;
    static int numBrushes;
    static int time;

    if (brushes != cm_brushes || numBrushes != cm_numBrushes || svs_time < time)
    {
        memset(antiwallhack_sightHit, 0, sizeof(antiwallhack_sightHit));
        memset(antiwallhack_occluder, 0, sizeof(antiwallhack_occluder));
        memset(antiwallhack_fullFrame, 0, sizeof(antiwallhack_fullFrame));
        memset(antiwallhack_boxHidden, 0, sizeof(antiwallhack_boxHidden));
        antiwallhack_snapshotReset();
        memset(antiwallhack_weaponLengths, 0, sizeof(antiwallhack_weaponLengths));
        free(antiwallhack_hitKinds);
        antiwallhack_hitKinds = NULL;
        antiwallhack_hitKindsSize = 0;
    }
    brushes = cm_brushes;
    numBrushes = cm_numBrushes;
    time = svs_time;
}

static bool antiwallhack_isMaterialSeeThrough(int material)
{
    int surfType = SURF_TYPEINDEX(cm_materials[material].surfaceFlags);
    return surfType == SURF_TYPE_GLASS || surfType == SURF_TYPE_FOLIAGE;
}

/**
 * Can the thing CM_BoxSightTrace found in the way (its number) be seen through - a brush with a side of glass or foliage,
 * or a patch / terrain of such a material? The sight trace does not say what surface it hit, as the trace does.
 * The answer is remembered for every number until another map is loaded.
 */
static bool antiwallhack_isHitSeeThrough(int hit)
{
    if (hit <= 0)
        return false;
    if (hit >= antiwallhack_hitKindsSize) {
        int size = hit + 4096;
        uint8_t* bigger = (uint8_t*)realloc(antiwallhack_hitKinds, size);
        if (!bigger)
            return true;
        memset(bigger + antiwallhack_hitKindsSize, 0, size - antiwallhack_hitKindsSize);
        antiwallhack_hitKinds = bigger;
        antiwallhack_hitKindsSize = size;
    }
    if (antiwallhack_hitKinds[hit])
        return antiwallhack_hitKinds[hit] == 2;

    bool seeThrough = false;
    if (hit <= cm_numBrushes)
    {
        const cbrush_t* brush = &cm_brushes[hit - 1];
        for (int i = 0; i < 6 && !seeThrough; i++)
            seeThrough = antiwallhack_isMaterialSeeThrough(brush->axialMaterialNum[i]);
        for (int i = 0; i < brush->numsides && !seeThrough; i++)
            seeThrough = antiwallhack_isMaterialSeeThrough(brush->sides[i].materialNum);
    }
    else
        seeThrough = antiwallhack_isMaterialSeeThrough(*(uint16_t*)(cm_aabbTrees + (hit - cm_numBrushes - 1) * 0x20 + 0x18));

    antiwallhack_hitKinds[hit] = seeThrough ? 2 : 1;
    return seeThrough;
}

/**
 * Is the line between the two points blocked by something that can not be seen through?
 * Only solid brushes, patches and terrain of the map block it. Static models, players, glass and foliage do not, and
 * neither do entities (script brush models can be hidden or see-through, the server does not know).
 * lastHit: what blocked this line the last time (in and out), NULL = not remembered.
 */
static bool antiwallhack_isLineBlocked(const float* start, const float* end, int* lastHit = NULL)
{
    // The sight trace of the engine: no surface, no distance, only what is in the way (the first thing found, not the
    // nearest), and the brush of the last time is tried first. A wall is the answer at once.
    int hit = CM_BoxSightTrace(lastHit ? *lastHit : 0, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID);
    antiwallhack_traces++;
    bool seeThrough = hit && antiwallhack_isHitSeeThrough(hit);
    if (lastHit)
        *lastHit = seeThrough ? 0 : hit;
    if (!hit)
        return false;
    if (!seeThrough)
        return true;

    // Something see-through is in the way: the line is traced with its surfaces, and goes on behind glass and foliage
    vec3_t from, dir;
    VectorCopy(start, from);
    VectorSubtract(end, start, dir);
    float length = VectorLength(dir);
    if (length < 1.0f)
        return false;
    VectorScale(dir, 1.0f / length, dir);

    for (int pass = 0; pass < ANTIWALLHACK_MAX_PASSES; pass++)
    {
        trace_t tr;
        CM_BoxTrace(&tr, from, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID);
        antiwallhack_traces++;
        antiwallhack_tracesSeeThrough++;

        if (tr.fraction >= 1.0f)
            return false;

        int surfType = SURF_TYPEINDEX(tr.surfaceFlags);
        if (surfType != SURF_TYPE_GLASS && surfType != SURF_TYPE_FOLIAGE)
            return true;

        // See-through surface: go on from just behind it (a trace that starts inside a brush does not hit that brush)
        vec3_t point;
        Vec3Lerp(from, end, tr.fraction, point);
        VectorMA(point, 0.25f, dir, from);

        vec3_t rest;
        VectorSubtract(end, from, rest);
        if (DotProduct(rest, dir) <= 0)
            return false;
    }
    return false;
}

/**
 * Is the ray from the eye e of the viewer to the point p of the target blocked?
 * side 0 = the point itself (the middle of the box of a body part), 1 / 2 = the left / right edge of the box as the viewer
 * sees it, 3 = its top. A point without a box has only the side 0.
 */
bool antiwallhack_isRayBlocked(int viewerNum, int targetNum, int e, int p, int side)
{
    const float* eye = antiwallhack_players[viewerNum].eyes[e];
    const float* point = antiwallhack_players[targetNum].points[p];
    const vec3_t* half = antiwallhack_players[targetNum].halves[p];
    int* lastHit = &antiwallhack_sightHit[viewerNum][targetNum][ANTIWALLHACK_RAY(e, p, side)];

    if (side == 0)
        return antiwallhack_isLineBlocked(eye, point, lastHit);

    vec3_t moved;
    VectorCopy(point, moved);

    if (side == 3)
    {
        float up = fabsf(half[0][2]) + fabsf(half[1][2]) + fabsf(half[2][2]);
        if (up <= 0)
            return true;
        moved[2] += up;
        return antiwallhack_isLineBlocked(eye, moved, lastHit);
    }

    // Unit vector to the left of the ray, and how far the box reaches along it
    float dx = point[0] - eye[0];
    float dy = point[1] - eye[1];
    float length = sqrtf(dx * dx + dy * dy);
    if (length < 1.0f)
        return true;
    float leftX = -dy / length;
    float leftY = dx / length;

    float reach = fabsf(half[0][0] * leftX + half[0][1] * leftY) + fabsf(half[1][0] * leftX + half[1][1] * leftY)
        + fabsf(half[2][0] * leftX + half[2][1] * leftY);
    if (reach <= 0)
        return true;
    if (side == 2)
        reach = -reach;

    moved[0] += leftX * reach;
    moved[1] += leftY * reach;
    return antiwallhack_isLineBlocked(eye, moved, lastHit);
}

/** Squared distance of two points. */
static float antiwallhack_distanceSquared(const float* a, const float* b)
{
    vec3_t d;
    VectorSubtract(a, b, d);
    return DotProduct(d, d);
}

/**
 * How far the muzzle (bone tag_flash) is from the origin of the world model of the weapon.
 * The model of a weapon has no animation, so it is the place of the bone in the model as it was made (XModelParts.skel).
 * A weapon without the model or the bone gets ANTIWALLHACK_WEAPON_LENGTH. Looked up once for a weapon.
 */
static float antiwallhack_weaponLength(int weapon)
{
    float* length = &antiwallhack_weaponLengths[weapon];
    if (*length > 0)
        return *length;
    *length = ANTIWALLHACK_WEAPON_LENGTH;

    if (weapon > bg_numWeapons || !level_bgs || !level_bgs->GetXModel)
        return *length;
    const char* name = bg_weaponDefs[weapon]->worldModel;
    if (!name || strncmp(name, "xmodel/", 7) != 0) // SV_XModelGet drops the server on another name
        return *length;

    // XModel* (*GetXModel)(const char* name), SV_XModelGet on the server: the model is loaded already, it is only found
    XModel* model = ((XModel* (*)(const char*))level_bgs->GetXModel)(name);
    XModelParts_s* parts = model ? model->parts : NULL;
    if (!parts || !parts->hierarchy || !parts->hierarchy->names)
        return *length;

    const unsigned short* names = parts->hierarchy->names;
    const DObjAnimMat* bones = ((const DSkel_t*)(parts + 1))->Mat;  // the skeleton of the model as it was made follows the parts

    for (int b = 0; b < parts->numBones; b++)
    {
        if (names[b] == scr_const_tag_flash) {
            *length = fmaxf(VectorLength(bones[b].trans), 1.0f);
            break;
        }
    }
    return *length;
}

/** Adds a box to the points of the player: its middle and its 3 half axes (directions of length 1 and their half sizes). */
static void antiwallhack_addBox(antiwallhackPlayer_t* player, int* count, float x, float y, float z, const float* axisA, float halfA,
    const float* axisB, float halfB, float halfUp)
{
    VectorSet(player->points[*count], x, y, z);
    VectorScale(axisA, halfA, player->halves[*count][0]);
    VectorScale(axisB, halfB, player->halves[*count][1]);
    VectorSet(player->halves[*count][2], 0, 0, halfUp);
    (*count)++;
}

/**
 * The points of the player as a target, after his eye (points[0]): the weapon as a line in front of the eye, and 3 boxes
 * put together of what the server knows without posing his model - where he stands, where his eye is (it has the lean
 * and the stance in it), where he looks, and if he lies:
 *   standing, crouching: head around the eye, upper body between the eye and the feet (wider by the lean), legs at the feet
 *   prone: head around the eye, upper body and legs behind it along the direction he looks
 * The boxes are a little bigger than the body in any animation (a running leg, an elbow). Returns the number of the points.
 */
static int antiwallhack_posePoints(antiwallhackPlayer_t* player, const gentity_t* ent, const playerState_t* ps)
{
    const float* eye = player->points[0];
    int count = 1;
    memset(player->halves[0], 0, sizeof(player->halves[0]));

    vec3_t forward, right, up, yawAngles, yawForward, yawRight;
    AngleVectors(ps->viewangles, forward, right, up);
    VectorSet(yawAngles, 0, ps->viewangles[1], 0);
    AngleVectors(yawAngles, yawForward, yawRight, NULL);

    // The weapon: from the hands in front of the chest to the muzzle, along the direction he looks
    player->weaponCount = 0;
    if (ps->weapon > 0 && ps->weapon < 256)
    {
        float length = antiwallhack_weaponLength(ps->weapon);
        for (int w = 1; w <= ANTIWALLHACK_WEAPON_POINTS; w++)
        {
            float along = 12.0f + length * w / ANTIWALLHACK_WEAPON_POINTS;
            for (int i = 0; i < 3; i++)
                player->points[count][i] = eye[i] + forward[i] * along + right[i] * 5.0f - up[i] * 10.0f;
            memset(player->halves[count], 0, sizeof(player->halves[count]));
            count++;
        }
        player->weaponCount = ANTIWALLHACK_WEAPON_POINTS;
    }

    static const vec3_t axisX = { 1, 0, 0 };
    static const vec3_t axisY = { 0, 1, 0 };
    float bottom = ps->origin[2];

    if (ent->s.eFlags & EF_PRONE)
    {
        antiwallhack_addBox(player, &count, eye[0], eye[1], eye[2], axisX, 9, axisY, 9, 9);
        antiwallhack_addBox(player, &count, eye[0] - yawForward[0] * 24, eye[1] - yawForward[1] * 24, bottom + 11, yawForward, 22, yawRight, 15, 12);
        antiwallhack_addBox(player, &count, eye[0] - yawForward[0] * 62, eye[1] - yawForward[1] * 62, bottom + 9, yawForward, 20, yawRight, 16, 10);
    }
    else
    {
        float split = bottom + (eye[2] - bottom) * 0.5f;
        float top = eye[2] - 6.0f;
        antiwallhack_addBox(player, &count, eye[0], eye[1], eye[2] + 2, axisX, 9, axisY, 9, 10);
        antiwallhack_addBox(player, &count, (ps->origin[0] + eye[0]) * 0.5f, (ps->origin[1] + eye[1]) * 0.5f, (split + top) * 0.5f,
            axisX, 17 + fabsf(eye[0] - ps->origin[0]) * 0.5f, axisY, 17 + fabsf(eye[1] - ps->origin[1]) * 0.5f, (top - split) * 0.5f);
        antiwallhack_addBox(player, &count, ps->origin[0], ps->origin[1], (bottom + split) * 0.5f, axisX, 17, axisY, 17, (split - bottom) * 0.5f);
    }
    return count;
}

/**
 * Eye positions of the player as a viewer and the points of his body as a target, for this server frame.
 */
void antiwallhack_updatePlayer(int clientNum)
{
    antiwallhackPlayer_t* player = &antiwallhack_players[clientNum];
    gentity_t* ent = &g_entities[clientNum];
    gclient_t* client = (gclient_t*)ent->client;
    int lastFrame = antiwallhack_playerFrame[clientNum];
    antiwallhack_playerFrame[clientNum] = antiwallhack_frameNum;

    player->valid = client && ent->r.inuse && ent->r.linked && ent->s.eType == ET_PLAYER && ent->health > 0
        && client->sessionState == SESS_STATE_PLAYING && svs_clients[clientNum].state == CS_ACTIVE;
    if (!player->valid)
        return;

    const playerState_t* ps = &client->ps;

    // Viewer: his eye now, and where his velocity takes it until the snapshot is shown on his screen - as far as the
    // world lets it (he can not walk through a wall), 2 units in front of the wall
    int ping = svs_clients[clientNum].ping;
    if (ping < 0 || ping > ANTIWALLHACK_LATENCY_MAX) // bots have 999
        ping = 0;
    float latency = fminf(ANTIWALLHACK_LATENCY_BASE + ping, ANTIWALLHACK_LATENCY_MAX) / 1000.0f;

    float* eye = player->eyes[0];
    G_GetPlayerViewOrigin(ent, eye);

    vec3_t movedEye;
    VectorMA(eye, latency, ps->velocity, movedEye);
    trace_t tr;
    SV_Trace(&tr, eye, vec3_origin, vec3_origin, movedEye, ENTITYNUM_NONE, CONTENTS_SOLID, 0, NULL, 0);
    float fraction = tr.fraction;
    if (fraction < 1.0f) {
        float length = VectorLength(ps->velocity) * latency;
        fraction = length > 0 ? fmaxf(0.0f, fraction - 2.0f / length) : 0.0f;
    }
    Vec3Lerp(eye, movedEye, fraction, player->eyes[1]);

    // Target: his eye (who can see me, is seen by me), his weapon and the boxes of his body
    VectorCopy(eye, player->points[0]);
    player->poseCount = antiwallhack_posePoints(player, ent, ps);

    // The snapshot holds where the target is now and the viewer draws it later than that (interpolation), never sooner, so
    // a standing target gets no margin. A moving target gets his points again, one server frame ahead: the viewer then
    // has him one snapshot before he gets out and sees him come out, not appear already out.
    // The way of one server frame is the way of the last one (also right for a player moved by a script, who has no
    // velocity); a jump longer than a player can move is a teleport or a spawn
    static vec3_t lastOrigin[MAX_CLIENTS];
    vec3_t moved;
    VectorSubtract(ps->origin, lastOrigin[clientNum], moved);
    VectorCopy(ps->origin, lastOrigin[clientNum]);
    if (VectorLength(moved) > ANTIWALLHACK_TARGET_MAX_MOVE)
        VectorSet(moved, 0, 0, 0);
    // His points were not made in the last frame (nobody was sent him): the way of a frame by his velocity
    if (lastFrame != antiwallhack_frameNum - 1)
        VectorScale(ps->velocity, 1.0f / fmaxf(Dvar_GetInt("sv_fps"), 1), moved);

    player->pointCount = player->poseCount;
    if (moved[0] != 0 || moved[1] != 0 || moved[2] != 0)
    {
        for (int p = 1; p < player->poseCount; p++) {
            VectorAdd(player->points[p], moved, player->points[player->pointCount]);
            memcpy(player->halves[player->pointCount], player->halves[p], sizeof(player->halves[p]));
            player->pointCount++;
        }
    }

    // The box around everything of him that is tested (antiwallhack_isOccluded)
    VectorSet(player->boundsMins, 1e9f, 1e9f, 1e9f);
    VectorSet(player->boundsMaxs, -1e9f, -1e9f, -1e9f);
    for (int p = 0; p < player->pointCount; p++)
        for (int axis = 0; axis < 3; axis++)
        {
            float reach = fabsf(player->halves[p][0][axis]) + fabsf(player->halves[p][1][axis]) + fabsf(player->halves[p][2][axis])
                + ANTIWALLHACK_BOUNDS_MARGIN;
            if (player->points[p][axis] - reach < player->boundsMins[axis])
                player->boundsMins[axis] = player->points[p][axis] - reach;
            if (player->points[p][axis] + reach > player->boundsMaxs[axis])
                player->boundsMaxs[axis] = player->points[p][axis] + reach;
        }

    // Clusters of the map (PVS) his eyes and his points are in. A point inside a wall has none: no ray gets to it.
    for (int e = 0; e < ANTIWALLHACK_EYES; e++)
        player->eyeClusters[e] = CM_LeafCluster(CM_PointLeafnum_r(player->eyes[e], 0));

    // Also the 8 corners of the box around him: the middle of a body part can be in another cluster than its edge, or
    // inside a wall while the edge is not
    player->clusterCount = 0;
    for (int p = 0; p < player->pointCount + 8 && player->clusterCount >= 0; p++)
    {
        vec3_t corner;
        int c8 = p - player->pointCount;
        VectorSet(corner, (c8 & 1) ? player->boundsMaxs[0] : player->boundsMins[0], (c8 & 2) ? player->boundsMaxs[1] : player->boundsMins[1],
            (c8 & 4) ? player->boundsMaxs[2] : player->boundsMins[2]);
        int cluster = CM_LeafCluster(CM_PointLeafnum_r(c8 < 0 ? player->points[p] : corner, 0));
        if (cluster < 0)
            continue;
        int c = 0;
        while (c < player->clusterCount && player->clusters[c] != cluster)
            c++;
        if (c < player->clusterCount)
            continue;
        if (player->clusterCount >= ANTIWALLHACK_MAX_CLUSTERS)
            player->clusterCount = -1;
        else
            player->clusters[player->clusterCount++] = cluster;
    }

    // Did he move? Compared with the places of the last time he did, so that slow moves add up
    bool changed = player->changePointCount != player->pointCount;
    float limit = ANTIWALLHACK_UNCHANGED_DISTANCE * ANTIWALLHACK_UNCHANGED_DISTANCE;
    for (int e = 0; e < ANTIWALLHACK_EYES && !changed; e++)
        changed = antiwallhack_distanceSquared(player->eyes[e], player->changeEyes[e]) > limit;
    for (int p = 0; p < player->pointCount && !changed; p++)
        changed = antiwallhack_distanceSquared(player->points[p], player->changePoints[p]) > limit;
    if (changed)
    {
        player->changeFrame = antiwallhack_frameNum;
        player->changePointCount = player->pointCount;
        memcpy(player->changeEyes, player->eyes, sizeof(player->changeEyes));
        memcpy(player->changePoints, player->points, sizeof(vec3_t) * player->pointCount);
    }
}

/**
 * Can a place of the viewer see a place of the target, as the visibility of the map has it (PVS)? What the engine asks
 * for every entity of a snapshot (SV_AddEntitiesVisibleFromPoint), here for the eyes and all the points.
 * True when it is not known: an eye inside a wall, too many clusters, a map without visibility.
 */
static bool antiwallhack_inPVS(const antiwallhackPlayer_t* viewer, const antiwallhackPlayer_t* target)
{
    if (target->clusterCount < 0 || !cm_visibility)
        return true;

    for (int e = 0; e < ANTIWALLHACK_EYES; e++)
    {
        int cluster = viewer->eyeClusters[e];
        if (cluster < 0)
            return true;
        if (e > 0 && cluster == viewer->eyeClusters[e - 1])
            continue;

        const uint8_t* pvs = CM_ClusterPVS(cluster);
        for (int c = 0; c < target->clusterCount; c++)
            if (pvs[target->clusters[c] >> 3] & (1 << (target->clusters[c] & 7)))
                return true;
    }
    return false;
}

/**
 * Is the whole box behind one brush of the map for the eye?
 *
 * A brush is convex, so when the lines from the eye to all 8 corners of the box go through the same brush, every line
 * from the eye to any place inside the box goes through it too - nothing in the box can be seen. That is not a sample as
 * the rays are: it can not hide a player who is seen. It answers only "hidden"; false means not known (a wall of several
 * brushes, a gap, terrain, glass) and the rays decide.
 *
 * The sight trace tests the brush it is given first (CM_BoxSightTrace), 8 such tests for an eye. lastBrush (in and out)
 * is the brush of the last time, tried first; then the one that blocks the first corner, then the one that blocks a
 * corner the last one did not.
 */
static bool antiwallhack_isBoxBehindBrush(const float* eye, const float* mins, const float* maxs, int* lastBrush)
{
    vec3_t corners[8];
    for (int c = 0; c < 8; c++)
        VectorSet(corners[c], (c & 1) ? maxs[0] : mins[0], (c & 2) ? maxs[1] : mins[1], (c & 4) ? maxs[2] : mins[2]);

    int brush = *lastBrush;
    int walks = 0;      // searches of the map for a brush
    *lastBrush = 0;

    for (int attempt = 0; attempt < ANTIWALLHACK_OCCLUDER_TRIES; attempt++)
    {
        int c;
        int other = 0;
        for (c = 0; c < 8; c++)
        {
            other = CM_BoxSightTrace(brush, eye, corners[c], vec3_origin, vec3_origin, 0, CONTENTS_SOLID);
            antiwallhack_traces++;
            if (other != brush)
                walks++;        // the brush did not block the corner: the map was searched for another one
            if (!brush)
                brush = other;
            if (other != brush || !other)
                break;
        }
        if (c == 8) {
            *lastBrush = brush;
            return true;
        }
        // The corner is seen, or it is behind terrain / glass, or it got too long: the rays decide
        if (!other || other > cm_numBrushes || antiwallhack_isHitSeeThrough(other) || walks > ANTIWALLHACK_OCCLUDER_WALKS)
            return false;
        brush = other;      // the brush that blocks the corner the last one did not
    }
    return false;
}

/**
 * Is the whole target - the box around all its points (boundsMins / boundsMaxs: every box, the weapon, the points a
 * frame ahead, and a margin) - behind one brush of the map, for both eyes of the viewer?
 */
static bool antiwallhack_isOccluded(int viewerNum, int targetNum)
{
    const antiwallhackPlayer_t* viewer = &antiwallhack_players[viewerNum];
    const antiwallhackPlayer_t* target = &antiwallhack_players[targetNum];

    for (int e = 0; e < ANTIWALLHACK_EYES; e++)
        if (!antiwallhack_isBoxBehindBrush(viewer->eyes[e], target->boundsMins, target->boundsMaxs, &antiwallhack_occluder[viewerNum][targetNum][e]))
            return false;
    return true;
}

/**
 * Line of sight test of the pair, see the steps at the top of the file. Returns how it ended: visible for
 * ANTIWALLHACK_RESULT_TEAM, _LAST_RAY, _REAL_EYE and _MOVED_EYE, hidden for the others.
 */
static antiwallhackResult_e antiwallhack_canSee(int viewerNum, int targetNum)
{
    const antiwallhackPlayer_t* viewer = &antiwallhack_players[viewerNum];
    const antiwallhackPlayer_t* target = &antiwallhack_players[targetNum];
    int* fullFrame = &antiwallhack_fullFrame[viewerNum][targetNum];
    bool* boxHidden = &antiwallhack_boxHidden[viewerNum][targetNum];

    if (OnSameTeam(&g_entities[viewerNum], &g_entities[targetNum]))
        return ANTIWALLHACK_RESULT_TEAM;

    // The map says no place of the viewer can see a place of the target
    if (!antiwallhack_inPVS(viewer, target))
        return ANTIWALLHACK_RESULT_PVS;

    // Hidden in the last test and nobody moved since. A pair the big box hid is done: the box would hide it again.
    // (A pair the rays hid gets its last ray tried first, below.)
    bool unchanged = *fullFrame > 0 && viewer->changeFrame <= *fullFrame && target->changeFrame <= *fullFrame;
    if (unchanged && *boxHidden)
        return ANTIWALLHACK_RESULT_UNCHANGED;

    // The whole box around the target is behind one brush: hidden for sure, nothing else has to be tested.
    // (When it is not, nothing is known - a wall of several brushes, a gap, open ground - and the rays decide.)
    if (!unchanged)
    {
        *boxHidden = antiwallhack_isOccluded(viewerNum, targetNum);
        if (*boxHidden) {
            *fullFrame = antiwallhack_frameNum;
            return ANTIWALLHACK_RESULT_OCCLUDED;
        }
    }

    // The ray that reached the target the last time
    int last = antiwallhack_lastRay[viewerNum][targetNum];
    if (ANTIWALLHACK_RAY_POINT(last) < target->pointCount
        && !antiwallhack_isRayBlocked(viewerNum, targetNum, ANTIWALLHACK_RAY_EYE(last), ANTIWALLHACK_RAY_POINT(last), ANTIWALLHACK_RAY_SIDE(last)))
        return ANTIWALLHACK_RESULT_LAST_RAY;

    // The same rays would be traced again
    if (unchanged)
        return ANTIWALLHACK_RESULT_UNCHANGED;

    // All the rays: from the real eye to the middle and the edges of every point, from the moved eye only to the middles
    for (int e = 0; e < ANTIWALLHACK_EYES; e++)
        for (int p = 0; p < target->pointCount; p++)
        {
            int sides = (e == 0 && p > 0) ? ANTIWALLHACK_SIDES : 1;
            for (int side = 0; side < sides; side++)
            {
                if (!antiwallhack_isRayBlocked(viewerNum, targetNum, e, p, side)) {
                    antiwallhack_lastRay[viewerNum][targetNum] = ANTIWALLHACK_RAY(e, p, side);
                    return e == 0 ? ANTIWALLHACK_RESULT_REAL_EYE : ANTIWALLHACK_RESULT_MOVED_EYE;
                }
            }
        }

    *fullFrame = antiwallhack_frameNum;
    return ANTIWALLHACK_RESULT_HIDDEN;
}

/**
 * The test of a pair in this server frame: can the viewer see the target (both alive playing players, their points are
 * made for this frame)? With the time the target stays visible after the last ray that reached it.
 */
bool antiwallhack_testPair(int viewerNum, int targetNum, antiwallhackResult_e* resultOut)
{
    int* visibleUntil = &antiwallhack_visibleUntil[viewerNum][targetNum];
    if (*visibleUntil - svs_time > ANTIWALLHACK_HOLD_TIME) // svs_time was reset by a new map
        *visibleUntil = 0;

    antiwallhackResult_e result = antiwallhack_canSee(viewerNum, targetNum);
    bool seen = result <= ANTIWALLHACK_RESULT_MOVED_EYE || result == ANTIWALLHACK_RESULT_TEAM;
    antiwallhack_seen[viewerNum][targetNum] = seen;
    if (seen) {
        *visibleUntil = svs_time + ANTIWALLHACK_HOLD_TIME;
        antiwallhack_fullFrame[viewerNum][targetNum] = 0;
    }

    bool visible = *visibleUntil >= svs_time;
    if (result == ANTIWALLHACK_RESULT_HIDDEN && visible)
        result = ANTIWALLHACK_RESULT_HELD;

    antiwallhack_pairFrame[viewerNum][targetNum] = antiwallhack_frameNum;
    antiwallhack_visible[viewerNum][targetNum] = visible;
    if (resultOut)
        *resultOut = result;
    return visible;
}

/** Is sv_antiWallhack on: players a client can not see are hidden in his snapshots. */
bool antiwallhack_isEnabled()
{
    return sv_antiWallhack && sv_antiWallhack->value.integer != 0;
}

/** Called every server frame after the game frame. */
void antiwallhack_serverFrame()
{
    antiwallhack_checkMap();
    antiwallhack_frameNum++;
    antiwallhack_debugServerFrame();
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void antiwallhack_init()
{
    sv_antiWallhack = Dvar_RegisterInt("sv_antiWallhack", 0, 0, 1, DVAR_CHANGEABLE_RESET);
    sv_antiWallhack_debug = Dvar_RegisterInt("sv_antiWallhack_debug", 0, 0, 4, DVAR_CHANGEABLE_RESET);

    antiwallhack_debugInit();
}
