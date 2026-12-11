#include "lagometer.h"

#include <windows.h>
#include <tlhelp32.h>

#include "shared.h"
#include "lagometer_internal.h"
#include "drawing.h"
#include "system.h"
#include "system_load.h"
#include "system_trace.h"
#include "frame_limiter.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_file.h"

/*
 * Recording of the lagometer: the console command "lagometer" starts it, the same command stops it and writes the report.
 * It answers "why is my FPS not stable" - also for small drops (250 FPS that goes to 245) the text under the lagometer
 * never shows.
 *
 * Every frame of the main thread is measured (lagometer_record_frame, called by lagometer_frame):
 *  - usual frame = the median of the last LAGOMETER_RECORD_RECENT frames (the frame limit, or what the computer manages)
 *  - while the window of the game is not active (another window in front, minimized) the recording is paused: the game
 *    then runs in the background and gets less processor time, which says nothing about how it plays
 *  - late frame  = longer than the usual one by LAGOMETER_RECORD_LATE_USEC and LAGOMETER_RECORD_LATE_PERCENT.
 *    Its time over the usual one is the lost time, split into game / graphics / not running / FPS limit like the FPS drops
 *    of the lagometer (see lagometer.cpp), the graphics part into "the render thread was working" and "it was waiting".
 * The lost time is given to
 *  - system_load.cpp, which compares it with what every program used at the same time (no rights needed)
 *  - system_trace.cpp, which reads from Windows who took the processor from the game (administrator only)
 * Nothing is written to the disk while recording, only sums and short lists are kept: the recording can run for hours.
 * The report is put together and saved when it is stopped.
 *
 * The bar at the bottom of the screen: the lost time of the last seconds as a graph (the color is the biggest part:
 * yellow game, cyan graphics, red not running) and under it one panel per topic in plain words (how bad it is, where
 * the time is lost, who disturbs the game, what to do), renewed twice a second.
 */

#define LAGOMETER_RECORD_BUCKET_USEC    50      // histogram of the frame times
#define LAGOMETER_RECORD_BUCKETS        2001    // 100 ms, the last one is everything longer
#define LAGOMETER_RECORD_RECENT         256     // frames the usual frame time is taken from
#define LAGOMETER_RECORD_LATE_USEC      500     // a late frame is this longer than the usual one ...
#define LAGOMETER_RECORD_LATE_PERCENT   25      // ... and this many percent
#define LAGOMETER_RECORD_SLOT_MS        25      // one column of the graph
#define LAGOMETER_RECORD_SLOTS          1024    // power of 2
#define LAGOMETER_RECORD_GRAPH_USEC     16000   // lost time of a full column
#define LAGOMETER_RECORD_WORST          12      // longest frames kept for the report
#define LAGOMETER_RECORD_BIG            64      // big drops kept for the rhythm
#define LAGOMETER_RECORD_BIG_USEC       8000    // lost time of a big drop (and 3 usual frames)
#define LAGOMETER_RECORD_TEXT_MS        500
#define LAGOMETER_RECORD_PROGRAM_USE    0.02f   // processors a program uses on average to be named as a cause
#define LAGOMETER_RECORD_TRACE_PERCENT  5       // part of the lost time a program / driver of the trace has to explain
#define LAGOMETER_RECORD_PANELS         5
#define LAGOMETER_RECORD_ROWS           5
#define LAGOMETER_RECORD_REPORT         32768

enum {
    LAGOMETER_RECORD_NONE,
    LAGOMETER_RECORD_GAME,
    LAGOMETER_RECORD_GRAPHICS,
    LAGOMETER_RECORD_WAIT,
    LAGOMETER_RECORD_LIMITER,
};

enum {
    LAGOMETER_RECORD_STABLE,
    LAGOMETER_RECORD_SMALL,
    LAGOMETER_RECORD_STRONG,
};

enum {
    LAGOMETER_RECORD_TITLE_NORMAL,
    LAGOMETER_RECORD_TITLE_GOOD,
    LAGOMETER_RECORD_TITLE_BAD,
};

typedef struct {
    int number;                 // time / LAGOMETER_RECORD_SLOT_MS
    int lostUsec;               // highest lost time of a frame in the slot
    int cause;                  // LAGOMETER_RECORD_*
} lagometer_record_slot_t;

typedef struct {
    int timeMsec;               // since the start of the recording
    int usec;
    int gameUsec;
    int graphicsUsec;
    int waitUsec;
    int limiterUsec;
} lagometer_record_worst_t;

// One topic of the bar
typedef struct {
    char title[48];
    int titleColor;             // LAGOMETER_RECORD_TITLE_*
    bool rowWarning[LAGOMETER_RECORD_ROWS];     // drawn red
    char rows[LAGOMETER_RECORD_ROWS][64];
    int rowColors[LAGOMETER_RECORD_ROWS];   // LAGOMETER_RECORD_* of the graph, a square in its color is drawn before the row
} lagometer_record_panel_t;

static bool lagometer_record_running;
static bool lagometer_record_light;             // only the frames are measured (for fpstune): no programs, no trace, no report
static bool lagometer_record_admin;
static bool lagometer_record_traced;            // the kernel trace was started
static LONGLONG lagometer_record_frequency;
static LONGLONG lagometer_record_startTicks;
static LONGLONG lagometer_record_stopTicks;
static LONGLONG lagometer_record_lastTicks;     // end of the last frame, 0 = none
static bool lagometer_record_paused;            // the window of the game is not active, frames are not counted
static long long lagometer_record_pausedUsec;   // time the recording was paused

static int lagometer_record_frames;
static long long lagometer_record_totalUsec;
static int lagometer_record_histogram[LAGOMETER_RECORD_BUCKETS];
static int lagometer_record_recent[LAGOMETER_RECORD_RECENT];
static int lagometer_record_usualUsec;
static int lagometer_record_worstUsec;
static int lagometer_record_lateFrames;
static long long lagometer_record_lostUsec;
static long long lagometer_record_lostGameUsec;
static long long lagometer_record_lostGraphicsUsec;
static long long lagometer_record_lostWaitUsec;
static long long lagometer_record_lostLimiterUsec;     // the game waited in its FPS limit longer than usual
static long long lagometer_record_lostRenderUsec;       // part of the graphics time the render thread was working

static ULONG64 lagometer_record_renderCycles;
static float lagometer_record_renderMsecAverage;

static lagometer_record_slot_t lagometer_record_slots[LAGOMETER_RECORD_SLOTS];
static lagometer_record_worst_t lagometer_record_worst[LAGOMETER_RECORD_WORST];
static int lagometer_record_bigTimes[LAGOMETER_RECORD_BIG];     // ms since the start
static int lagometer_record_bigCount;

static lagometer_record_panel_t lagometer_record_panels[LAGOMETER_RECORD_PANELS];
static int lagometer_record_textTime;
static char lagometer_record_report[LAGOMETER_RECORD_REPORT];
static int lagometer_record_reportLength;


static LONGLONG lagometer_record_ticks()
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

// Time since the start of the recording in ms
static int lagometer_record_getMsec(LONGLONG ticks)
{
    return (int)((ticks - lagometer_record_startTicks) * 1000 / lagometer_record_frequency);
}

static int lagometer_record_compareInt(const void* a, const void* b)
{
    return *(const int*)a - *(const int*)b;
}

// FPS of the slowest frames: the frame time that only the given part of the frames is longer than
static int lagometer_record_getLowFps(float part)
{
    int target = (int)(lagometer_record_frames * part);
    int count = 0;

    if (target < 1) target = 1;
    for (int i = LAGOMETER_RECORD_BUCKETS - 1; i >= 0; i--) {
        count += lagometer_record_histogram[i];
        if (count >= target) {
            return 1000000 / (i * LAGOMETER_RECORD_BUCKET_USEC + LAGOMETER_RECORD_BUCKET_USEC / 2);
        }
    }
    return 0;
}

