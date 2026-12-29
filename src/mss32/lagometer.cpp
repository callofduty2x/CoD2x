#include "lagometer.h"

#include <x86intrin.h>

#include "shared.h"
#include "lagometer_internal.h"
#include "drawing.h"
#include "system_load.h"
#include "frame_limiter.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_net.h"
#include "../shared/cod2_cmd.h"

/*
 * Lagometer of CoD2 (cg_drawLagometer) - the one of Quake 3 (cg_draw.c), reimplemented, with two CoD2x changes:
 *  - the graph has a time axis (see "CoD2x graph" below) instead of one column per sample
 *  - the cause of a lag is written under the graph (see "CoD2x diagnosis" below)
 *
 * Data of the engine: two ring buffers of 128 samples (lagometer_t), filled by the cgame:
 *  - frame samples, one per rendered frame (CG_AddLagometerFrameInfo, inlined in CG_DrawActiveFrame at 004cfe10):
 *      cg.time - cg.latestSnapshotTime
 *    Negative = the frame is rendered between two snapshots (interpolation, the normal state),
 *    positive = the frame is newer than the newest snapshot and the cgame has to extrapolate (snapshots are late).
 *  - snapshot samples, one per snapshot number (CG_AddLagometerSnapshotInfo, called by CG_ProcessSnapshots for every
 *    snapshot it reads): snap->ping and snap->snapFlags, or -1 when the snapshot was dropped (CL_GetSnapshot failed).
 *
 * Vanilla drawing: a 48x48 box at (-55, -140) from the right bottom viewable edge of the 640x480 screen, with the
 * "lagometer" material as the background. The newest sample is at the right edge, every sample is one unit wide, so the
 * last 48 of the 128 samples are visible. Every bar is one R_AddCmdDrawStretchPic of the white material:
 *  - upper third (16 units, base line at y -124), frame samples, 300 ms = full height:
 *      yellow bar up   = extrapolated frame
 *      blue bar down   = interpolated frame
 *  - lower two thirds (24 units, base line at the bottom, y -92), snapshot samples, 900 ms = full height:
 *      green bar       = ping of the snapshot
 *      yellow bar      = ping of a snapshot delayed by the rate limit (SNAPFLAG_RATE_DELAYED)
 *      red full bar    = dropped snapshot
 *  - "snc" when the prediction is off (cg_nopredict or g_synchronousClients)
 * Nothing is drawn on a local server (cgs.localServer). CG_DrawDisconnect is always called at the end, like in Quake 3.
 *
 * CoD2x graph: one column per sample does not work any more - with 250 FPS the 48 frame columns are 0.2 s while the 48
 * snapshot columns are 1.6 - 2.4 s, so a yellow spike is never above the snapshot that caused it. Both rows now share
 * one time axis: a column is LAGOMETER_SLICE_MS of real time and one real pixel (two from 4K) wide, the newest is at
 * the right edge. The box, the colors and the scales are the vanilla ones.
 *  - frame row: the worst frame of the slice - the highest extrapolation, otherwise the deepest interpolation.
 *    A hole = a frame that took too long.
 *  - snapshot row: the ping of the snapshot received in the slice, kept until the next one when that comes in time.
 *    Red = the time a lost snapshot was missing, a hole = no snapshot came (late, or not sent by the server).
 *
 * CoD2x diagnosis: own measuring, every snapshot is compared with the previous one by three clocks - the sequence
 * number of the server message, the server time and the real time it was received:
 *      sequence gap                            -> the packet was lost on the way       "Network: packet loss"
 *      no gap, the server time jumped          -> the server did not send a snapshot   "Server: lag" / "Settings: rate 5000 is low" / "Server: rate limit"
 *      server time ok, received late           -> the packet was delayed on the way    "Network: jitter"
 *      received in time, the ping jumped       -> our packets are late / lost          "Network: upload lag"
 *      nothing received                        ->                                      "Connection: no data"
 *      frame much longer than the others       -> the computer of the player           "PC: FPS drop"
 * Packets are read once per frame, so the real time of a snapshot is known only with the precision of the frame
 * time - every threshold adds the time of the last frame, a slow frame is never reported as a network problem.
 * A cause stays under the graph LAGOMETER_CAUSE_HOLD_MS after it was seen for the last time.
 *
 * CoD2x cause of a FPS drop: the time of every frame of the main thread is split into three parts:
 *      graphics    - time inside R_EndFrame: the main thread waits there for the render thread (r_smp_backend) or draws
 *                    and presents the frame itself, so it is the time the graphics card / its driver needed
 *                    (or the render thread was pushed away by another program)
 *      not running - time the thread was not on a processor (frame time - processor time of the thread, without the
 *                    graphics part). The frame limit of the game is a busy loop, so normally this is 0: the thread was
 *                    pushed away by another program or it waited in Windows (disk, driver).
 *      FPS limit   - time the game waited for the next frame in the limiter loop of Com_Frame (frame_limiter.cpp). The loop
 *                    is busy, so without this part the wait would look like processor work of the game.
 *      game        - the rest, processor time of the game itself
 * The biggest part is written after the cause: "PC: FPS drop 80 ms (chrome)". For "not running" and "graphics" the
 * other program that was using the processor / the graphics card at that time is named, see system_load.cpp and
 * lagometer_resolveDrop. Windows does not tell who took the processor, so a program is named only when it used enough
 * processor time to explain it. The console command "lagometer" records every frame and writes a report, see
 * lagometer_record.cpp.
 */

#define MAX_LAGOMETER_PING      900
#define MAX_LAGOMETER_RANGE     300

#define LAGOMETER_SLICE_MS          25      // real time of one column of the graph
#define LAGOMETER_SLICES            256     // slices kept (power of 2), 6.4 s
#define LAGOMETER_FILL_MS           100     // frame row: a longer frame is a hole in the graph
#define LAGOMETER_HISTORY           32      // snapshots the usual interval and ping are computed from
#define LAGOMETER_LOSS_HISTORY      128     // snapshots the loss is computed from (a short history jumps too much)

