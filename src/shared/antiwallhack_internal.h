#ifndef ANTIWALLHACK_INTERNAL_H
#define ANTIWALLHACK_INTERNAL_H

// Parts of the anti-wallhack that use each other, only for antiwallhack*.cpp of src/shared:
//   antiwallhack.cpp            the visibility test: eyes and points of the players, the test of a pair, its state
//   antiwallhack_snapshot.cpp   what a client gets of a hidden player: the frozen copy in his snapshots (sv_antiWallhack)
//   antiwallhack_debug.cpp      sv_antiWallhack_debug: all pairs every server frame, the cost, the overlay of the listen
//                               server, the commands antiwallhack_status / antiwallhack_perf

#include <stdint.h>

#include "cod2_dvars.h"
#include "cod2_math.h"
#include "cod2_server.h"


#define ANTIWALLHACK_HOLD_TIME      200     // ms a target stays visible after the last ray that reached it

#define ANTIWALLHACK_EYES           2       // eye positions of the viewer: [0] now, [1] moved by his velocity
#define ANTIWALLHACK_WEAPON_POINTS  3       // points on the weapon of the target, the last one is the muzzle
#define ANTIWALLHACK_BOXES          3       // boxes of the body of the target: head, upper body, legs
#define ANTIWALLHACK_POSE_POINTS    (1 + ANTIWALLHACK_WEAPON_POINTS + ANTIWALLHACK_BOXES)  // eye of the target + weapon + boxes
#define ANTIWALLHACK_POINTS         (ANTIWALLHACK_POSE_POINTS * 2 - 1)                     // + all but the eye one frame ahead

// A ray as one number: eye of the viewer, point of the target, side of the point (0 = middle, 1 = left, 2 = right, 3 = top)
#define ANTIWALLHACK_SIDES                  4
#define ANTIWALLHACK_RAYS                   (ANTIWALLHACK_EYES * ANTIWALLHACK_POINTS * ANTIWALLHACK_SIDES)
#define ANTIWALLHACK_RAY(eye, point, side)  ((eye) * ANTIWALLHACK_POINTS * ANTIWALLHACK_SIDES + (point) * ANTIWALLHACK_SIDES + (side))
#define ANTIWALLHACK_RAY_EYE(ray)           ((ray) / (ANTIWALLHACK_POINTS * ANTIWALLHACK_SIDES))
#define ANTIWALLHACK_RAY_POINT(ray)         ((ray) % (ANTIWALLHACK_POINTS * ANTIWALLHACK_SIDES) / ANTIWALLHACK_SIDES)
#define ANTIWALLHACK_RAY_SIDE(ray)          ((ray) % ANTIWALLHACK_SIDES)

#define ANTIWALLHACK_MAX_CLUSTERS   16      // clusters of the map one player can be in, more = the map visibility is not asked

struct antiwallhackPlayer_t {
    bool valid;                                     // alive and playing this frame

    // As a viewer
    vec3_t eyes[ANTIWALLHACK_EYES];                 // [0] is the real eye
    int eyeClusters[ANTIWALLHACK_EYES];             // cluster of the map every eye is in, -1 = none (inside a wall)

    // As a target
    int weaponCount;                                // points [1 .. weaponCount] are the weapon, the last one is the muzzle
    int poseCount;                                  // points of this frame: [0] his eye, the weapon and the boxes
    int pointCount;                                 // all points: poseCount + the points one frame ahead of a moving player
    vec3_t points[ANTIWALLHACK_POINTS];
    vec3_t halves[ANTIWALLHACK_POINTS][3];          // the 3 half axes of the box around the point, in the world (zero = only a point)
    vec3_t boundsMins, boundsMaxs;                  // box around all his points and their boxes, + ANTIWALLHACK_BOUNDS_MARGIN
    int clusterCount;                               // clusters his points are in, -1 = too many
    int clusters[ANTIWALLHACK_MAX_CLUSTERS];

    // Did he move
    int changeFrame;                                // frame an eye or a point moved from its place below (and the places were set again)
    int changePointCount;
    vec3_t changeEyes[ANTIWALLHACK_EYES];
    vec3_t changePoints[ANTIWALLHACK_POINTS];
};

// How the test of a pair ended
enum antiwallhackResult_e {
    ANTIWALLHACK_RESULT_LAST_RAY,       // the ray that reached the target in the last test reached it again: 1 ray
    ANTIWALLHACK_RESULT_REAL_EYE,       // another ray from the real eye of the viewer reached it
    ANTIWALLHACK_RESULT_MOVED_EYE,      // only a ray from the moved eye reached it
    ANTIWALLHACK_RESULT_HELD,           // no ray reached it (all were traced), it is still visible for ANTIWALLHACK_HOLD_TIME
    ANTIWALLHACK_RESULT_HIDDEN,         // no ray reached it (all were traced)
    ANTIWALLHACK_RESULT_PVS,            // hidden without a ray: the map says the places can not see each other
    ANTIWALLHACK_RESULT_UNCHANGED,      // hidden without a ray: hidden in the last test and nobody moved
    ANTIWALLHACK_RESULT_TEAM,           // visible without a ray: the same team
    ANTIWALLHACK_RESULT_OCCLUDED,       // hidden: the whole box around the target is behind one brush
    ANTIWALLHACK_RESULT_COUNT
};


// ---------------------------------------------------------------------------
// antiwallhack.cpp
// ---------------------------------------------------------------------------

extern dvar_t* sv_antiWallhack_debug;

extern antiwallhackPlayer_t antiwallhack_players[MAX_CLIENTS];
extern int antiwallhack_frameNum;                               // server frame, counted from the game start
extern int antiwallhack_playerFrame[MAX_CLIENTS];               // server frame the eyes and the points of the player were made in

// State of a pair, [viewer][target]
extern int antiwallhack_pairFrame[MAX_CLIENTS][MAX_CLIENTS];    // server frame the pair was tested in
extern bool antiwallhack_visible[MAX_CLIENTS][MAX_CLIENTS];     // result of that test
extern bool antiwallhack_seen[MAX_CLIENTS][MAX_CLIENTS];        // a ray reached the target in it (not only held)
extern uint16_t antiwallhack_lastRay[MAX_CLIENTS][MAX_CLIENTS]; // ANTIWALLHACK_RAY that reached the target the last time

extern int antiwallhack_traces;                 // traces, counted from the game start
extern int antiwallhack_tracesSeeThrough;       // of them the ones that went on behind glass or foliage

bool antiwallhack_isRayBlocked(int viewerNum, int targetNum, int e, int p, int side);
void antiwallhack_updatePlayer(int clientNum);
bool antiwallhack_testPair(int viewerNum, int targetNum, antiwallhackResult_e* resultOut);


// ---------------------------------------------------------------------------
// antiwallhack_snapshot.cpp
// ---------------------------------------------------------------------------

void antiwallhack_snapshotReset();


// ---------------------------------------------------------------------------
// antiwallhack_debug.cpp
// ---------------------------------------------------------------------------

void antiwallhack_debugServerFrame();
void antiwallhack_debugCountSnapshot(int clientNum, bool hidden);
void antiwallhack_debugInit();

#endif