// Time between the big drops when they come in a rhythm (ms), 0 = no rhythm. matches / total: how many of them fit.
static int lagometer_record_getRhythm(int* matches, int* total)
{
    int count = lagometer_record_bigCount < LAGOMETER_RECORD_BIG ? lagometer_record_bigCount : LAGOMETER_RECORD_BIG;
    int gaps[LAGOMETER_RECORD_BIG], sorted[LAGOMETER_RECORD_BIG];
    int n = 0;

    *matches = *total = 0;
    for (int i = 1; i < count; i++) {
        int index = lagometer_record_bigCount - count + i;
        gaps[n++] = lagometer_record_bigTimes[index % LAGOMETER_RECORD_BIG] - lagometer_record_bigTimes[(index - 1) % LAGOMETER_RECORD_BIG];
    }
    if (n < 6) {
        return 0;
    }
    memcpy(sorted, gaps, n * sizeof(int));
    qsort(sorted, n, sizeof(int), lagometer_record_compareInt);

    // The median gap, a gap of two or three of them is a drop that was missed
    int period = sorted[n / 2];
    if (period < 200) {
        return 0;
    }
    for (int i = 0; i < n; i++) {
        for (int k = 1; k <= 3; k++) {
            if (abs(gaps[i] - period * k) * 100 <= period * 6) {
                (*matches)++;
                break;
            }
        }
    }
    *total = n;
    return *matches * 100 >= n * 70 ? period : 0;
}

// The biggest of the parts of the lost time, LAGOMETER_RECORD_GAME / _GRAPHICS / _WAIT / _LIMITER
static int lagometer_record_getBiggest(long long game, long long graphics, long long wait, long long limiter)
{
    int biggest = LAGOMETER_RECORD_GAME;
    long long most = game;
    if (graphics > most) { biggest = LAGOMETER_RECORD_GRAPHICS; most = graphics; }
    if (wait > most) { biggest = LAGOMETER_RECORD_WAIT; most = wait; }
    if (limiter > most) { biggest = LAGOMETER_RECORD_LIMITER; }
    return biggest;
}

// What the biggest part of the lost time means, in plain words
static const char* lagometer_record_getBiggestText(int biggest)
{
    switch (biggest) {
        case LAGOMETER_RECORD_GAME:     return "-> the processor is busy";
        case LAGOMETER_RECORD_GRAPHICS: return "-> graphics settings or driver";
        case LAGOMETER_RECORD_LIMITER:  return "-> the FPS limit is uneven";
        default:                        return "-> another program takes the CPU";
    }
}

// It takes part in the drops: its use goes with the lost time and it is active mostly then
static bool lagometer_record_isSuspect(const system_load_suspect_t* suspect)
{
    return suspect->correlation >= 0.5f || (suspect->correlation >= 0.25f && suspect->lostPercent >= suspect->timePercent * 2 && suspect->lostPercent >= 20);
}

// The same for a program. One that uses next to nothing is not the cause: a small program is active at the drops by
// chance, or because its work piles up while another one holds the processors.
static bool lagometer_record_isSuspectProgram(const system_load_suspect_t* suspect)
{
    return suspect->average >= LAGOMETER_RECORD_PROGRAM_USE && lagometer_record_isSuspect(suspect);
}

/** A frame of the main thread (in the game and in the menus). Parts over their usual time in ms, waitOverMsec < 0 = not known. frameMsec 0 = time that is not measured (loading). */
void lagometer_record_frame(float frameMsec, float graphicsOverMsec, float waitOverMsec, float limiterOverMsec)
{
    if (!lagometer_record_running) {
        return;
    }
    if (!lagometer_record_light) {
        system_load_keepAlive();
    }

    LONGLONG now = lagometer_record_ticks();
    LONGLONG start = lagometer_record_lastTicks;
    lagometer_record_lastTicks = now;

    // Paused while the window of the game is not active. The frame the window became active again started before it.
    bool wasPaused = lagometer_record_paused;
    lagometer_record_paused = !win_isActivated;
    if (lagometer_record_paused || wasPaused) {
        if (start) {
            lagometer_record_pausedUsec += (now - start) * 1000000 / lagometer_record_frequency;
        }
        lagometer_record_renderCycles = 0;      // the render thread time of the next frame must not include the pause
        return;
    }

    // Processor time of the render thread in the frame
    float renderMsec = -1;
    double cyclesPerMsec = lagometer_getCyclesPerMsec();
    ULONG64 cycles = (renderThreadHandle && cyclesPerMsec > 0) ? lagometer_getThreadCycles(renderThreadHandle) : 0;
    if (cycles) {
        if (lagometer_record_renderCycles && cycles >= lagometer_record_renderCycles) {
            renderMsec = (float)((double)(cycles - lagometer_record_renderCycles) / cyclesPerMsec);
        }
        lagometer_record_renderCycles = cycles;
    }

    // The first frame after the start and the time of loading is not a frame
    if (!start || frameMsec <= 0 || frameMsec > 5000) {
        return;
    }

    int usec = (int)(frameMsec * 1000.0f);
    int bucket = usec / LAGOMETER_RECORD_BUCKET_USEC;
    lagometer_record_histogram[bucket < LAGOMETER_RECORD_BUCKETS ? bucket : LAGOMETER_RECORD_BUCKETS - 1]++;
    lagometer_record_recent[lagometer_record_frames % LAGOMETER_RECORD_RECENT] = usec;
    lagometer_record_frames++;
    lagometer_record_totalUsec += usec;
    if (usec > lagometer_record_worstUsec) lagometer_record_worstUsec = usec;

    // Usual frame time: the median of the last frames
    if (lagometer_record_frames % 32 == 0) {
        int sorted[LAGOMETER_RECORD_RECENT];
        int count = lagometer_record_frames < LAGOMETER_RECORD_RECENT ? lagometer_record_frames : LAGOMETER_RECORD_RECENT;
        memcpy(sorted, lagometer_record_recent, count * sizeof(int));
        qsort(sorted, count, sizeof(int), lagometer_record_compareInt);
        lagometer_record_usualUsec = sorted[count / 2];
    }
    if (!lagometer_record_usualUsec) {
        return;
    }

    int lost = usec - lagometer_record_usualUsec;
    int cause = LAGOMETER_RECORD_NONE;
    bool late = lost >= LAGOMETER_RECORD_LATE_USEC && lost * 100 >= lagometer_record_usualUsec * LAGOMETER_RECORD_LATE_PERCENT;

    if (late) {
        int graphics = (int)(graphicsOverMsec * 1000.0f);
        int wait = waitOverMsec > 0 ? (int)(waitOverMsec * 1000.0f) : 0;
        int limiter = (int)(limiterOverMsec * 1000.0f);
        int render = renderMsec >= 0 ? (int)((renderMsec - lagometer_record_renderMsecAverage) * 1000.0f) : 0;

        if (graphics < 0) graphics = 0;
        if (graphics > lost) graphics = lost;
        if (wait > lost - graphics) wait = lost - graphics;
        if (limiter < 0) limiter = 0;
        if (limiter > lost - graphics - wait) limiter = lost - graphics - wait;
        if (render < 0) render = 0;
        if (render > graphics) render = graphics;
        int game = lost - graphics - wait - limiter;

        lagometer_record_lateFrames++;
        lagometer_record_lostUsec += lost;
        lagometer_record_lostGameUsec += game;
        lagometer_record_lostGraphicsUsec += graphics;
        lagometer_record_lostWaitUsec += wait;
        lagometer_record_lostLimiterUsec += limiter;
        lagometer_record_lostRenderUsec += render;
        cause = lagometer_record_getBiggest(game, graphics, wait, limiter);

        if (!lagometer_record_light) {
            system_load_recordAddLost(lost);
            system_trace_addFrame(start, now);
        }

        // Longest frames, longest first
        int i;
        for (i = 0; i < LAGOMETER_RECORD_WORST && usec <= lagometer_record_worst[i].usec; i++) {}
        if (i < LAGOMETER_RECORD_WORST) {
            memmove(&lagometer_record_worst[i + 1], &lagometer_record_worst[i], (LAGOMETER_RECORD_WORST - 1 - i) * sizeof(lagometer_record_worst_t));
            lagometer_record_worst[i].timeMsec = lagometer_record_getMsec(now);
            lagometer_record_worst[i].usec = usec;
            lagometer_record_worst[i].gameUsec = game;
            lagometer_record_worst[i].graphicsUsec = graphics;
            lagometer_record_worst[i].waitUsec = wait;
            lagometer_record_worst[i].limiterUsec = limiter;
        }

        // Big drops for the rhythm. Frames right after one belong to it.
        if (lost >= LAGOMETER_RECORD_BIG_USEC && lost >= lagometer_record_usualUsec * 3) {
            int time = lagometer_record_getMsec(now);
            int last = lagometer_record_bigCount ? lagometer_record_bigTimes[(lagometer_record_bigCount - 1) % LAGOMETER_RECORD_BIG] : -1000;
            if (time - last >= 100) {
                lagometer_record_bigTimes[lagometer_record_bigCount++ % LAGOMETER_RECORD_BIG] = time;
            }
        }
    } else if (renderMsec >= 0) {
        lagometer_record_renderMsecAverage += (renderMsec - lagometer_record_renderMsecAverage) * (lagometer_record_renderMsecAverage > 0 ? 0.01f : 1.0f);
    }

    // Graph
    int number = lagometer_record_getMsec(now) / LAGOMETER_RECORD_SLOT_MS;
    lagometer_record_slot_t* slot = &lagometer_record_slots[number & (LAGOMETER_RECORD_SLOTS - 1)];
    if (slot->number != number) {
        slot->number = number;
        slot->lostUsec = 0;
        slot->cause = LAGOMETER_RECORD_NONE;
    }
    if (late && lost > slot->lostUsec) {
        slot->lostUsec = lost;
        slot->cause = cause;
    }
}