#define LAGOMETER_WARMUP_MS         3000    // nothing is reported after the game becomes active (loading)
#define LAGOMETER_CAUSE_HOLD_MS     3000    // a cause stays visible this long after it was seen for the last time
#define LAGOMETER_CAUSE_FADE_MS     500     // fade out at the end of the hold time
#define LAGOMETER_CAUSE_SEEN        8       // times a cause was seen that are kept (more than the highest minCount)
#define LAGOMETER_RATE_MAX          25000   // highest rate of the game
#define LAGOMETER_CAUSE_LINES       2      // causes written at once, a third line would be over the grenades of the HUD
#define LAGOMETER_FPS_DROP_MS       20      // frame of at least this time and LAGOMETER_FPS_DROP_RATIO times the average
#define LAGOMETER_FPS_DROP_RATIO    3
#define LAGOMETER_FPS_LOW_MS        40      // average frame time of less than 25 FPS
#define LAGOMETER_JITTER_MS         25      // snapshot received this later than its server time says
#define LAGOMETER_UPLOAD_MS         30      // ping this higher than usual (plus the time between two of our packets)
#define LAGOMETER_UPLOAD_QUIET_MS   500     // the ping is not judged this long after a lost / skipped / late snapshot
#define LAGOMETER_TIMEOUT_MS        250     // no snapshot for this long (at least 4 snapshot intervals)
#define LAGOMETER_FPS_PART_PERCENT  50      // part of the lost time that is named as the cause of a FPS drop
#define LAGOMETER_FPS_GPU_PERCENT   20      // graphics card load of another program that is worth naming
#define LAGOMETER_FPS_HARD_FAULTS   16      // pages read from the disk that explain a drop
#define LAGOMETER_FPS_LOAD_MS       2000    // the load of the computer at a drop is waited for this long
#define LAGOMETER_DROPS             16      // FPS drops kept

enum {
    LAGOMETER_SNAP_NONE,            // no snapshot in the slice
    LAGOMETER_SNAP_OK,
    LAGOMETER_SNAP_RATE_DELAYED,
    LAGOMETER_SNAP_DROPPED,
};

// One column of the graph
typedef struct {
    int number;                     // time / LAGOMETER_SLICE_MS the slice holds, anything else = empty
    int frameValid;
    int frame;                      // frame sample, see lagometer_addFrame
    int snapState;                  // LAGOMETER_SNAP_*
    int ping;
} lagometer_slice_t;

enum {
    LAGOMETER_CAUSE_FPS,
    LAGOMETER_CAUSE_TIMEOUT,
    LAGOMETER_CAUSE_LOSS,
    LAGOMETER_CAUSE_SERVER,
    LAGOMETER_CAUSE_JITTER,
    LAGOMETER_CAUSE_UPLOAD,
    LAGOMETER_CAUSE_RATE,           // the rate of the player delays the snapshots
    LAGOMETER_CAUSE_RATE_SERVER,    // the one of the server (sv_maxRate) does
    LAGOMETER_CAUSE_COUNT
};

// What a slow frame was waiting for
enum {
    LAGOMETER_FPS_UNKNOWN,          // the time of the frame could not be split
    LAGOMETER_FPS_GAME,             // processor time of the game itself
    LAGOMETER_FPS_GRAPHICS,         // graphics card / driver (name: other program using the graphics card, may be empty)
    LAGOMETER_FPS_SYSTEM,           // the game was not running and no program explains it
    LAGOMETER_FPS_PROGRAM,          // name: the program that was using all processors at that time
    LAGOMETER_FPS_DISK,             // the game was not running, it was reading from the disk (swapped out memory)
};

// One FPS drop
typedef struct {
    int time;                       // lagometer_milliseconds(), 0 = empty
    bool low;                       // low FPS all the time (averages), not one long frame
    int msec;                       // time of the frame
    int lostMsec;                   // time the frame was longer than usual (low: msec)
    int graphicsMsec;               // parts of lostMsec
    int waitMsec;
    int kind;                       // LAGOMETER_FPS_*
    char name[SYSTEM_LOAD_NAME];
    int requestId;                  // load of the computer asked for (system_load_request), 0 = not waiting for it
    bool loadValid;
    system_load_t load;
    float usualOthers;              // processor time of the other programs per ms before the drop, < 0 = not known
    float usualCpu;                 // the same of the program with the most of it
    int othersMsec;                 // processor time of the other programs in the time of the frame (estimate)
    int cpuMsec;                    // the same of load.cpuName
} lagometer_drop_t;

typedef struct {
    const char* text;               // printf format with the value
    vec4_t color;                   // color of the category
    int minCount;                   // it is written when it was seen this many times in LAGOMETER_CAUSE_HOLD_MS,
    int severe;                     // or once with a value of at least this (0 = never by the value)
    int time;                       // lagometer_milliseconds() it was written for the last time
    int value;                      // highest value of the hold time
    int active;
    int valueTime;                  // time the value was taken
    int seen[LAGOMETER_CAUSE_SEEN]; // times it was seen for the last times, a ring
    int seenCount;
} lagometer_cause_t;

// Categories: PC orange, network red, server violet, settings yellow.
// One short lag is not felt by the player: a cause is written when it repeats or is big.
static lagometer_cause_t lagometer_causes[LAGOMETER_CAUSE_COUNT] = {
    { "PC: FPS drop %i ms",             { 1.0f, 0.6f, 0.2f, 1.0f }, 2, 50,  0, 0, 0, 0, { 0 }, 0 },
    { "Connection: no data %i ms",      { 1.0f, 0.3f, 0.3f, 1.0f }, 1, 0,   0, 0, 0, 0, { 0 }, 0 },
    { "Network: packet loss %i%%",      { 1.0f, 0.3f, 0.3f, 1.0f }, 2, 0,   0, 0, 0, 0, { 0 }, 0 },
    { "Server: lag %i ms",              { 0.8f, 0.5f, 1.0f, 1.0f }, 2, 100, 0, 0, 0, 0, { 0 }, 0 },
    { "Network: jitter %i ms",          { 1.0f, 0.3f, 0.3f, 1.0f }, 3, 100, 0, 0, 0, 0, { 0 }, 0 },
    { "Network: upload lag %i ms",      { 1.0f, 0.3f, 0.3f, 1.0f }, 3, 100, 0, 0, 0, 0, { 0 }, 0 },
    { "Settings: rate %i is low",       { 1.0f, 1.0f, 0.3f, 1.0f }, 6, 0,   0, 0, 0, 0, { 0 }, 0 },
    { "Server: rate limit",             { 0.8f, 0.5f, 1.0f, 1.0f }, 6, 0,   0, 0, 0, 0, { 0 }, 0 },
};

dvar_t* cg_drawLagometerInfo = NULL;

static lagometer_slice_t lagometer_slices[LAGOMETER_SLICES];

static int lagometer_activeTime;        // time the game became active, 0 = not active
static int lagometer_frameTime;         // time of the last lagometer_frame
static int lagometer_frameMsec;         // real time the last frame took
static int lagometer_frameState = -1;   // clientState of the last lagometer_frame
static float lagometer_frameMsecAverage;
static int lagometer_frameCount;        // lagometer.frameCount of the last frame sample taken
static int lagometer_frameSlice;        // slice of the last frame sample, 0 = none
static int lagometer_frameSample;

