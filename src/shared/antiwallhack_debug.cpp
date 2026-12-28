#include "antiwallhack.h"

#include <chrono>
#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "antiwallhack_internal.h"
#include "cod2_common.h"
#include "cod2_math.h"
#include "cod2_dvars.h"
#include "cod2_cmd.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_server.h"
#include "cod2_client.h"


// Server frames a debug line lives. CL_FlushDebugData counts the lines down and then gives the list to the renderer, so a
// line added after it has to survive the next one to be drawn (once).
#define ANTIWALLHACK_DEBUG_FRAMES   2

// Cost of the test since the last antiwallhack_perf (times in ms)
struct antiwallhackPerf_t {
    int frames;
    int players;                        // sum of the tested players of the frames
    double time;                        // whole antiwallhack_debugServerFrame, with its prints
    double timeMax;                     // the slowest frame
    double timePoses;                   // eyes and points of the players (antiwallhack_updatePlayer)
    int traces;
    int tracesMax;                      // the frame with the most traces
    int pairs[ANTIWALLHACK_RESULT_COUNT];
    int pairTraces[ANTIWALLHACK_RESULT_COUNT];
    double pairTime[ANTIWALLHACK_RESULT_COUNT];
    double timeGame;                    // game frames of the engine (G_RunFrame: scripts, players, entities), to compare with
    double timeGameMax;
    int gameFrames;
};

// Cost of the test for the text on the screen (antiwallhack_hudLine): the last server frame and the last second
struct antiwallhackLive_t {
    double ms, msAverage, msMax;        // poses + pairs, without the prints
    int traces, tracesAverage, tracesMax;
    int players, pairs;
    int results[ANTIWALLHACK_RESULT_COUNT];
    double game;                        // game frame of the engine
    // The second that is being measured
    int frames, sumTraces, nextTraces;
    double sumMs, nextMs;
    int startTime;
};

static antiwallhackPerf_t antiwallhack_perf;
static antiwallhackLive_t antiwallhack_live;

static uint8_t antiwallhack_lastResult[MAX_CLIENTS][MAX_CLIENTS];   // [viewer][target] antiwallhackResult_e of the last frame
static uint8_t antiwallhack_lastTested[MAX_CLIENTS][MAX_CLIENTS];   // the same, of the last frame the pair was not skipped as unchanged

static int antiwallhack_snapshotSent[MAX_CLIENTS], antiwallhack_snapshotHidden[MAX_CLIENTS];   // by client: other players in his snapshots since the last antiwallhack_status


/** Called every server frame with the time the game frame of the engine took, for antiwallhack_perf and the overlay. */
void antiwallhack_gameFrameTime(double milliseconds)
{
    antiwallhack_live.game = milliseconds;
    antiwallhack_perf.timeGame += milliseconds;
    antiwallhack_perf.gameFrames++;
    if (milliseconds > antiwallhack_perf.timeGameMax)
        antiwallhack_perf.timeGameMax = milliseconds;
}

/** Another player was put into a snapshot of the client: as he is, or hidden (as the frozen copy). For antiwallhack_status. */
void antiwallhack_debugCountSnapshot(int clientNum, bool hidden)
{
    if (hidden)
        antiwallhack_snapshotHidden[clientNum]++;
    else
        antiwallhack_snapshotSent[clientNum]++;
}

/**
 * The plain line of sight, without any margin: from the real eye of the viewer to the eye, the weapon and the boxes of
 * the target as they are now. What the test has to be ahead of - for the overlay and the frame log (sv_antiWallhack_debug 4).
 */
static bool antiwallhack_canSeeNow(int viewerNum, int targetNum)
{
    for (int p = 0; p < antiwallhack_players[targetNum].poseCount; p++)
        for (int side = 0; side < (p > 0 ? ANTIWALLHACK_SIDES : 1); side++)
            if (!antiwallhack_isRayBlocked(viewerNum, targetNum, 0, p, side))
                return true;
    return false;
}