static int lagometer_record_getPercent(long long part, long long whole)
{
    return whole > 0 ? (int)((part * 100 + whole / 2) / whole) : 0;
}

// A row of a panel: plain text, cut to the width of the panel
static void lagometer_record_setRow(lagometer_record_panel_t* panel, int row, int color, const char* format, ...)
{
    va_list args;

    va_start(args, format);
    vsnprintf(panel->rows[row], sizeof(panel->rows[row]), format, args);
    va_end(args);
    panel->rowColors[row] = color;
}

// How stable the FPS is: LAGOMETER_RECORD_STABLE / _SMALL / _STRONG, -1 = not known yet
static int lagometer_record_getVerdict()
{
    long long total = lagometer_record_totalUsec;

    if (total < 3000000 || !lagometer_record_usualUsec) {
        return -1;
    }
    double lostPerSecond = (double)lagometer_record_lostUsec * 1000.0 / (double)total;      // ms
    double bigPerMinute = lagometer_record_bigCount * 60000000.0 / (double)total;

    if (lostPerSecond >= 20 || bigPerMinute >= 6) return LAGOMETER_RECORD_STRONG;
    if (lostPerSecond >= 5 || bigPerMinute >= 1) return LAGOMETER_RECORD_SMALL;
    return LAGOMETER_RECORD_STABLE;
}