// Split of the frame time, see "CoD2x cause of a FPS drop"
static double lagometer_cyclesPerMsec;          // processor cycles per ms, 0 = not known yet
static long long lagometer_frameUsec;           // time of the last lagometer_frame
static ULONG64 lagometer_frameCycles;           // processor cycles of the main thread at that time, 0 = not known
static long long lagometer_renderStartUsec;     // inside R_EndFrame
static ULONG64 lagometer_renderStartCycles;
static long long lagometer_renderUsec;          // time inside R_EndFrame since the last lagometer_frame
static ULONG64 lagometer_renderCycles;
static float lagometer_graphicsMsecAverage;
static float lagometer_waitMsecAverage;
static float lagometer_limiterMsecAverage;

static lagometer_drop_t lagometer_drops[LAGOMETER_DROPS];
static int lagometer_dropCount;
static lagometer_drop_t* lagometer_dropShown;   // drop the text of LAGOMETER_CAUSE_FPS is about
static int lagometer_dropLowTime;               // time of the last drop made for low FPS

// Last snapshot
static int lagometer_snapValid;
static int lagometer_snapTime;          // real time it was received
static int lagometer_snapMessageNum;
static int lagometer_snapServerTime;
static int lagometer_snapSlice;
static int lagometer_snapState;
static int lagometer_snapPing;
static int lagometer_snapDisturbedTime; // time of the last lost / skipped / late snapshot

// History of the last LAGOMETER_HISTORY snapshots
static int lagometer_historyCount;
static int lagometer_historyInterval[LAGOMETER_HISTORY];    // server time since the previous snapshot, 0 = not usable
static int lagometer_historyPing[LAGOMETER_HISTORY];        // 0 = not usable
static int lagometer_historyLost[LAGOMETER_LOSS_HISTORY];   // server messages lost before the snapshot


// Real time in microseconds, independent of the time of the engine (timescale, frame time limits)
static long long lagometer_microseconds()
{
    static bool started = false;
    static long long start;

    if (!started) {
        started = true;
        start = qpc_getTicks() - qpc_getFrequency();   // starts at 1 s, 0 means "never"
    }
    return qpc_ticksToUsec(qpc_getTicks() - start);
}

// Real time in ms
static int lagometer_milliseconds()
{
    return (int)(lagometer_microseconds() / 1000);
}

/** Processor cycles the thread has run, 0 = not known. They are counted in ticks of the time stamp counter. */
ULONG64 lagometer_getThreadCycles(HANDLE thread)
{
    typedef BOOL (WINAPI *QueryThreadCycleTime_t)(HANDLE thread, PULONG64 cycles);
    static QueryThreadCycleTime_t queryThreadCycleTime;
    static bool loaded;
    ULONG64 cycles = 0;

    // Available since Windows Vista
    if (!loaded) {
        loaded = true;
        queryThreadCycleTime = (QueryThreadCycleTime_t)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "QueryThreadCycleTime");
    }
    if (!queryThreadCycleTime || !queryThreadCycleTime(thread, &cycles)) {
        return 0;
    }
    return cycles;
}

// Measures how many ticks of the time stamp counter one ms has: roughly after 0.2 s, exactly after 5 s
static void lagometer_calibrateCycles(long long nowUsec)
{
    static long long startUsec;
    static ULONG64 startTicks;
    static int step;

    if (!startUsec) {
        startUsec = nowUsec;
        startTicks = __rdtsc();
        return;
    }
    long long elapsed = nowUsec - startUsec;
    if ((step == 0 && elapsed > 200000) || (step == 1 && elapsed > 5000000)) {
        lagometer_cyclesPerMsec = (double)(__rdtsc() - startTicks) * 1000.0 / (double)elapsed;
        step++;
    }
}

/** Ticks of the time stamp counter per ms (unit of QueryThreadCycleTime), 0 = not known yet. */
double lagometer_getCyclesPerMsec()
{
    return lagometer_cyclesPerMsec;
}

static void lagometer_reset()
{
    memset(lagometer_slices, 0, sizeof(lagometer_slices));
    for (int i = 0; i < LAGOMETER_CAUSE_COUNT; i++) {
        lagometer_causes[i].active = 0;
        lagometer_causes[i].seenCount = 0;
    }
    lagometer_activeTime = 0;
    lagometer_frameMsecAverage = 0;
    lagometer_graphicsMsecAverage = 0;
    lagometer_waitMsecAverage = 0;
    lagometer_limiterMsecAverage = 0;
    lagometer_dropShown = NULL;
    lagometer_frameSlice = 0;
    lagometer_snapValid = 0;
    lagometer_historyCount = 0;
}

// Slice of the graph for time / LAGOMETER_SLICE_MS, emptied when it still holds an old time
static lagometer_slice_t* lagometer_getSlice(int number)
{
    lagometer_slice_t* slice = &lagometer_slices[number & (LAGOMETER_SLICES - 1)];

    if (slice->number != number) {
        memset(slice, 0, sizeof(*slice));
        slice->number = number;
    }
    return slice;
}

// The game is running long enough and it is not a demo (the snapshots of a demo come from a file)
static bool lagometer_canDiagnose(int now)
{
    return lagometer_activeTime && now - lagometer_activeTime >= LAGOMETER_WARMUP_MS && !demo_isPlaying;
}

// The cause was seen right now. When it repeats or is big (minCount, severe) it is shown under the graph for
// LAGOMETER_CAUSE_HOLD_MS. Returns true when the value is the one that is shown (the highest of the hold time).
static bool lagometer_report(int index, int value, int now)
{
    lagometer_cause_t* cause = &lagometer_causes[index];

    cause->seen[cause->seenCount++ % LAGOMETER_CAUSE_SEEN] = now;
    int count = 0;
    for (int i = 0; i < LAGOMETER_CAUSE_SEEN && i < cause->seenCount; i++) {
        if (now - cause->seen[i] < LAGOMETER_CAUSE_HOLD_MS)
            count++;
    }
    if (count < cause->minCount && !(cause->severe && value >= cause->severe))
        return false;

    // A value is kept for the hold time, then the current one is taken - a cause that is seen all the time would
    // otherwise show its highest value for ever. An old cause that was never drawn (lagometer off) counts as not active.
    bool shown = !cause->active || now - cause->time >= LAGOMETER_CAUSE_HOLD_MS || value > cause->value ||
                 now - cause->valueTime >= LAGOMETER_CAUSE_HOLD_MS;

    if (shown) {
        cause->value = value;
        cause->valueTime = now;
    }
    cause->active = 1;
    cause->time = now;
    return shown;
}