/**
 * Called every server frame after the game frame. With sv_antiWallhack_debug all the pairs are tested here, for the
 * overlay and the measuring. Else a pair is tested only when a snapshot with the target is built for the viewer
 * (antiwallhack_filterSnapshot).
 */
void antiwallhack_debugServerFrame()
{
    int debug = sv_antiWallhack_debug->value.integer;
    if (!debug)
        return;

    auto timeStart = std::chrono::steady_clock::now();
    antiwallhackPerf_t* perf = &antiwallhack_perf;
    antiwallhackLive_t* live = &antiwallhack_live;
    live->players = 0;
    live->pairs = 0;
    live->traces = 0;
    memset(live->results, 0, sizeof(live->results));

    int maxClients = Dvar_GetInt("sv_maxclients");
    if (maxClients > MAX_CLIENTS)
        maxClients = MAX_CLIENTS;

    for (int i = 0; i < maxClients; i++) {
        antiwallhack_updatePlayer(i);
        if (antiwallhack_players[i].valid)
            live->players++;
    }
    for (int i = maxClients; i < MAX_CLIENTS; i++)
        antiwallhack_players[i].valid = false;

    auto timePairs = std::chrono::steady_clock::now();
    live->ms = std::chrono::duration<double, std::milli>(timePairs - timeStart).count();
    perf->timePoses += live->ms;
    perf->players += live->players;

    for (int viewerNum = 0; viewerNum < maxClients; viewerNum++)
    {
        if (!antiwallhack_players[viewerNum].valid)
            continue;

        for (int targetNum = 0; targetNum < maxClients; targetNum++)
        {
            if (targetNum == viewerNum || !antiwallhack_players[targetNum].valid)
                continue;

            bool wasVisible = antiwallhack_visible[viewerNum][targetNum];
            int traces = antiwallhack_traces;
            antiwallhackResult_e result;
            bool visible = antiwallhack_testPair(viewerNum, targetNum, &result);
            traces = antiwallhack_traces - traces;

            // Cost of the pair by its result (the debug prints under it are not a part of it)
            auto timePair = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(timePair - timePairs).count();
            perf->pairs[result]++;
            perf->pairTraces[result] += traces;
            perf->pairTime[result] += ms;
            perf->traces += traces;
            live->ms += ms;
            live->traces += traces;
            live->pairs++;
            live->results[result]++;
            antiwallhack_lastResult[viewerNum][targetNum] = result;
            if (result != ANTIWALLHACK_RESULT_UNCHANGED)
                antiwallhack_lastTested[viewerNum][targetNum] = result;

            if (debug >= 3 && visible != wasVisible)
                Com_Printf("antiwallhack: %i %s ^7-> %i %s ^7is %s\n", viewerNum, svs_clients[viewerNum].name,
                    targetNum, svs_clients[targetNum].name, visible ? "^2visible" : "^1hidden");

            // Frame log of what real players (not bots) get, for the tests of moving players:
            //   antiwallhack_frame: 12350 0 -> 1 seen now 0 viewer 400.0 1300.0 -3.0 target 970.0 1180.0 -17.0
            // seen = a ray reached the target, held = none did but it is still visible, hidden; now = the plain line of sight
            if (debug >= 4 && !svs_clients[viewerNum].bIsTestClient)
            {
                const float* v = g_entities[viewerNum].r.currentOrigin;
                const float* t = g_entities[targetNum].r.currentOrigin;
                Com_Printf("antiwallhack_frame: %i %i -> %i %s now %i viewer %.1f %.1f %.1f target %.1f %.1f %.1f\n", svs_time,
                    viewerNum, targetNum, antiwallhack_seen[viewerNum][targetNum] ? "seen" : visible ? "held" : "hidden",
                    antiwallhack_canSeeNow(viewerNum, targetNum), v[0], v[1], v[2], t[0], t[1], t[2]);
            }
            if (debug >= 3)
                timePair = std::chrono::steady_clock::now();
            timePairs = timePair;
        }
    }

    double time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - timeStart).count();
    perf->frames++;
    perf->time += time;
    if (time > perf->timeMax)
        perf->timeMax = time;
    if (live->traces > perf->tracesMax)
        perf->tracesMax = live->traces;

    // For the text on the screen: this frame, and the average and the slowest frame of every second
    live->frames++;
    live->sumMs += live->ms;
    live->sumTraces += live->traces;
    if (live->ms > live->nextMs) live->nextMs = live->ms;
    if (live->traces > live->nextTraces) live->nextTraces = live->traces;
    if (svs_time - live->startTime >= 1000 || svs_time < live->startTime)
    {
        live->msAverage = live->sumMs / live->frames;
        live->tracesAverage = live->sumTraces / live->frames;
        live->msMax = live->nextMs;
        live->tracesMax = live->nextTraces;
        live->frames = live->sumTraces = live->nextTraces = 0;
        live->sumMs = live->nextMs = 0;
        live->startTime = svs_time;
    }
}