// Texts of the bar in plain words: how the FPS is, how bad the stutter is, where the time is lost, who disturbs the
// game and what to do. The numbers for people who know them are in the report.
static void lagometer_record_updatePanels()
{
    static const char* verdicts[] = { "FPS IS STABLE", "SMALL STUTTER", "STRONG STUTTER" };
    static const int verdictColors[] = { LAGOMETER_RECORD_TITLE_GOOD, LAGOMETER_RECORD_TITLE_NORMAL, LAGOMETER_RECORD_TITLE_BAD };
    system_load_record_t load;
    system_trace_result_t trace;
    bool loadValid = system_load_recordGet(&load) && load.intervals >= 30;
    int seconds = lagometer_record_getMsec(lagometer_record_ticks()) / 1000;
    long long lost = lagometer_record_lostUsec;
    long long total = lagometer_record_totalUsec > 0 ? lagometer_record_totalUsec : 1;
    int verdict = lagometer_record_getVerdict();
    int matches, count, row;
    lagometer_record_panel_t* panel;

    memset(lagometer_record_panels, 0, sizeof(lagometer_record_panels));
    system_trace_get(&trace);
    bool traced = lagometer_record_traced && !trace.error;

    // FPS
    panel = &lagometer_record_panels[0];
    int counted = (int)(lagometer_record_totalUsec / 1000000);
    snprintf(panel->title, sizeof(panel->title), "%s %02i:%02i", lagometer_record_paused ? "PAUSED" : (lagometer_record_light ? "MEASURING" : "RECORDING"),
        counted / 60, counted % 60);
    lagometer_record_setRow(panel, 0, 0, "FPS usually   %5i", lagometer_record_usualUsec ? (1000000 + lagometer_record_usualUsec / 2) / lagometer_record_usualUsec : 0);
    lagometer_record_setRow(panel, 1, 0, "FPS in drops  %5i", lagometer_record_getLowFps(0.01f));
    lagometer_record_setRow(panel, 2, 0, "FPS at worst  %5i", lagometer_record_worstUsec ? 1000000 / lagometer_record_worstUsec : 0);
    if (!lagometer_record_light) {
        lagometer_record_setRow(panel, 3, 0, "lagometer = stop and save");
    }

    // How bad it is
    panel = &lagometer_record_panels[1];
    if (verdict < 0) {
        snprintf(panel->title, sizeof(panel->title), "MEASURING ...");
    } else {
        snprintf(panel->title, sizeof(panel->title), "%s", verdicts[verdict]);
        panel->titleColor = verdictColors[verdict];
    }
    if (lagometer_record_lateFrames) {
        lagometer_record_setRow(panel, 0, 0, "1 frame of %i comes late", lagometer_record_frames / lagometer_record_lateFrames);
    } else {
        lagometer_record_setRow(panel, 0, 0, "no frame comes late");
    }
    lagometer_record_setRow(panel, 1, 0, "lost %.1f ms of every second", (double)lost * 1000.0 / (double)total);
    lagometer_record_setRow(panel, 2, 0, "freezes you can notice: %i", lagometer_record_bigCount);
    lagometer_record_setRow(panel, 3, 0, "longest frame: %.0f ms", lagometer_record_worstUsec / 1000.0);

    // Parts of the lost time, in the colors of the graph
    panel = &lagometer_record_panels[2];
    snprintf(panel->title, sizeof(panel->title), "WHERE THE TIME IS LOST");
    lagometer_record_setRow(panel, 0, LAGOMETER_RECORD_GAME, "the game itself        %3i%%", lagometer_record_getPercent(lagometer_record_lostGameUsec, lost));
    lagometer_record_setRow(panel, 1, LAGOMETER_RECORD_GRAPHICS, "graphics card, driver  %3i%%", lagometer_record_getPercent(lagometer_record_lostGraphicsUsec, lost));
    lagometer_record_setRow(panel, 2, LAGOMETER_RECORD_WAIT, "paused by Windows      %3i%%", lagometer_record_getPercent(lagometer_record_lostWaitUsec, lost));
    lagometer_record_setRow(panel, 3, LAGOMETER_RECORD_LIMITER, "uneven FPS limit       %3i%%", lagometer_record_getPercent(lagometer_record_lostLimiterUsec, lost));
    int biggest = lost > 0 ? lagometer_record_getBiggest(lagometer_record_lostGameUsec, lagometer_record_lostGraphicsUsec, lagometer_record_lostWaitUsec,
        lagometer_record_lostLimiterUsec) : LAGOMETER_RECORD_NONE;

    // Only the frames are measured: the biggest part in words, no programs and no advice
    if (lagometer_record_light) {
        if (lost > 0) {
            lagometer_record_setRow(panel, 4, 0, "%s", lagometer_record_getBiggestText(biggest));
        }
        return;
    }

    // Who disturbs the game: with the trace the programs that took the processor from the game (both threads together),
    // without it the programs that work when the game loses time
    struct { const char* name; int usec; } taken[SYSTEM_TRACE_THREADS * SYSTEM_TRACE_TOP];
    int takenCount = 0;
    const char* culprit = NULL;     // program to close

    for (int t = 0; traced && t < SYSTEM_TRACE_THREADS; t++) {
        for (int i = 0; i < SYSTEM_TRACE_TOP && trace.programs[t][i].name[0]; i++) {
            int j;
            for (j = 0; j < takenCount && strcmp(taken[j].name, trace.programs[t][i].name); j++) {}
            if (j == takenCount) {
                taken[takenCount].name = trace.programs[t][i].name;
                taken[takenCount++].usec = 0;
            }
            taken[j].usec += trace.programs[t][i].usec;
        }
    }

    panel = &lagometer_record_panels[3];
    snprintf(panel->title, sizeof(panel->title), "PROGRAMS THAT DISTURB THE GAME");
    row = 0;
    if (traced) {
        while (row < 3) {
            int best = -1;
            for (int j = 0; j < takenCount; j++) {
                if (taken[j].usec >= 100 && (best < 0 || taken[j].usec > taken[best].usec)) best = j;
            }
            if (best < 0) {
                break;
            }
            if (!row && (long long)taken[best].usec * 100 >= lost * LAGOMETER_RECORD_TRACE_PERCENT) {
                culprit = taken[best].name;
            }
            lagometer_record_setRow(panel, row++, 0, "%-20.20s stole %6.1f ms", taken[best].name, taken[best].usec / 1000.0);
            taken[best].usec = 0;
        }
        if (!row) {
            lagometer_record_setRow(panel, row++, 0, "none took the processor");
        }
        if (trace.eventsLost) {
            lagometer_record_setRow(panel, row++, 0, "(%i events of Windows lost)", trace.eventsLost);
        }
    } else {
        if (!loadValid) {
            lagometer_record_setRow(panel, row++, 0, "measuring ...");
        } else {
            for (int i = 0; i < load.suspectCount && row < 3; i++) {
                if (lagometer_record_isSuspectProgram(&load.suspects[i])) {
                    if (!culprit) culprit = load.suspects[i].name;
                    lagometer_record_setRow(panel, row++, 0, "%-18.18s at %3i%% of the drops", load.suspects[i].name, load.suspects[i].lostPercent);
                }
            }
            if (!row) {
                lagometer_record_setRow(panel, row++, 0, "none found");
            }
        }
        if (!lagometer_record_admin) {
            lagometer_record_setRow(panel, 3, 0, "run as administrator: exact data");
        } else {
            lagometer_record_setRow(panel, 3, 0, "trace of Windows failed (%lu)", trace.error);
        }
        panel->rowWarning[3] = true;
    }

    // What the biggest part of the lost time means. A program that takes the processors slows down all the parts.
    if (lost > 0) {
        lagometer_record_setRow(&lagometer_record_panels[2], 4, 0, "%s", culprit ? "-> because of the program (right)" : lagometer_record_getBiggestText(biggest));
    }

    // What to do, the most important first
    panel = &lagometer_record_panels[4];
    snprintf(panel->title, sizeof(panel->title), "WHAT TO DO");
    row = 0;
    if (verdict < 0) {
        lagometer_record_setRow(panel, row++, 0, "play for a while ...");
    } else if (verdict == LAGOMETER_RECORD_STABLE) {
        lagometer_record_setRow(panel, row++, 0, "nothing, the FPS is stable");
    } else {
        // The driver that held the processor of the game the most. Routines of Windows itself (timers) say nothing.
        const system_trace_driver_t* driver = NULL;
        for (int i = 0; traced && i < SYSTEM_TRACE_TOP && !driver; i++) {
            if (trace.drivers[i].name[0] && trace.drivers[i].lateUsec >= 1000 && strstr(trace.drivers[i].name, ".sys") &&
                (long long)trace.drivers[i].lateUsec * 100 >= lost * LAGOMETER_RECORD_TRACE_PERCENT) {
                driver = &trace.drivers[i];
            }
        }
        int period = lagometer_record_getRhythm(&matches, &count);

        if (culprit) {
            lagometer_record_setRow(panel, row++, 0, "close %.30s", culprit);
        }
        if (driver) {
            lagometer_record_setRow(panel, row++, 0, "update the driver %.20s", driver->name);
        }
        if (biggest == LAGOMETER_RECORD_GRAPHICS && !culprit && row < LAGOMETER_RECORD_ROWS - 1) {
            int gpuScheduling = system_getGpuScheduling();
            lagometer_record_setRow(panel, row++, 0, "lower graphics settings, try fullscreen");
            lagometer_record_setRow(panel, row++, 0, "turn off overlays and recorders");
            if ((gpuScheduling == SYSTEM_GPU_SCHEDULING_ON || gpuScheduling == SYSTEM_GPU_SCHEDULING_OFF) && row < LAGOMETER_RECORD_ROWS) {
                lagometer_record_setRow(panel, row++, 0, "try GPU scheduling %s (Windows, restart)", gpuScheduling == SYSTEM_GPU_SCHEDULING_ON ? "off" : "on");
            }
        }
        if (biggest == LAGOMETER_RECORD_WAIT && !culprit && row < LAGOMETER_RECORD_ROWS) {
            lagometer_record_setRow(panel, row++, 0, traced ? "close programs running in background" : "run as administrator to see who it is");
        }
        if (biggest == LAGOMETER_RECORD_GAME && !culprit && row < LAGOMETER_RECORD_ROWS) {
            lagometer_record_setRow(panel, row++, 0, "processor too slow for this FPS limit");
        }
        if (biggest == LAGOMETER_RECORD_LIMITER && !culprit && row < LAGOMETER_RECORD_ROWS) {
            if (com_frameSleepType->value.integer == FRAME_LIMITER_GAME) {
                lagometer_record_setRow(panel, row++, 0, "even FPS limit: /com_frameSleepType 1");
            } else {
                lagometer_record_setRow(panel, row++, 0, "run fpstune for the best FPS settings");
            }
        }
        if (loadValid && load.hardFaults >= 100 && load.hardFaults >= seconds && row < LAGOMETER_RECORD_ROWS) {
            lagometer_record_setRow(panel, row++, 0, "memory is full: close other programs");
        }
        if (period && row < LAGOMETER_RECORD_ROWS) {
            lagometer_record_setRow(panel, row++, 0, "drop every %.1f s: a program on a timer", period / 1000.0);
        }

    }
    if (lagometer_record_paused && row < LAGOMETER_RECORD_ROWS) {
        lagometer_record_setRow(panel, row++, 0, "paused: click into the game");
    }
    if (row < LAGOMETER_RECORD_ROWS) {
        lagometer_record_setRow(panel, row, 0, "details: report saved when you stop");
    }
}