// The load of the computer at the time of the drop is known: names the program that explains it
static void lagometer_resolveDrop(lagometer_drop_t* drop, const system_load_t* load)
{
    drop->load = *load;
    drop->loadValid = true;
    drop->requestId = 0;

    // The graphics card is used by another program too
    if (drop->kind == LAGOMETER_FPS_GRAPHICS && load->gpuName[0] && load->gpuPercent >= LAGOMETER_FPS_GPU_PERCENT) {
        snprintf(drop->name, sizeof(drop->name), "%s", load->gpuName);
        return;
    }

    // Another program takes the time only when all processors the game may run on are busy. Then the main thread is
    // pushed away (not running), or it runs slower because it shares a processor core (game), or the render thread is
    // pushed away and the main thread waits for it (graphics). So whatever the part is: the other programs must have
    // kept most of the other processors busy (60 %) for the lost time, and one program did a big part of it (40 %).
    float lost = (float)drop->lostMsec;
    float others = (float)load->othersMsec;
    float cpu = (float)load->cpuMsec;

    if (drop->low) {
        lost = lost * load->windowMsec / drop->msec;
    } else if (load->windowMsec > drop->msec) {
        // The window starts at the last regular snapshot, up to SYSTEM_LOAD_PERIOD_MS before the frame, so a program that
        // just runs all the time (a browser with a video) would be named for a short drop it did not cause. The time
        // of the frame itself is not known, it is the higher one of two estimates:
        //  - the share of the frame in the window (right for a program that runs all the time)
        //  - what is over the usual use in the rest of the window (right for a program that started to work at the drop)
        float outside = (float)(load->windowMsec - drop->msec);
        float share = (float)drop->msec / load->windowMsec;
        float most = (float)drop->msec * load->cores;
        float othersOver = 0, cpuOver = 0;

        if (drop->usualOthers >= 0) {
            othersOver = others - drop->usualOthers * outside;
            cpuOver = cpu - drop->usualCpu * outside;   // usual use of the top program then: no other one used more
            if (othersOver > most) othersOver = most;
            if (cpuOver > othersOver) cpuOver = othersOver;
        }
        others = others * share > othersOver ? others * share : othersOver;
        cpu = cpu * share > cpuOver ? cpu * share : cpuOver;
    }
    drop->othersMsec = (int)others;
    drop->cpuMsec = (int)cpu;

    if (load->cpuName[0] && cpu > 0 && others >= lost * 0.6f * (load->cores - 1) && cpu >= lost * 0.5f &&
        cpu * 100 >= others * 40) {
        drop->kind = LAGOMETER_FPS_PROGRAM;
        snprintf(drop->name, sizeof(drop->name), "%s", load->cpuName);
    } else if (drop->kind == LAGOMETER_FPS_SYSTEM && load->selfHardFaults >= LAGOMETER_FPS_HARD_FAULTS) {
        drop->kind = LAGOMETER_FPS_DISK;
    }
}

// A FPS drop that is shown under the graph: finds the biggest part of the lost time.
// graphicsMsec, waitMsec: parts of lostMsec (waitMsec < 0 = not known).
static void lagometer_addDrop(bool low, int msec, float lostMsec, float graphicsMsec, float waitMsec, int now)
{
    lagometer_drop_t* drop = &lagometer_drops[lagometer_dropCount++ % LAGOMETER_DROPS];
    system_load_t load;

    memset(drop, 0, sizeof(*drop));
    drop->time = now;
    drop->low = low;
    drop->msec = msec > 0 ? msec : 1;
    drop->lostMsec = (int)lostMsec;
    drop->graphicsMsec = graphicsMsec > 0 ? (int)graphicsMsec : 0;
    drop->waitMsec = waitMsec > 0 ? (int)waitMsec : 0;
    lagometer_dropShown = drop;

    if (waitMsec < 0) {
        drop->kind = LAGOMETER_FPS_UNKNOWN;
        return;
    }
    if (waitMsec * 100 >= lostMsec * LAGOMETER_FPS_PART_PERCENT) {
        drop->kind = LAGOMETER_FPS_SYSTEM;
    } else if (graphicsMsec * 100 >= lostMsec * LAGOMETER_FPS_PART_PERCENT) {
        drop->kind = LAGOMETER_FPS_GRAPHICS;
    } else {
        drop->kind = LAGOMETER_FPS_GAME;
    }

    // Low FPS all the time: the regular load of the last second. One long frame: the load of the time of the frame.
    if (low) {
        if (system_load_get(0, &load)) {
            lagometer_resolveDrop(drop, &load);
        }
    } else {
        drop->usualOthers = -1;
        if (system_load_get(0, &load) && load.windowMsec > 0) {
            drop->usualOthers = (float)load.othersMsec / load.windowMsec;
            drop->usualCpu = (float)load.cpuMsec / load.windowMsec;
        }
        drop->requestId = system_load_request(msec + 50);
    }
}

// Gets the load of the computer for the drops waiting for it
static void lagometer_updateDrops(int now)
{
    system_load_t load;

    for (int i = 0; i < LAGOMETER_DROPS; i++) {
        lagometer_drop_t* drop = &lagometer_drops[i];
        if (!drop->requestId) {
            continue;
        }
        if (system_load_get(drop->requestId, &load)) {
            lagometer_resolveDrop(drop, &load);
        } else if (now - drop->time > LAGOMETER_FPS_LOAD_MS) {
            drop->requestId = 0;    // a newer drop asked meanwhile
        }
    }
}

// Short name of the cause of the drop for the text under the graph, NULL = not known (yet)
static const char* lagometer_getDropText(const lagometer_drop_t* drop)
{
    if (drop->requestId) {
        return NULL;    // waiting for the load of the computer, it may name a program
    }
    switch (drop->kind) {
        case LAGOMETER_FPS_GAME:        return "game";
        case LAGOMETER_FPS_GRAPHICS:    return drop->name[0] ? va("graphics: %s", drop->name) : "graphics";
        case LAGOMETER_FPS_SYSTEM:      return "system";
        case LAGOMETER_FPS_PROGRAM:     return drop->name;
        case LAGOMETER_FPS_DISK:        return "disk";
        default:                        return NULL;
    }
}