#if COD2X_WIN32
/** Draws the 12 edges of a box given by its 8 corners (bit 0 of the corner number is its side in the first axis, ...). */
static void antiwallhack_drawBox(const vec3_t* corners, const float* color)
{
    // Corners i and j that differ in one axis
    for (int i = 0; i < 8; i++)
        for (int axis = 0; axis < 3; axis++)
            if (!(i & (1 << axis)))
                CL_AddDebugLine(corners[i], corners[i | (1 << axis)], color, ANTIWALLHACK_DEBUG_FRAMES, 0, 1);
}
#endif

/**
 * Listen server: the other players as the local player (client 0) gets them, drawn through the walls with a text:
 *   blue    teammate, always sent
 *   green   seen right now
 *   yellow  not seen now, but can be within his latency (with the reason), so already sent
 *   red     hidden (with the step of the test that hid him)
 * Only what the test really computed is drawn: the big box around the target when it was tested (purple = it hid him,
 * grey = not known), and the weapon line and the boxes of the body only when rays were traced to them.
 * The white cross is the point the ray got to. From level 3 a white cross is the moved eye of the local player.
 * Called after the engine removed the debug drawings of the last server frame (CL_FlushDebugData in SV_Frame).
 */
void antiwallhack_debugDraw()
{
#if COD2X_WIN32
    if (sv_antiWallhack_debug->value.integer < 2)
        return;

    static const vec4_t colVisible    = { 0, 1, 0, 1 };
    static const vec4_t colHidden     = { 1, 0, 0, 1 };
    static const vec4_t colSoon       = { 1, 1, 0, 1 };
    static const vec4_t colTeam       = { 0.3f, 0.6f, 1, 1 };
    static const vec4_t colWhite      = { 1, 1, 1, 1 };
    static const vec4_t colBoxHidden  = { 0.8f, 0.2f, 1, 1 };
    static const vec4_t colBoxUnknown = { 0.6f, 0.6f, 0.6f, 1 };

    const int viewerNum = 0;
    if (!antiwallhack_players[viewerNum].valid)
        return;

    // The moved eye is right in front of the camera, it is drawn only from level 3
    if (sv_antiWallhack_debug->value.integer >= 3)
        CL_AddDebugCrossPoint(antiwallhack_players[viewerNum].eyes[1], 2, colWhite, ANTIWALLHACK_DEBUG_FRAMES, 0, 1);

    for (int targetNum = 0; targetNum < MAX_CLIENTS; targetNum++)
    {
        const antiwallhackPlayer_t* target = &antiwallhack_players[targetNum];
        if (targetNum == viewerNum || !target->valid)
            continue;

        // A pair that was skipped because nobody moved keeps the drawing of its last real test: the skip comes and goes
        // from frame to frame with the idle animation, and the boxes would blink. The text on the screen counts the skips.
        int result = antiwallhack_lastResult[viewerNum][targetNum];
        if (result == ANTIWALLHACK_RESULT_UNCHANGED)
            result = antiwallhack_lastTested[viewerNum][targetNum];

        bool seen = antiwallhack_seen[viewerNum][targetNum];
        int lastRay = antiwallhack_lastRay[viewerNum][targetNum];
        const char* text;
        const float* color;
        if (result == ANTIWALLHACK_RESULT_TEAM) {
            text = "TEAMMATE: always sent";
            color = colTeam;
        } else if (!antiwallhack_visible[viewerNum][targetNum]) {
            text = result == ANTIWALLHACK_RESULT_PVS ? "HIDDEN: map visibility (PVS)" : result == ANTIWALLHACK_RESULT_OCCLUDED ? "HIDDEN: box behind one wall"
                : result == ANTIWALLHACK_RESULT_UNCHANGED ? "HIDDEN: nobody moved" : "HIDDEN: all rays blocked";
            color = colHidden;
        } else if (antiwallhack_canSeeNow(viewerNum, targetNum)) {
            text = "VISIBLE";
            color = colVisible;
        } else {
            text = !seen ? "SOON: was just visible" : ANTIWALLHACK_RAY_EYE(lastRay) == 0 ? "SOON: he moves out" : "SOON: you keep moving";
            color = colSoon;
        }

        // The big box was tested (the teammate, the map visibility and the skip of an unchanged pair come before it)
        bool boxTested = result != ANTIWALLHACK_RESULT_TEAM && result != ANTIWALLHACK_RESULT_PVS && result != ANTIWALLHACK_RESULT_UNCHANGED;
        if (boxTested)
        {
            vec3_t corners[8];
            for (int i = 0; i < 8; i++)
                VectorSet(corners[i], (i & 1) ? target->boundsMaxs[0] : target->boundsMins[0], (i & 2) ? target->boundsMaxs[1] : target->boundsMins[1],
                    (i & 4) ? target->boundsMaxs[2] : target->boundsMins[2]);
            antiwallhack_drawBox(corners, result == ANTIWALLHACK_RESULT_OCCLUDED ? colBoxHidden : colBoxUnknown);
        }

        // Rays were traced: the line of the weapon (its end is the muzzle) and the boxes of the body
        if (boxTested && result != ANTIWALLHACK_RESULT_OCCLUDED)
        {
            if (target->weaponCount > 0)
                CL_AddDebugLine(target->points[1], target->points[target->weaponCount], color, ANTIWALLHACK_DEBUG_FRAMES, 0, 1);

            for (int p = 1 + target->weaponCount; p < target->poseCount; p++)
            {
                const vec3_t* half = target->halves[p];
                vec3_t corners[8];
                for (int i = 0; i < 8; i++)
                    for (int k = 0; k < 3; k++)
                        corners[i][k] = target->points[p][k] + ((i & 1) ? half[0][k] : -half[0][k]) + ((i & 2) ? half[1][k] : -half[1][k])
                            + ((i & 4) ? half[2][k] : -half[2][k]);
                antiwallhack_drawBox(corners, color);
            }
        }

        if (seen && result != ANTIWALLHACK_RESULT_TEAM && ANTIWALLHACK_RAY_POINT(lastRay) < target->pointCount)
            CL_AddDebugCrossPoint(target->points[ANTIWALLHACK_RAY_POINT(lastRay)], 4, colWhite, ANTIWALLHACK_DEBUG_FRAMES, 0, 1);

        const gentity_t* ent = &g_entities[targetNum];
        vec3_t label;
        VectorSet(label, (ent->r.absmin[0] + ent->r.absmax[0]) * 0.5f, (ent->r.absmin[1] + ent->r.absmax[1]) * 0.5f, ent->r.absmax[2] + 8);
        CL_AddDebugString(label, color, 0.4f, text, 1);
    }
#endif
}