/** Draws the bar of the recording at the bottom of the screen. */
void lagometer_record_draw()
{
    // Widths of the panels, parts of the screen width
    static const float widths[LAGOMETER_RECORD_PANELS] = { 0.15f, 0.19f, 0.21f, 0.22f, 0.23f };
    static float colorBackground[4] = { 0.0f, 0.0f, 0.0f, 0.9f };
    static float colorLine[4] = { 1.0f, 1.0f, 1.0f, 0.15f };
    static float colorTitles[3][4] = {
        { 1.0f, 0.8f, 0.3f, 1.0f },
        { 0.4f, 1.0f, 0.4f, 1.0f },     // good
        { 1.0f, 0.4f, 0.35f, 1.0f },    // bad
    };
    static float colorText[4] = { 0.9f, 0.9f, 0.9f, 1.0f };
    static float colorWarning[4] = { 1.0f, 0.4f, 0.35f, 1.0f };
    static float colors[5][4] = {
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 0.9f, 0.2f, 1.0f },     // game
        { 0.3f, 0.9f, 1.0f, 1.0f },     // graphics
        { 1.0f, 0.3f, 0.3f, 1.0f },     // not running
        { 0.75f, 0.5f, 1.0f, 1.0f },    // FPS limit
    };
    const float scale = 0.15f;
    const float graphHeight = 10;

    if (!lagometer_record_running) {
        return;
    }

    LONGLONG now = lagometer_record_ticks();
    int msec = lagometer_record_getMsec(now);
    if (msec - lagometer_record_textTime >= LAGOMETER_RECORD_TEXT_MS || !lagometer_record_panels[0].title[0]) {
        lagometer_record_textTime = msec;
        lagometer_record_updatePanels();
    }

    // Everything is placed in units of the 640x480 screen from the left bottom viewable edge, so the texts keep their
    // shape on a wide screen. The width of the screen in those units:
    float fullX = 0, fullY = 0, fullW = 640, fullH = 480;
    CalcScreenPlacement(&fullX, &fullY, &fullW, &fullH, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_FULLSCREEN);
    float unit = fullH / 480.0f;
    float screenWidth = fullW / unit;

    float lineHeight = UI_TextHeight(fontConsole, scale) + 1.5f;
    float height = 2 + graphHeight + 3 + (LAGOMETER_RECORD_ROWS + 1) * lineHeight + 3;
    float top = fullY + fullH - height * unit;

    R_AddCmdDrawStretchPic(fullX, top, fullW, height * unit, 0, 0, 0, 0, colorBackground, shaderWhite);

    // Graph in real pixels: a column is LAGOMETER_RECORD_SLOT_MS and two pixels, the newest is at the right edge
    float h = graphHeight * unit;
    int bottom = (int)(top + 2 * unit + h + 0.5f);
    int right = (int)(fullX + fullW + 0.5f);
    int columns = (int)(fullW / 2);
    int number = msec / LAGOMETER_RECORD_SLOT_MS;

    if (columns > LAGOMETER_RECORD_SLOTS - 1) columns = LAGOMETER_RECORD_SLOTS - 1;
    R_AddCmdDrawStretchPic(fullX, (float)bottom, fullW, 1, 0, 0, 0, 0, colorLine, shaderWhite);
    for (int a = 0; a < columns; a++) {
        const lagometer_record_slot_t* slot = &lagometer_record_slots[(number - a) & (LAGOMETER_RECORD_SLOTS - 1)];
        if (slot->number != number - a || slot->lostUsec <= 0) {
            continue;
        }
        float v = (float)(int)(slot->lostUsec * h / LAGOMETER_RECORD_GRAPH_USEC + 0.5f);
        if (v < 2) v = 2;
        if (v > h) v = h;
        R_AddCmdDrawStretchPic((float)(right - (a + 1) * 2), bottom - v, 2, v, 0, 0, 0, 0, colors[slot->cause], shaderWhite);
    }

    // Panels
    const float margin = 6;
    float panelX = margin;
    float textTop = -height + 2 + graphHeight + 3;      // from the bottom edge
    for (int p = 0; p < LAGOMETER_RECORD_PANELS; p++) {
        const lagometer_record_panel_t* panel = &lagometer_record_panels[p];
        float width = (screenWidth - margin * 2) * widths[p];

        if (!panel->title[0]) {
            break;
        }
        if (p > 0) {
            float x = fullX + (panelX - 4) * unit;
            R_AddCmdDrawStretchPic((float)(int)x, bottom + 3 * unit, 1, (LAGOMETER_RECORD_ROWS + 1) * lineHeight * unit, 0, 0, 0, 0, colorLine, shaderWhite);
        }
        UI_DrawText(panel->title, INT_MAX, fontConsole, panelX, textTop + lineHeight, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_BOTTOM, scale,
            colorTitles[panel->titleColor], TEXT_STYLE_NORMAL);

        for (int i = 0; i < LAGOMETER_RECORD_ROWS; i++) {
            const char* text = panel->rows[i];
            float x = panelX;
            float y = textTop + (i + 2) * lineHeight;
            int length = (int)strlen(text);

            if (!length) {
                continue;
            }
            // Square in the color of the graph
            if (panel->rowColors[i]) {
                float size = (lineHeight - 3) * unit;
                R_AddCmdDrawStretchPic(fullX + x * unit, fullY + fullH + (y - lineHeight + 2.5f) * unit, size, size, 0, 0, 0, 0, colors[panel->rowColors[i]], shaderWhite);
                x += lineHeight;
            }
            while (length > 1 && UI_TextWidth(text, length, fontConsole, scale) > width - 6 - (x - panelX)) {
                length--;
            }
            UI_DrawText(text, length, fontConsole, x, y, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_BOTTOM, scale,
                panel->rowWarning[i] ? colorWarning : colorText, TEXT_STYLE_NORMAL);
        }
        panelX += width;
    }
}


// Adds a line to the report
static void lagometer_record_add(const char* format, ...)
{
    va_list args;
    int left = LAGOMETER_RECORD_REPORT - lagometer_record_reportLength;

    if (left < 2) {
        return;
    }
    va_start(args, format);
    int written = vsnprintf(lagometer_record_report + lagometer_record_reportLength, left, format, args);
    va_end(args);
    if (written < 0) written = 0;
    if (written > left - 2) written = left - 2;
    lagometer_record_reportLength += written;
    lagometer_record_report[lagometer_record_reportLength++] = '\n';
    lagometer_record_report[lagometer_record_reportLength] = '\0';
}