// Frame sample of the engine (cg.time - cg.latestSnapshotTime) into the graph: an extrapolated frame wins,
// otherwise the deepest interpolation of the slice
static void lagometer_addFrame(int sample, int now)
{
    int number = now / LAGOMETER_SLICE_MS;
    lagometer_slice_t* slice;

    // Slices without a frame continue with the last frame, a long frame leaves a hole
    if (lagometer_frameSlice && lagometer_frameMsec <= LAGOMETER_FILL_MS && number - lagometer_frameSlice < LAGOMETER_SLICES) {
        for (int i = lagometer_frameSlice + 1; i < number; i++) {
            slice = lagometer_getSlice(i);
            slice->frameValid = 1;
            slice->frame = lagometer_frameSample;
        }
    }

    slice = lagometer_getSlice(number);
    if (!slice->frameValid) {
        slice->frame = sample;
    } else if (sample > 0 || slice->frame > 0) {
        if (sample > slice->frame) slice->frame = sample;
    } else {
        if (sample < slice->frame) slice->frame = sample;
    }
    slice->frameValid = 1;

    lagometer_frameSlice = number;
    lagometer_frameSample = sample;
}

// Snapshot into the graph. fill: the time since the previous snapshot continues with it (this one came in time),
// lost: that time is red
static void lagometer_addSnapshot(int state, int ping, int now, bool fill, bool lost)
{
    int number = now / LAGOMETER_SLICE_MS;
    lagometer_slice_t* slice;

    if (lagometer_snapValid && (fill || lost) && number - lagometer_snapSlice < LAGOMETER_SLICES) {
        for (int i = lagometer_snapSlice + 1; i < number; i++) {
            slice = lagometer_getSlice(i);
            slice->snapState = lost ? LAGOMETER_SNAP_DROPPED : lagometer_snapState;
            slice->ping = lagometer_snapPing;
        }
    }

    slice = lagometer_getSlice(number);
    if (state > slice->snapState) slice->snapState = state;
    if (ping > slice->ping) slice->ping = ping;

    lagometer_snapSlice = number;
    lagometer_snapState = state;
    lagometer_snapPing = ping;
}

// Number of snapshots in the history
static int lagometer_getHistorySize()
{
    return lagometer_historyCount < LAGOMETER_HISTORY ? lagometer_historyCount : LAGOMETER_HISTORY;
}

// Usual time between two snapshots: the most common interval of the history (33, 33, 34 is one interval),
// 0 = not known yet. A snapshot the server skips now and then does not change it.
static int lagometer_getSnapshotInterval()
{
    int count = lagometer_getHistorySize();
    int best = 0, bestMatches = 0, usable = 0;

    for (int i = 0; i < count; i++) {
        int matches = 0;
        if (lagometer_historyInterval[i] <= 0) {
            continue;
        }
        usable++;
        for (int j = 0; j < count; j++) {
            if (abs(lagometer_historyInterval[j] - lagometer_historyInterval[i]) <= 2) matches++;
        }
        if (matches > bestMatches || (matches == bestMatches && lagometer_historyInterval[i] < best)) {
            bestMatches = matches;
            best = lagometer_historyInterval[i];
        }
    }
    return usable >= 8 ? best : 0;
}

// Usual ping: the median of the history, 0 = not known yet
static int lagometer_getPing()
{
    int count = lagometer_getHistorySize();
    int sorted[LAGOMETER_HISTORY];
    int usable = 0;

    for (int i = 0; i < count; i++) {
        int ping = lagometer_historyPing[i];
        int j;
        if (ping <= 0) {
            continue;
        }
        for (j = usable++; j > 0 && sorted[j - 1] > ping; j--) {
            sorted[j] = sorted[j - 1];
        }
        sorted[j] = ping;
    }
    return usable >= 8 ? sorted[usable / 2] : 0;
}

// Lost server messages of the history in percent
static int lagometer_getLoss()
{
    int count = lagometer_historyCount < LAGOMETER_LOSS_HISTORY ? lagometer_historyCount : LAGOMETER_LOSS_HISTORY;
    int lost = 0;

    for (int i = 0; i < count; i++) {
        lost += lagometer_historyLost[i];
    }
    return count ? (lost * 100 + (lost + count) / 2) / (lost + count) : 0;
}

// Called after every snapshot the client parsed. Compares it with the previous one, see the top of the file.
static void lagometer_snapshot()
{
    if (clientState != CLIENT_STATE_ACTIVE) {
        return;
    }
    // The snapshot was not valid (delta from a snapshot we do not have). The next valid one shows it as lost.
    if (lagometer_snapValid && cl_snap_messageNum == lagometer_snapMessageNum) {
        return;
    }

    int now = lagometer_milliseconds();
    int state = (cl_snap_snapFlags & SNAPFLAG_RATE_DELAYED) ? LAGOMETER_SNAP_RATE_DELAYED : LAGOMETER_SNAP_OK;
    int ping = cl_snap_ping;

    int lost = cl_snap_messageNum - lagometer_snapMessageNum - 1;
    int serverMsec = cl_snap_serverTime - lagometer_snapServerTime;
    int realMsec = now - lagometer_snapTime;

    // First snapshot, or the server time / the sequence started again (new map, reconnect)
    if (!lagometer_snapValid || lost < 0 || lost > 1000 || serverMsec <= 0 || serverMsec > 10000) {
        lagometer_historyCount = 0;
        lagometer_addSnapshot(state, ping, now, false, false);
    } else {
        int interval = lagometer_getSnapshotInterval();
        int usualPing = lagometer_getPing();
        int late = realMsec - serverMsec;                   // received later than the server time says
        // Precision of the real time, see the top of the file: the last frame, or this one when it already takes
        // longer (packets are read at the start of the frame and again while it waits for the frame limit)
        int tolerance = lagometer_frameMsec > now - lagometer_frameTime ? lagometer_frameMsec : now - lagometer_frameTime;
        bool skipped = lost == 0 && interval && serverMsec * 10 >= interval * 18;   // the server did not send a snapshot
        bool inTime = late <= LAGOMETER_JITTER_MS + tolerance;

        lagometer_historyLost[lagometer_historyCount % LAGOMETER_LOSS_HISTORY] = lost;
        int index = lagometer_historyCount++ % LAGOMETER_HISTORY;
        lagometer_historyInterval[index] = (lost == 0 && state == LAGOMETER_SNAP_OK) ? serverMsec : 0;
        lagometer_historyPing[index] = (ping > 0 && ping < 999) ? ping : 0;

        lagometer_addSnapshot(state, ping, now, lost == 0 && !skipped && inTime, lost > 0);

        if (lagometer_canDiagnose(now)) {
            if (lost > 0) {
                int loss = lagometer_getLoss();
                // The percent is already an average over time: show the current one, not the highest of the hold time
                lagometer_causes[LAGOMETER_CAUSE_LOSS].value = 0;
                lagometer_report(LAGOMETER_CAUSE_LOSS, loss > 0 ? loss : 1, now);
            } else if (state == LAGOMETER_SNAP_RATE_DELAYED) {
                // The lower of the rate of the player and sv_maxRate of the server: with the highest rate it is the server
                int rate = Dvar_GetInt("rate");
                lagometer_report(rate < LAGOMETER_RATE_MAX ? LAGOMETER_CAUSE_RATE : LAGOMETER_CAUSE_RATE_SERVER, rate, now);
            } else if (skipped) {
                lagometer_report(LAGOMETER_CAUSE_SERVER, serverMsec - interval, now);
            }

            if (!inTime) {
                lagometer_report(LAGOMETER_CAUSE_JITTER, late, now);
            }
            if (lost > 0 || skipped || !inTime) {
                lagometer_snapDisturbedTime = now;
            }
            // The ping is the time since the newest command the server got was sent. The snapshots come in time, so a
            // higher ping means our packets came late or not at all. When following a player it is not our ping.
            // After a server lag the ping of the next snapshots is high too, so it is judged only when all is quiet.
            else if (now - lagometer_snapDisturbedTime > LAGOMETER_UPLOAD_QUIET_MS && usualPing && ping > 0 && ping < 999 &&
                     cl_snap_ps.clientNum == cg.clientNum) {
                int maxPackets = Dvar_GetInt("cl_maxpackets");
                int packetMsec = maxPackets > 0 ? 1000 / maxPackets : 33;

                if (ping - usualPing > LAGOMETER_UPLOAD_MS + packetMsec + tolerance) {
                    lagometer_report(LAGOMETER_CAUSE_UPLOAD, ping - usualPing, now);
                }
            }
        }
    }

    lagometer_snapValid = 1;
    lagometer_snapTime = now;
    lagometer_snapMessageNum = cl_snap_messageNum;
    lagometer_snapServerTime = cl_snap_serverTime;
}