/**
 * Called every client frame (Windows). Keeps the overlay on the screen: the renderer gets the debug lines only for the frame
 * that follows CL_FlushDebugData, which the engine calls once a server frame - the lines would flash at sv_fps.
 */
void antiwallhack_frame()
{
#if COD2X_WIN32
    if (sv_antiWallhack_debug->value.integer < 2)
        return;

    // Gives the lines and texts to the renderer again. The argument is the tag of the drawings to remove, nothing has the tag 3.
    // 004123f0    void CL_FlushDebugData(int32_t fromServer)
    int tag = 3;
    ASM_CALL(RETURN_VOID, 0x004123f0, 1, PUSH(tag));
#endif
}

/**
 * Lines of text about the cost of the test, drawn on the screen of a listen server in real time (sv_antiWallhack_debug 2+):
 *   anti-wallhack  0.32 ms   avg 0.30   max 0.71   (game frame 0.38 ms)
 *   rays 641   avg 610   max 1204   players 16   pairs 240
 *   seen 5  team 112  pvs 84  unchanged 0  box 27  rays, hidden 12
 * Returns NULL when there is no such line (or the overlay is off).
 */
const char* antiwallhack_hudLine(int line)
{
    static char text[256];
    const antiwallhackLive_t* live = &antiwallhack_live;
    if (!sv_antiWallhack_debug || sv_antiWallhack_debug->value.integer < 2 || !live->players)
        return NULL;

    const int* r = live->results;
    switch (line)
    {
    case 0:
        snprintf(text, sizeof(text), "anti-wallhack  %.2f ms   avg %.2f   max %.2f   (game frame %.2f ms)", live->ms, live->msAverage,
            live->msMax, live->game);
        return text;
    case 1:
        snprintf(text, sizeof(text), "rays %i   avg %i   max %i   players %i   pairs %i", live->traces, live->tracesAverage,
            live->tracesMax, live->players, live->pairs);
        return text;
    case 2:
        snprintf(text, sizeof(text), "seen %i  team %i  pvs %i  unchanged %i  box %i  rays, hidden %i",
            r[ANTIWALLHACK_RESULT_LAST_RAY] + r[ANTIWALLHACK_RESULT_REAL_EYE] + r[ANTIWALLHACK_RESULT_MOVED_EYE] + r[ANTIWALLHACK_RESULT_HELD],
            r[ANTIWALLHACK_RESULT_TEAM], r[ANTIWALLHACK_RESULT_PVS], r[ANTIWALLHACK_RESULT_UNCHANGED], r[ANTIWALLHACK_RESULT_OCCLUDED],
            r[ANTIWALLHACK_RESULT_HIDDEN]);
        return text;
    }
    return NULL;
}