// Computer and settings
static void lagometer_record_addSystem()
{
    typedef DWORD (WINAPI *PowerGetActiveScheme_t)(HKEY root, GUID** scheme);
    typedef DWORD (WINAPI *PowerReadFriendlyName_t)(HKEY root, const GUID* scheme, const GUID* subGroup, const GUID* setting, PUCHAR buffer, LPDWORD size);
    static const char* dvars[] = { "com_maxfps", "r_mode", "r_fullscreen", "r_displayRefresh", "r_vsync", "r_smp_backend", "r_aaSamples",
                                   "r_multiGpu", "r_gpuSync", "cl_maxpackets", "snaps", "rate", "sv_fps" };
    char plan[128] = "?", line[512];
    SYSTEM_INFO systemInfo;
    MEMORYSTATUSEX memory;
    SYSTEM_POWER_STATUS power;

    GetSystemInfo(&systemInfo);
    memset(&memory, 0, sizeof(memory));
    memory.dwLength = sizeof(memory);
    GlobalMemoryStatusEx(&memory);

    HMODULE powrprof = LoadLibraryA("powrprof.dll");
    if (powrprof) {
        PowerGetActiveScheme_t powerGetActiveScheme = (PowerGetActiveScheme_t)(void*)GetProcAddress(powrprof, "PowerGetActiveScheme");
        PowerReadFriendlyName_t powerReadFriendlyName = (PowerReadFriendlyName_t)(void*)GetProcAddress(powrprof, "PowerReadFriendlyName");
        GUID* scheme = NULL;
        WCHAR name[128];
        DWORD size = sizeof(name);
        if (powerGetActiveScheme && powerReadFriendlyName && powerGetActiveScheme(NULL, &scheme) == ERROR_SUCCESS && scheme) {
            if (powerReadFriendlyName(NULL, scheme, NULL, NULL, (PUCHAR)name, &size) == ERROR_SUCCESS) {
                WideCharToMultiByte(CP_ACP, 0, name, -1, plan, sizeof(plan), NULL, NULL);
            }
            LocalFree(scheme);
        }
        FreeLibrary(powrprof);
    }

    lagometer_record_add("Computer: %s, %lu processors, %i GB memory (%i%% used), Windows build %s %s", SYS_CPU_BRAND,
        systemInfo.dwNumberOfProcessors, (int)((memory.ullTotalPhys + (1 << 29)) >> 30), (int)memory.dwMemoryLoad,
        SYS_WIN_BUILD, SYS_WIN_DISPLAY_VERSION);
    lagometer_record_add("Power plan: %s%s, GPU scheduling of Windows: %s, administrator: %s", plan,
        GetSystemPowerStatus(&power) && power.ACLineStatus == 0 ? ", RUNS ON BATTERY" : "",
        system_getGpuSchedulingName(system_getGpuScheduling()), lagometer_record_admin ? "yes" : "no");

    int length = snprintf(line, sizeof(line), "Settings:");
    for (size_t i = 0; i < sizeof(dvars) / sizeof(dvars[0]); i++) {
        dvar_t* dvar = Dvar_GetDvarByName(dvars[i]);
        if (dvar && length < (int)sizeof(line)) {
            length += snprintf(line + length, sizeof(line) - length, " %s %s,", dvars[i], Dvar_ValueToString(dvar, dvar->value));
        }
    }
    float x = 0, y = 0, w = 640, h = 480;
    CalcScreenPlacement(&x, &y, &w, &h, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_FULLSCREEN);
    if (length < (int)sizeof(line)) snprintf(line + length, sizeof(line) - length, " screen %ix%i", (int)w, (int)h);
    lagometer_record_add("%s", line);
}

// Modules in the game that are not of the game or of Windows: overlays and other programs that put their code into the game
static int lagometer_record_addModules()
{
    char windows[MAX_PATH], game[MAX_PATH], line[1024];
    MODULEENTRY32 module;
    int count = 0, length = 0;

    GetWindowsDirectoryA(windows, sizeof(windows));
    GetModuleFileNameA(NULL, game, sizeof(game));
    char* slash = strrchr(game, '\\');
    if (slash) *slash = '\0';

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }
    line[0] = '\0';
    module.dwSize = sizeof(module);
    for (BOOL ok = Module32First(snapshot, &module); ok; ok = Module32Next(snapshot, &module)) {
        if (_strnicmp(module.szExePath, windows, strlen(windows)) == 0 || _strnicmp(module.szExePath, game, strlen(game)) == 0) {
            continue;
        }
        // Windows Defender is in every program, the others are libraries of a development build of CoD2x
        static const char* known[] = { "MpOav.dll", "MpClient.dll", "libgcc_s_dw2-1.dll", "libwinpthread-1.dll", "libstdc++-6.dll", "zlib1.dll" };
        bool skip = false;
        for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
            if (_stricmp(module.szModule, known[i]) == 0) skip = true;
        }
        if (skip) {
            continue;
        }
        if (length < (int)sizeof(line)) {
            length += snprintf(line + length, sizeof(line) - length, "%s%s", count ? ", " : "", module.szExePath);
        }
        count++;
    }
    CloseHandle(snapshot);

    if (count) {
        lagometer_record_add("Code of other programs loaded into the game (overlays, recorders, antivirus): %s", line);
    } else {
        lagometer_record_add("Code of other programs loaded into the game: none");
    }
    return count;
}

static void lagometer_record_addSuspect(const system_load_suspect_t* suspect, const char* unit, float unitScale, bool program)
{
    lagometer_record_add("  %-28s correlation %5.2f, in %3i%% of the lost time, active %3i%% of the time, average %.2f %s%s",
        suspect->name, suspect->correlation, suspect->lostPercent, suspect->timePercent, suspect->average * unitScale, unit,
        (program ? lagometer_record_isSuspectProgram(suspect) : lagometer_record_isSuspect(suspect)) ? "   <-- goes with the drops" : "");
}