// Height of a bar in whole pixels, at least one: a ping of 10 - 30 ms is 0.6 - 1.8 pixels in Full HD and a bar that does
// not cover the center of a pixel is not drawn at all, so the row had holes with a good ping
static float lagometer_getBarPixels(float height)
{
    float pixels = (float)(int)(height + 0.5f);
    return pixels < 1 ? 1 : pixels;
}

// Draws both rows of the graph on the time axis, in real pixels. The scales and the colors are the vanilla ones.
static void lagometer_drawGraph(float ax, float ay, float aw, float ah)
{
    float x = ax, y = ay, w = aw, h = ah;
    CalcScreenPlacement(&x, &y, &w, &h, HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_BOTTOM);

    // A column is one pixel, two from 4K: the graph is 2.7 s long in Full HD (1.2 s in 640x480, 3.6 s in 1440p)
    int columnWidth = (int)(w / 96);
    if (columnWidth < 1) columnWidth = 1;
    int columns = (int)(w / columnWidth);
    if (columns > LAGOMETER_SLICES - 1) columns = LAGOMETER_SLICES - 1;

    int right = (int)(x + w + 0.5f);
    int number = lagometer_milliseconds() / LAGOMETER_SLICE_MS;

    float frameRange = h / 3;
    float frameMid = (float)(int)(y + frameRange + 0.5f);
    float frameScale = frameRange / MAX_LAGOMETER_RANGE;
    float pingRange = h / 2;
    float pingScale = pingRange / MAX_LAGOMETER_PING;
    float bottom = (float)(int)(y + h + 0.5f);

    for (int a = 0; a < columns; a++) {
        lagometer_slice_t* slice = &lagometer_slices[(number - a) & (LAGOMETER_SLICES - 1)];
        float cx = (float)(right - (a + 1) * columnWidth);
        float v;

        if (slice->number != number - a) {
            continue;
        }

        // frame interpolate / extrapolate graph
        if (slice->frameValid) {
            v = slice->frame * frameScale;
            if (v > 0) {
                if (v > frameRange) v = frameRange;
                v = lagometer_getBarPixels(v);
                R_AddCmdDrawStretchPic(cx, frameMid - v, columnWidth, v, 0, 0, 0, 0, colorYellow, cgs.media.whiteMaterial);
            } else if (v < 0) {
                v = -v;
                if (v > frameRange) v = frameRange;
                v = lagometer_getBarPixels(v);
                R_AddCmdDrawStretchPic(cx, frameMid, columnWidth, v, 0, 0, 0, 0, colorBlue, cgs.media.whiteMaterial);
            }
        }

        // snapshot latency / drop graph
        if (slice->snapState == LAGOMETER_SNAP_DROPPED) {
            R_AddCmdDrawStretchPic(cx, y + h - pingRange, columnWidth, pingRange, 0, 0, 0, 0, colorRed, cgs.media.whiteMaterial);
        } else if (slice->snapState != LAGOMETER_SNAP_NONE && slice->ping > 0) {
            v = slice->ping * pingScale;
            if (v > pingRange) v = pingRange;
            v = lagometer_getBarPixels(v);
            R_AddCmdDrawStretchPic(cx, bottom - v, columnWidth, v, 0, 0, 0, 0,
                slice->snapState == LAGOMETER_SNAP_RATE_DELAYED ? colorYellow : colorGreen, cgs.media.whiteMaterial);
        }
    }
}

// Writes the causes of the lags under the graph, right aligned to it - the first LAGOMETER_CAUSE_LINES in the order of
// the LAGOMETER_CAUSE_* enum
static void lagometer_drawCauses(float ax, float ay, float aw, float ah)
{
    const float scale = 0.2f;
    int now = lagometer_milliseconds();
    float lineHeight = UI_TextHeight(fontNormal, scale) + 1;
    float y = ay + ah + 1;
    int lines = 0;

    if (!cg_drawLagometerInfo->value.boolean) {
        return;
    }

    for (int i = 0; i < LAGOMETER_CAUSE_COUNT; i++) {
        lagometer_cause_t* cause = &lagometer_causes[i];
        int left = LAGOMETER_CAUSE_HOLD_MS - (now - cause->time);

        if (!cause->active) {
            continue;
        }
        if (left <= 0) {
            cause->active = 0;
            continue;
        }
        if (lines++ >= LAGOMETER_CAUSE_LINES) {
            continue;
        }

        vec4_t color;
        Vector4Copy(cause->color, color);
        if (left < LAGOMETER_CAUSE_FADE_MS) {
            color[3] = (float)left / LAGOMETER_CAUSE_FADE_MS;
        }

        char text[128];
        snprintf(text, sizeof(text), cause->text, cause->value);
        if (i == LAGOMETER_CAUSE_FPS && lagometer_dropShown) {
            const char* dropText = lagometer_getDropText(lagometer_dropShown);
            if (dropText) {
                size_t length = strlen(text);
                snprintf(text + length, sizeof(text) - length, " (%s)", dropText);
            }
        }
        y += lineHeight;
        UI_DrawText(text, INT_MAX, fontNormal, ax + aw - UI_TextWidth(text, 0, fontNormal, scale), y,
            HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_BOTTOM, scale, color, TEXT_STYLE_SHADOWED);
    }
}