/**
 * Console command antiwallhack_perf: the cost of the test since its last call (sv_antiWallhack_debug 1; the prints of
 * the levels 3 and 4 are in the frame time, not in the times of the poses and the pairs). Averages of a server frame:
 *   antiwallhack_perf: 100 frames at sv_fps 20, 16.0 players, 240.0 pairs
 *   antiwallhack_perf: frame 0.322 ms (0.6 % of the server frame), slowest 0.710 ms, 646 traces, most 1202
 *   antiwallhack_perf: poses 0.060 ms (18.6 %), 3.8 us / player
 *   antiwallhack_perf: pairs 0.262 ms (81.4 %), 0.41 us / trace
 *   antiwallhack_perf: server: game frame of the engine 0.380 ms (slowest 1.200), the test adds 0.322 ms = 85 % of it, ...
 *   antiwallhack_perf: result      pairs  traces  traces / pair      ms  % of pairs time
 *   antiwallhack_perf: last ray     30.0    30.0            1.0   0.020              3.7
 *   ...
 * The results are the ones of antiwallhackResult_e. The "data" line is for tests/test_antiwallhack.py.
 */
static void antiwallhack_cmdPerf()
{
    const antiwallhackPerf_t* perf = &antiwallhack_perf;
    if (!sv_antiWallhack_debug->value.integer || perf->frames <= 0) {
        Com_Printf("antiwallhack_perf: no frames, set sv_antiWallhack_debug 1 and run a map\n");
        return;
    }

    double frames = perf->frames;
    int fps = Dvar_GetInt("sv_fps");
    int pairs = 0;
    double timePairs = 0;
    for (int r = 0; r < ANTIWALLHACK_RESULT_COUNT; r++) {
        pairs += perf->pairs[r];
        timePairs += perf->pairTime[r];
    }

    // What the test adds to the server: next to the game frame of the engine and in the time a server frame has
    double cost = (perf->timePoses + timePairs) / frames;
    double game = perf->gameFrames ? perf->timeGame / perf->gameFrames : 0.0;

    Com_Printf("antiwallhack_perf: %i frames at sv_fps %i, %.1f players, %.1f pairs\n", perf->frames, fps,
        perf->players / frames, pairs / frames);
    Com_Printf("antiwallhack_perf: frame %.3f ms (%.1f %% of the server frame), slowest %.3f ms, %.0f traces, most %i\n",
        perf->time / frames, fps > 0 ? perf->time / frames * fps / 10.0 : 0.0, perf->timeMax, perf->traces / frames, perf->tracesMax);
    Com_Printf("antiwallhack_perf: poses %.3f ms (%.1f %%), %.1f us / player\n", perf->timePoses / frames,
        perf->time > 0 ? perf->timePoses / perf->time * 100.0 : 0.0, perf->players ? perf->timePoses / perf->players * 1000.0 : 0.0);
    Com_Printf("antiwallhack_perf: pairs %.3f ms (%.1f %%), %.2f us / trace\n", timePairs / frames,
        perf->time > 0 ? timePairs / perf->time * 100.0 : 0.0, perf->traces ? timePairs / perf->traces * 1000.0 : 0.0);
    Com_Printf("antiwallhack_perf: server: game frame of the engine %.3f ms (slowest %.3f), the test adds %.3f ms = %.0f %% of it, %.1f %% of the %.1f ms of a server frame\n",
        game, perf->timeGameMax, cost, game > 0 ? cost / game * 100.0 : 0.0, fps > 0 ? cost * fps / 10.0 : 0.0, fps > 0 ? 1000.0 / fps : 0.0);
    Com_Printf("antiwallhack_perf: data frames=%i players=%.1f pairs=%.1f ms=%.4f frame=%.4f max=%.4f poses=%.4f traces=%.0f tracesMax=%i game=%.4f gameMax=%.4f\n",
        perf->frames, perf->players / frames, pairs / frames, cost, perf->time / frames, perf->timeMax, perf->timePoses / frames,
        perf->traces / frames, perf->tracesMax, game, perf->timeGameMax);

    static const char* names[ANTIWALLHACK_RESULT_COUNT] = { "last ray", "real eye", "moved eye", "held", "hidden", "pvs", "unchanged", "team", "occluded" };
    Com_Printf("antiwallhack_perf: result      pairs  traces  traces / pair      ms  %% of pairs time\n");
    for (int r = 0; r < ANTIWALLHACK_RESULT_COUNT; r++)
        Com_Printf("antiwallhack_perf: %-9s  %6.1f  %6.1f  %13.1f  %6.3f  %15.1f\n", names[r], perf->pairs[r] / frames,
            perf->pairTraces[r] / frames, perf->pairs[r] ? (double)perf->pairTraces[r] / perf->pairs[r] : 0.0,
            perf->pairTime[r] / frames, timePairs > 0 ? perf->pairTime[r] / timePairs * 100.0 : 0.0);

    memset(&antiwallhack_perf, 0, sizeof(antiwallhack_perf));
}