// Puts the report together
static void lagometer_record_buildReport()
{
    system_load_record_t load;
    system_trace_result_t trace;
    SYSTEMTIME time;
    bool loadValid = system_load_recordGet(&load);
    long long lost = lagometer_record_lostUsec;
    long long total = lagometer_record_totalUsec > 0 ? lagometer_record_totalUsec : 1;
    int frames = lagometer_record_frames > 0 ? lagometer_record_frames : 1;
    int matches = 0, count = 0;
    int period = lagometer_record_getRhythm(&matches, &count);
    int gamePercent = lagometer_record_getPercent(lagometer_record_lostGameUsec, lost);
    int graphicsPercent = lagometer_record_getPercent(lagometer_record_lostGraphicsUsec, lost);
    int renderPercent = lagometer_record_getPercent(lagometer_record_lostRenderUsec, lost);
    int waitPercent = lagometer_record_getPercent(lagometer_record_lostWaitUsec, lost);
    int limiterPercent = lagometer_record_getPercent(lagometer_record_lostLimiterUsec, lost);
    double latePercent = lagometer_record_lateFrames * 100.0 / frames;

    system_trace_get(&trace);
    GetLocalTime(&time);
    lagometer_record_reportLength = 0;
    lagometer_record_report[0] = '\0';

    lagometer_record_add("CoD2x lagometer report, %04i-%02i-%02i %02i:%02i:%02i", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    lagometer_record_add("Recorded %i s, %i frames in the game and in the menus (%.0f s, loading is not counted, paused %.0f s while the game window was not active)",
        (int)((lagometer_record_stopTicks - lagometer_record_startTicks) / lagometer_record_frequency), lagometer_record_frames, total / 1000000.0,
        lagometer_record_pausedUsec / 1000000.0);
    lagometer_record_addSystem();
    lagometer_record_add("");

    lagometer_record_add("FPS: average %.1f, 1%% low %i, 0.1%% low %i, usual frame %.2f ms, worst frame %.1f ms",
        (double)lagometer_record_frames * 1000000.0 / (double)total, lagometer_record_getLowFps(0.01f), lagometer_record_getLowFps(0.001f),
        lagometer_record_usualUsec / 1000.0, lagometer_record_worstUsec / 1000.0);
    if (lagometer_record_renderCycles) {
        lagometer_record_add("Render thread: usually works %.2f ms per frame", lagometer_record_renderMsecAverage);
    }
    lagometer_record_add("Late frames: %.2f%% (%i), they lost %.0f ms = %.1f ms per second",
        latePercent, lagometer_record_lateFrames, lost / 1000.0, (double)lost * 1000.0 / (double)total);
    lagometer_record_add("Lost time: game %i%%, graphics %i%% (render thread working %i%%, waiting %i%%), not running %i%%, uneven FPS limit %i%% (com_frameSleepType %i)",
        gamePercent, graphicsPercent, renderPercent, graphicsPercent - renderPercent, waitPercent, limiterPercent, com_frameSleepType->value.integer);
    if (period) {
        lagometer_record_add("Rhythm: a big drop every %.2f s (%i of %i gaps fit)", period / 1000.0, matches, count);
    } else {
        lagometer_record_add("Rhythm: none (%i big drops)", lagometer_record_bigCount);
    }
    lagometer_record_add("");

    lagometer_record_add("Longest frames (time in the recording, frame, lost time = game + graphics + not running + FPS limit):");
    for (int i = 0; i < LAGOMETER_RECORD_WORST && lagometer_record_worst[i].usec; i++) {
        const lagometer_record_worst_t* worst = &lagometer_record_worst[i];
        lagometer_record_add("  %4i.%i s  %7.1f ms  = %6.1f + %6.1f + %6.1f + %6.1f", worst->timeMsec / 1000, worst->timeMsec % 1000 / 100,
            worst->usec / 1000.0, worst->gameUsec / 1000.0, worst->graphicsUsec / 1000.0, worst->waitUsec / 1000.0, worst->limiterUsec / 1000.0);
    }
    lagometer_record_add("");

    if (loadValid) {
        lagometer_record_add("Programs, compared with the lost time in %i intervals of %i ms (one measurement takes %.1f ms on another thread, %.1f ms of it the process list of Windows):",
            load.intervals, load.periodMsec, load.costUsec / 1000.0, load.costListUsec / 1000.0);
        for (int i = 0; i < load.suspectCount; i++) {
            lagometer_record_addSuspect(&load.suspects[i], "processors", 1.0f, true);
        }
        if (!load.suspectCount) {
            lagometer_record_add("  no program used the processor more at the time of the drops");
        }
        lagometer_record_add("Windows and the game:");
        lagometer_record_addSuspect(&load.interrupts, "processors", 1.0f, false);
        lagometer_record_addSuspect(&load.pageFaults, "pages per second", 1.0f, false);
        lagometer_record_addSuspect(&load.fileReads, "KB per second", 1.0f, false);
        if (load.foregroundPercent > 0) {
            lagometer_record_add("A window of another program was in front %i%% of the time (%s), the recording was paused then", load.foregroundPercent, load.foregroundName);
        }
        if (load.startedCount[0] > 0) {
            char line[256];
            int length = 0;
            for (int i = 0; i < SYSTEM_LOAD_STARTED && load.startedCount[i] > 0 && length < (int)sizeof(line); i++) {
                length += snprintf(line + length, sizeof(line) - length, "%s%s %ix", i ? ", " : "", load.startedName[i], load.startedCount[i]);
            }
            lagometer_record_add("Programs started while recording: %s", line);
        }
    } else {
        lagometer_record_add("Programs: the recording was too short");
    }
    lagometer_record_add("");

    if (lagometer_record_traced && !trace.error) {
        static const char* threads[SYSTEM_TRACE_THREADS] = { "main thread", "render thread" };
        lagometer_record_add("Trace of Windows (%i thousand events, %i lost, reading them took %.1f%% of a processor), time inside the late frames:",
            trace.events, trace.eventsLost, trace.costMsec * 100.0 / (total / 1000.0));
        for (int t = 0; t < SYSTEM_TRACE_THREADS; t++) {
            lagometer_record_add("  The processor of the %s was taken by:", threads[t]);
            for (int i = 0; i < SYSTEM_TRACE_TOP && trace.programs[t][i].name[0]; i++) {
                lagometer_record_add("    %-28s %8.1f ms, %i times", trace.programs[t][i].name, trace.programs[t][i].usec / 1000.0, trace.programs[t][i].count);
            }
            if (!trace.programs[t][0].name[0]) {
                lagometer_record_add("    nobody");
            }
            lagometer_record_add("    it waited on its own (the other thread, the graphics driver, locks, sleep, disk) %.1f ms, of that for memory pages from the disk %.1f ms",
                trace.waitUsec[t] / 1000.0, trace.pageInUsec[t] / 1000.0);
        }
        lagometer_record_add("  Interrupt routines of drivers (they stop everything on their processor):");
        for (int i = 0; i < SYSTEM_TRACE_TOP && trace.drivers[i].name[0]; i++) {
            lagometer_record_add("    %-28s %8.1f ms on the processor of the game in late frames, %i ms in total, longest %.2f ms, %i longer than 0.5 ms",
                trace.drivers[i].name, trace.drivers[i].lateUsec / 1000.0, trace.drivers[i].totalMsec, trace.drivers[i].longestUsec / 1000.0,
                trace.drivers[i].longCount);
        }
    } else if (lagometer_record_admin) {
        lagometer_record_add("Trace of Windows: could not be started (error %lu)", trace.error);
    } else {
        lagometer_record_add("Trace of Windows: not available, the game does not run as administrator. With it the report says which program");
        lagometer_record_add("takes the processor from the game and which driver holds it.");
    }
    lagometer_record_add("");
    int modules = lagometer_record_addModules();
    lagometer_record_add("");

    // What it means
    lagometer_record_add("What to do:");
    if (latePercent < 0.2 && lagometer_record_bigCount == 0) {
        lagometer_record_add("- The frame time is stable, nothing to fix.");
        return;
    }
    if (lagometer_record_traced && !trace.error) {
        for (int t = 0; t < SYSTEM_TRACE_THREADS; t++) {
            if (trace.programs[t][0].name[0] && (long long)trace.programs[t][0].usec * 100 >= lost * LAGOMETER_RECORD_TRACE_PERCENT) {
                lagometer_record_add("- %s took the processor from the %s of the game for %.0f ms of the lost %.0f ms: close it, or lower its priority.",
                    trace.programs[t][0].name, t == SYSTEM_TRACE_THREAD_MAIN ? "main thread" : "render thread",
                    trace.programs[t][0].usec / 1000.0, lost / 1000.0);
            }
        }
        if (trace.drivers[0].name[0] && strstr(trace.drivers[0].name, ".sys") && (long long)trace.drivers[0].lateUsec * 100 >= lost * LAGOMETER_RECORD_TRACE_PERCENT) {
            lagometer_record_add("- The driver %s held the processor of the game for %.0f ms: update or reinstall the driver, or unplug its device.",
                trace.drivers[0].name, trace.drivers[0].lateUsec / 1000.0);
        }
        if ((long long)trace.pageInUsec[SYSTEM_TRACE_THREAD_MAIN] * 10 >= lost) {
            lagometer_record_add("- The game waited for memory pages from the disk: the memory is full, close other programs.");
        }
    }
    if (loadValid) {
        for (int i = 0; i < load.suspectCount; i++) {
            if (lagometer_record_isSuspectProgram(&load.suspects[i])) {
                lagometer_record_add("- %s works when the game loses time (in %i%% of the lost time, active %i%% of the time): close it and record again.",
                    load.suspects[i].name, load.suspects[i].lostPercent, load.suspects[i].timePercent);
            }
        }
        if (lagometer_record_isSuspect(&load.interrupts) || load.interrupts.average >= 0.03f * load.cores) {
            lagometer_record_add("- Drivers use %.1f%% of a processor in interrupts%s: update the drivers of the network, sound and graphics card,",
                load.interrupts.average * 100.0, lagometer_record_isSuspect(&load.interrupts) ? ", mostly at the drops" : "");
            lagometer_record_add("  unplug USB devices one by one.%s", lagometer_record_admin ? "" : " Run the game as administrator to see which driver it is.");
        }
        if (lagometer_record_isSuspect(&load.pageFaults)) {
            lagometer_record_add("- The game reads memory pages from the disk at the drops (%i pages): the memory is full, close other programs.", load.hardFaults);
        }

    }
    if (period) {
        lagometer_record_add("- The big drops come every %.2f s: something works on a timer - monitoring / RGB / sensor programs, a recorder, a script of the server.", period / 1000.0);
    }
    if (waitPercent >= 40 && !(lagometer_record_traced && !trace.error)) {
        lagometer_record_add("- %i%% of the lost time the game was not running: another program or a driver had its processor.%s", waitPercent,
            lagometer_record_admin ? "" : " Run the game as administrator to see which one.");
    }
    if (graphicsPercent >= 40) {
        if (renderPercent * 2 >= graphicsPercent) {
            lagometer_record_add("- %i%% of the lost time is drawing, mostly processor work of the render thread (graphics driver): lower the graphics settings, update the driver.", graphicsPercent);
        } else {
            lagometer_record_add("- %i%% of the lost time the game waited for the render thread, and that waited for the graphics card, its driver or the desktop of", graphicsPercent);
            lagometer_record_add("  Windows. When a program is named above, they waited for a processor because of it. Otherwise: lower the resolution /");
            lagometer_record_add("  anti-aliasing, turn off overlays and recorders, try fullscreen.");
        }
        int gpuScheduling = system_getGpuScheduling();
        if (gpuScheduling == SYSTEM_GPU_SCHEDULING_ON || gpuScheduling == SYSTEM_GPU_SCHEDULING_OFF) {
            lagometer_record_add("- Hardware-accelerated GPU scheduling of Windows is %s: try it %s (Settings > System > Display > Graphics),",
                system_getGpuSchedulingName(gpuScheduling), gpuScheduling == SYSTEM_GPU_SCHEDULING_ON ? "off" : "on");
            lagometer_record_add("  restart the PC and record again. Some drivers and older games run smoother with one of them.");
        }
    }
    if (gamePercent >= 40) {
        lagometer_record_add("- %i%% of the lost time is processor work of the game itself: nothing outside of the game slows it down there.", gamePercent);
    }
    if (limiterPercent >= 40) {
        lagometer_record_add("- %i%% of the lost time the game waited in its FPS limit longer than usual: the frames are held unevenly, nothing slows the", limiterPercent);
        if (com_frameSleepType->value.integer == FRAME_LIMITER_GAME) {
            lagometer_record_add("  computer down. The FPS limit of the game sees the time only in whole ms of the Windows timer: try com_frameSleepType 1.");
        } else {
            lagometer_record_add("  computer down. Run fpstune to find the best settings of the FPS limit for this computer.");
        }
    }
    if (modules) {
        lagometer_record_add("- Other programs have their code inside the game (see above): turn them off one by one and record again.");
    }
}

static void lagometer_record_start(bool light)
{
    typedef DWORD (WINAPI *GetThreadId_t)(HANDLE thread);
    LARGE_INTEGER frequency;
    GetThreadId_t getThreadId = (GetThreadId_t)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetThreadId");

    QueryPerformanceFrequency(&frequency);
    lagometer_record_frequency = frequency.QuadPart;

    lagometer_record_frames = 0;
    lagometer_record_totalUsec = 0;
    lagometer_record_usualUsec = 0;
    lagometer_record_worstUsec = 0;
    lagometer_record_lateFrames = 0;
    lagometer_record_lostUsec = 0;
    lagometer_record_lostGameUsec = 0;
    lagometer_record_lostGraphicsUsec = 0;
    lagometer_record_lostWaitUsec = 0;
    lagometer_record_lostLimiterUsec = 0;
    lagometer_record_lostRenderUsec = 0;
    lagometer_record_renderCycles = 0;
    lagometer_record_renderMsecAverage = 0;
    lagometer_record_bigCount = 0;
    lagometer_record_lastTicks = 0;
    lagometer_record_paused = false;
    lagometer_record_pausedUsec = 0;
    lagometer_record_textTime = 0;
    memset(lagometer_record_histogram, 0, sizeof(lagometer_record_histogram));
    memset(lagometer_record_slots, 0, sizeof(lagometer_record_slots));
    memset(lagometer_record_worst, 0, sizeof(lagometer_record_worst));
    memset(lagometer_record_panels, 0, sizeof(lagometer_record_panels));
    lagometer_record_startTicks = lagometer_record_ticks();

    lagometer_record_light = light;
    lagometer_record_traced = false;
    if (light) {
        lagometer_record_running = true;
        return;
    }

    lagometer_record_admin = SYS_IS_ELEVATED;
    if (lagometer_record_admin) {
        DWORD renderThreadId = (getThreadId && renderThreadHandle) ? getThreadId(renderThreadHandle) : 0;
        lagometer_record_traced = system_trace_start(GetCurrentThreadId(), renderThreadId);
    }
    system_load_recordStart();
    lagometer_record_running = true;

    Com_Printf("Lagometer: recording started, enter the command ^3lagometer^7 again to stop it and to get the report.\n");
    if (!lagometer_record_admin) {
        Com_Printf("^1Run the game as administrator to capture all data.^7 Now only the basic data is measured.\n");
    }
}

static void lagometer_record_stop()
{
    SYSTEMTIME time;
    char name[64];

    lagometer_record_running = false;
    lagometer_record_stopTicks = lagometer_record_ticks();
    system_load_recordStop();
    system_trace_stop();
    lagometer_record_buildReport();

    // The report line by line to the console, and at once to the file
    for (char* line = lagometer_record_report; *line; ) {
        char* end = strchr(line, '\n');
        int length = end ? (int)(end - line) : (int)strlen(line);
        Com_Printf("%.*s\n", length, line);
        line += length + (end ? 1 : 0);
    }

    GetLocalTime(&time);
    snprintf(name, sizeof(name), "lagometer_%04i-%02i-%02i_%02i-%02i-%02i.txt", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    if (FS_WriteFile(name, lagometer_record_report, lagometer_record_reportLength)) {
        Com_Printf("^3Lagometer: the report was saved as %s^7 (%s\\%s)\n", name, Dvar_GetString("fs_homepath"),
            Dvar_GetString("fs_game")[0] ? Dvar_GetString("fs_game") : "main");
    } else {
        Com_Printf("^1Lagometer: the report could not be saved as %s\n", name);
    }
}

// Console command "lagometer": starts the recording, or stops it and writes the report
static void lagometer_record_cmdLagometer()
{
    if (lagometer_record_running && lagometer_record_light) {
        Com_Printf("Lagometer: fpstune is measuring now, wait until it ends.\n");
    } else if (lagometer_record_running) {
        lagometer_record_stop();
    } else {
        lagometer_record_start(false);
    }
}

/** Shows the bar of the recording with the measuring of the frames only: no programs, no trace, no report (for fpstune). False when a recording runs. */
bool lagometer_record_startLight()
{
    if (lagometer_record_running) {
        return false;
    }
    lagometer_record_start(true);
    return true;
}

/** Ends what lagometer_record_startLight started. */
void lagometer_record_stopLight()
{
    if (lagometer_record_running && lagometer_record_light) {
        lagometer_record_running = false;
    }
}

void lagometer_record_init()
{
    Cmd_AddCommand("lagometer", lagometer_record_cmdLagometer);
}

void lagometer_record_unload()
{
    Cmd_RemoveCommand("lagometer");
    lagometer_record_running = false;
}