/*
==============
CG_DrawLagometer
==============
*/
// 004c7c80    void CG_DrawLagometer()
static void CG_DrawLagometer(void)
{
    float ax, ay, aw, ah;

    if (!cg_drawLagometer->value.boolean || cgs.localServer) {
        CG_DrawDisconnect();
        return;
    }

    //
    // draw the graph
    //
    ax = -55.0;
    ay = -140.0;
    aw = 48.0;
    ah = 48.0;

    UI_DrawHandlePic(ax, ay, aw, ah, HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_BOTTOM, NULL, cgs.media.lagometerMaterial);

    // CoD2x: both rows are drawn on one time axis, from own samples
    lagometer_drawGraph(ax, ay, aw, ah);
    /*
    int a, i;
    float v;
    float mid, range;
    float vscale;
    float* color;

    range = ah / 3;
    mid = ay + range;

    vscale = range / MAX_LAGOMETER_RANGE;

    // draw the frame interpolate / extrapolate graph
    for (a = 0; a < aw; a++) {
        i = (lagometer.frameCount - 1 - a) & (LAG_SAMPLES - 1);
        v = lagometer.frameSamples[i];
        v *= vscale;
        if (v > 0) {
            if (v > range) {
                v = range;
            }
            CL_DrawStretchPic(ax + aw - a, mid - v, 1, v, HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_BOTTOM, 0, 0, 0, 0, colorYellow, cgs.media.whiteMaterial);
        } else if (v < 0) {
            v = -v;
            if (v > range) {
                v = range;
            }
            CL_DrawStretchPic(ax + aw - a, mid, 1, v, HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_BOTTOM, 0, 0, 0, 0, colorBlue, cgs.media.whiteMaterial);
        }
    }

    // draw the snapshot latency / drop graph
    range = ah / 2;
    vscale = range / MAX_LAGOMETER_PING;

    for (a = 0; a < aw; a++) {
        i = (lagometer.snapshotCount - 1 - a) & (LAG_SAMPLES - 1);
        v = lagometer.snapshotSamples[i];
        if (v > 0) {
            if (lagometer.snapshotFlags[i] & SNAPFLAG_RATE_DELAYED) {
                color = colorYellow;    // YELLOW for rate delay
            } else {
                color = colorGreen;
            }
            v = v * vscale;
            if (v > range) {
                v = range;
            }
            CL_DrawStretchPic(ax + aw - a, ay + ah - v, 1, v, HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_BOTTOM, 0, 0, 0, 0, color, cgs.media.whiteMaterial);
        } else if (v < 0) {
            // RED for dropped snapshots
            CL_DrawStretchPic(ax + aw - a, ay + ah - range, 1, range, HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_BOTTOM, 0, 0, 0, 0, colorRed, cgs.media.whiteMaterial);
        }
    }
    */
    // CoD2x: End

    if (cg_nopredict->value.boolean || cg_synchronousClients->value.boolean) {
        // Vanilla: the text is not drawn over the graph like in Quake 3 - CG_DrawDevString ignores x and takes y from the top
        // viewable edge, so with y = -140 the text ends up above the screen
        CG_DrawBigDevString(ax, ay, "snc", 1.0, 9);
    }

    // CoD2x: cause of the lags under the graph
    lagometer_drawCauses(ax, ay, aw, ah);
    // CoD2x: End

    CG_DrawDisconnect();
}


// 004136c0    void CL_ParseSnapshot(struct msg* msg @ eax)
static void CL_ParseSnapshot(msg_t* msg)
{
    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004136c0, 0, EAX(msg));

    // CoD2x: measure the snapshot for the lagometer
    lagometer_snapshot();
    // CoD2x: End
}

static void CL_ParseSnapshot_Win32()
{
    msg_t* msg;
    ASM( movr, msg, "eax" );

    CL_ParseSnapshot(msg);
}


/** Called by the renderer hook on the main thread right before and after the original R_EndFrame. */
void lagometer_renderBegin() {
    lagometer_renderStartUsec = lagometer_microseconds();
    lagometer_renderStartCycles = lagometer_getThreadCycles(GetCurrentThread());
}

void lagometer_renderEnd() {
    ULONG64 cycles = lagometer_getThreadCycles(GetCurrentThread());

    lagometer_renderUsec += lagometer_microseconds() - lagometer_renderStartUsec;
    if (cycles && lagometer_renderStartCycles) {
        lagometer_renderCycles += cycles - lagometer_renderStartCycles;
    }
}

// Average of the last ~100 frames. A long frame counts only a little, so one drop does not hide the next one.
static void lagometer_updateAverages(float frameMsec, float graphicsMsec, float waitMsec, float limiterMsec)
{
    if (lagometer_frameMsecAverage <= 0) {
        lagometer_frameMsecAverage = frameMsec;
        lagometer_graphicsMsecAverage = graphicsMsec;
        lagometer_waitMsecAverage = waitMsec > 0 ? waitMsec : 0;
        lagometer_limiterMsecAverage = limiterMsec;
    } else {
        // The parts of a long frame are cut like the frame
        float scale = frameMsec > lagometer_frameMsecAverage * 2 ? lagometer_frameMsecAverage * 2 / frameMsec : 1.0f;
        lagometer_frameMsecAverage += (frameMsec * scale - lagometer_frameMsecAverage) * 0.01f;
        lagometer_graphicsMsecAverage += (graphicsMsec * scale - lagometer_graphicsMsecAverage) * 0.01f;
        lagometer_limiterMsecAverage += (limiterMsec * scale - lagometer_limiterMsecAverage) * 0.01f;
        if (waitMsec >= 0) {
            lagometer_waitMsecAverage += (waitMsec * scale - lagometer_waitMsecAverage) * 0.01f;
        }
    }
}