/**
 * Console command antiwallhack_status: what sv_antiWallhack did to the snapshots of every client since the last call,
 * how many traces went on behind glass or foliage, and with sv_antiWallhack_debug 1 the result of the last frame for
 * every pair:
 *   antiwallhack_status: snapshots of 0: 60 players sent, 120 hidden      (hidden = sent as the frozen copy)
 *   antiwallhack_status: 3 traces went on behind glass or foliage
 *   antiwallhack_status: client has 1: drawn 0 at 970 893 -22, events 12, on the server at 970 1100 -22, events 12
 *                                                              listen server: the entity of the player the local client has
 *   antiwallhack_status: 0 -> 1 visible eye 0 point 5 side 1   a ray reached the target: from which eye of the viewer (0 = the real
 *                                                              one, 1 = moved) to which point of the target (0 = its eye, then
 *                                                              the weapon and the boxes) and to which side of its box
 *   antiwallhack_status: 0 -> 2 visible held                   no ray reached it, it is still visible for ANTIWALLHACK_HOLD_TIME
 *   antiwallhack_status: 0 -> 3 hidden
 */
static void antiwallhack_cmdStatus()
{
    for (int clientNum = 0; clientNum < MAX_CLIENTS; clientNum++)
        if (antiwallhack_snapshotSent[clientNum] || antiwallhack_snapshotHidden[clientNum])
            Com_Printf("antiwallhack_status: snapshots of %i: %i players sent, %i hidden\n", clientNum,
                antiwallhack_snapshotSent[clientNum], antiwallhack_snapshotHidden[clientNum]);
    Com_Printf("antiwallhack_status: %i traces went on behind glass or foliage\n", antiwallhack_tracesSeeThrough);
    memset(antiwallhack_snapshotSent, 0, sizeof(antiwallhack_snapshotSent));
    memset(antiwallhack_snapshotHidden, 0, sizeof(antiwallhack_snapshotHidden));
    antiwallhack_tracesSeeThrough = 0;

#if COD2X_WIN32
    // Listen server: what the local client has of the other players, next to where they are on the server
    for (int clientNum = 1; clientNum < MAX_CLIENTS; clientNum++)
    {
        const gentity_t* ent = &g_entities[clientNum];
        const centity_t* cent = &cg_entities[clientNum];
        if (!ent->r.inuse || !ent->client || ent->s.eType != ET_PLAYER || !(cent->currentValid & 1))
            continue;
        const float* has = cent->nextState.pos.trBase;
        Com_Printf("antiwallhack_status: client has %i: drawn %i at %.0f %.0f %.0f, events %i, on the server at %.0f %.0f %.0f, events %i\n", clientNum,
            !(cent->nextState.eFlags & EF_NODRAW), has[0], has[1], has[2], cent->nextState.eventSequence & 255,
            ent->r.currentOrigin[0], ent->r.currentOrigin[1], ent->r.currentOrigin[2], ent->s.eventSequence & 255);
    }
#endif

    if (!sv_antiWallhack_debug->value.integer) {
        Com_Printf("antiwallhack_status: set sv_antiWallhack_debug 1 for the pairs\n");
        return;
    }

    for (int viewerNum = 0; viewerNum < MAX_CLIENTS; viewerNum++)
    {
        if (!antiwallhack_players[viewerNum].valid)
            continue;
        for (int targetNum = 0; targetNum < MAX_CLIENTS; targetNum++)
        {
            if (targetNum == viewerNum || !antiwallhack_players[targetNum].valid)
                continue;
            int ray = antiwallhack_lastRay[viewerNum][targetNum];
            if (antiwallhack_lastResult[viewerNum][targetNum] == ANTIWALLHACK_RESULT_TEAM)
                Com_Printf("antiwallhack_status: %i -> %i visible teammate\n", viewerNum, targetNum);
            else if (antiwallhack_seen[viewerNum][targetNum])
                Com_Printf("antiwallhack_status: %i -> %i visible eye %i point %i side %i\n", viewerNum, targetNum,
                    ANTIWALLHACK_RAY_EYE(ray), ANTIWALLHACK_RAY_POINT(ray), ANTIWALLHACK_RAY_SIDE(ray));
            else
                Com_Printf("antiwallhack_status: %i -> %i %s\n", viewerNum, targetNum,
                    antiwallhack_visible[viewerNum][targetNum] ? "visible held" : "hidden");
        }
    }
}

/** The commands of the anti-wallhack, called once on game start (antiwallhack_init). */
void antiwallhack_debugInit()
{
    Cmd_RemoveCommand("antiwallhack_status"); // the one of the DLL before a hot reload
    Cmd_AddCommand("antiwallhack_status", antiwallhack_cmdStatus);
    Cmd_RemoveCommand("antiwallhack_perf");
    Cmd_AddCommand("antiwallhack_perf", antiwallhack_cmdPerf);
}