/** Called every frame on frame start. */
void lagometer_frame() {
    long long nowUsec = lagometer_microseconds();
    int now = (int)(nowUsec / 1000);

    // Split of the time of the last frame: graphics (R_EndFrame) + not running + FPS limit + game
    ULONG64 cycles = lagometer_getThreadCycles(GetCurrentThread());
    float frameMsec = (float)(nowUsec - lagometer_frameUsec) / 1000.0f;
    float graphicsMsec = (float)lagometer_renderUsec / 1000.0f;
    float waitMsec = -1;    // not known
    float limiterMsec = frame_limiter_takeWaitMsec();

    lagometer_calibrateCycles(nowUsec);
    if (graphicsMsec > frameMsec) graphicsMsec = frameMsec;
    if (limiterMsec > frameMsec - graphicsMsec) limiterMsec = frameMsec - graphicsMsec;
    if (cycles && lagometer_frameCycles && lagometer_cyclesPerMsec > 0) {
        float cpuMsec = (float)((double)(cycles - lagometer_frameCycles - lagometer_renderCycles) / lagometer_cyclesPerMsec);
        waitMsec = frameMsec - graphicsMsec - cpuMsec;
        if (waitMsec < 0) waitMsec = 0;
    }
    lagometer_frameUsec = nowUsec;
    lagometer_frameCycles = cycles;
    lagometer_renderUsec = 0;
    lagometer_renderCycles = 0;

    // Parts over their usual time. The waiting time is -1 when it is not known.
    float graphicsOver = graphicsMsec > lagometer_graphicsMsecAverage ? graphicsMsec - lagometer_graphicsMsecAverage : 0;
    float waitOver = waitMsec < 0 ? -1 : (waitMsec > lagometer_waitMsecAverage ? waitMsec - lagometer_waitMsecAverage : 0);
    float limiterOver = limiterMsec > lagometer_limiterMsecAverage ? limiterMsec - lagometer_limiterMsecAverage : 0;

    // Recording (command "lagometer"): every frame with its parts over their usual time, in the game and in the menus.
    // Connecting and loading of a map is not measured (frame of 0 ms = time outside), with the frame the state changed in.
    bool measured = clientState == lagometer_frameState && (clientState == CLIENT_STATE_ACTIVE || clientState == CLIENT_STATE_DISCONNECTED);
    lagometer_frameState = clientState;
    lagometer_record_frame(measured ? frameMsec : 0, graphicsOver, waitOver, limiterOver);

    if (clientState != CLIENT_STATE_ACTIVE) {
        if (lagometer_activeTime) {
            lagometer_reset();
        }
        lagometer_frameTime = now;
        lagometer_updateAverages(frameMsec, graphicsMsec, waitMsec, limiterMsec);
        return;
    }
    if (!lagometer_activeTime) {
        lagometer_activeTime = now;
        lagometer_frameTime = now;
        lagometer_frameCount = lagometer.frameCount;
        lagometer_updateAverages(frameMsec, graphicsMsec, waitMsec, limiterMsec);
        return;
    }

    lagometer_frameMsec = now - lagometer_frameTime;
    lagometer_frameTime = now;

    // The cgame added a frame sample in the last frame
    if (lagometer.frameCount != lagometer_frameCount) {
        lagometer_frameCount = lagometer.frameCount;
        lagometer_addFrame(lagometer.frameSamples[(lagometer.frameCount - 1) & (LAG_SAMPLES - 1)], now);
    }

    if (lagometer_canDiagnose(now)) {
        // The cause of a drop is searched only while the text is drawn
        bool details = cg_drawLagometer->value.boolean && cg_drawLagometerInfo->value.boolean && !cgs.localServer;
        if (details) {
            system_load_keepAlive();
            lagometer_updateDrops(now);
        }

        // One frame much longer than the others, or all of them long
        if (lagometer_frameMsecAverage > 0 && lagometer_frameMsec >= LAGOMETER_FPS_DROP_MS &&
            lagometer_frameMsec >= lagometer_frameMsecAverage * LAGOMETER_FPS_DROP_RATIO) {
            if (lagometer_report(LAGOMETER_CAUSE_FPS, lagometer_frameMsec, now) && details) {
                lagometer_addDrop(false, lagometer_frameMsec, frameMsec - lagometer_frameMsecAverage, graphicsOver, waitOver, now);
            }
        } else if (lagometer_frameMsecAverage >= LAGOMETER_FPS_LOW_MS) {
            bool shown = lagometer_report(LAGOMETER_CAUSE_FPS, (int)lagometer_frameMsecAverage, now);
            if (details && (shown || lagometer_dropShown == NULL || lagometer_dropShown->low) && now - lagometer_dropLowTime >= 1000) {
                lagometer_dropLowTime = now;
                lagometer_addDrop(true, (int)lagometer_frameMsecAverage, lagometer_frameMsecAverage,
                    lagometer_graphicsMsecAverage, waitMsec < 0 ? -1 : lagometer_waitMsecAverage, now);
            }
        }

        // No snapshot for a long time. What it was is known when the next one comes (lagometer_snapshot).
        if (lagometer_snapValid) {
            int interval = lagometer_getSnapshotInterval();
            int timeout = interval * 4 > LAGOMETER_TIMEOUT_MS ? interval * 4 : LAGOMETER_TIMEOUT_MS;
            int silence = now - lagometer_snapTime;

            if (silence > timeout + lagometer_frameMsec) {
                lagometer_report(LAGOMETER_CAUSE_TIMEOUT, silence, now);
            }
        }
    }

    lagometer_updateAverages(frameMsec, graphicsMsec, waitMsec, limiterMsec);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void lagometer_init() {
    // The cvar of cgame (CG_RegisterDvars), registered like there already at the game start: until then its default is the
    // value of the config and the options menu can not reset it
    Dvar_RegisterBool("cg_drawLagometer", false, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    cg_drawLagometerInfo = Dvar_RegisterBool("cg_drawLagometerInfo", true, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));

    lagometer_record_init();
}

/** Called before the DLL is unloaded (hot reload). */
void lagometer_unload() {
    lagometer_record_unload();
}

/** Called before the entry point is called. Used to patch the memory. */
void lagometer_patch() {
    // 004cbdd8  call CG_DrawLagometer   (in CG_Draw2D)
    patch_call(0x004cbdd8, (unsigned int)CG_DrawLagometer);

    // 0041452c  call CL_ParseSnapshot   (in CL_ParseServerMessage)
    patch_call(0x0041452c, (unsigned int)CL_ParseSnapshot_Win32);
}
