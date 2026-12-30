#include "fpstune.h"

#include "shared.h"
#include "drawing.h"
#include "affinity.h"
#include "timer.h"
#include "frame_limiter.h"
#include "lagometer.h"
#include "system.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_math.h"
#include "../shared/cod2_entity.h"
#include "../shared/cod2_server.h"
#include "../shared/cod2_menu.h"

/*
 * Command "fpstune": finds the settings of the game process that give the most stable FPS on this computer.
 *
 * It starts a listen server on FPSTUNE_MAP in the strat mode of zPAM and builds a scene that loads the computer like a
 * match and is the same every time (fpstune_updateScene): FPSTUNE_BOTS standing bots, the player as a spectator at a
 * fixed place above the map, two smoke grenades in the view, frozen when they are full (fx_freeze). Then it measures
 * every combination of the settings, in the order of the matrix on the screen:
 *  - timer of Windows, off or on (com_timerResolution)
 *  - frame sleep type of the FPS limit (com_frameSleepType)
 *  - priority of the process (com_priority)
 *  - processors the game may run on (com_affinity)
 * All combinations are measured twice (FPSTUNE_MODE_*), first all of them without an FPS limit, then all with it:
 *  - without an FPS limit (com_maxfps 0): the average FPS, what the computer can do with the settings
 *  - with the FPS limit of the player (125 - 250, else 250): the average FPS and the slowest / fastest 1 % of the
 *    frames (min / max), how exactly the game holds the FPS that is played with
 * All of it takes about FPSTUNE_TOTAL_MS + FPSTUNE_WARMUP_MS, longer with many combinations and a low FPS limit
 * (FPSTUNE_LIMIT_FRAMES).
 *
 * The best combination is used from now on (fpstune_chooseCombination): of those that hold the limit about as evenly
 * as the most even one (min - max close together, the average close to the limit), the one with the most FPS without
 * a limit.
 *
 * When the timer of the best combination is on, its resolution is measured at the end (the sweep, fpstune_startSweep):
 * the values of fpstune_sweepList and the one of the player (com_timerResolutionValue), with the best combination and
 * the FPS limit. The resolution of the player stays unless another one holds the limit clearly more evenly.
 *
 * The frame time is taken when the FPS limit lets the frame go (frame_limiter_getFrameStart): the time the limit holds.
 * The own listen server runs its frame every 50 ms (SV_Frame with the bots), which a player on a real server does not
 * have: the frame with it is late and the next one early (the limit counts whole milliseconds). Those frames are not
 * counted (FPSTUNE_SERVER_FRAMES).
 *
 * While it measures, the FPS counter is drawn (cg_drawFPS) and the bar of the lagometer recording is shown at the
 * bottom (frames only, see lagometer_record.cpp). The game is put back when the measuring ends.
 *
 * The winning values are stored in the cvars (saved to the config) and the result stays on the screen:
 *  - "fpstune" closes it and leaves the map
 *  - "fpstune restore" puts the settings from before back
 *  - "fpstune reset" sets the defaults of the game
 *  - "fpstune again" measures again (the settings found are the ones of the player then)
 * "fpstune" while it measures stops it and puts the settings back, "fpstune cancel" also leaves the map.
 *
 * In the map the menu FPSTUNE_MENU (ui_mp/cod2x_fpstune.menu) is open over the game, so the player has the cursor and
 * its buttons run these commands: Cancel while it measures; Save (Close when nothing changed), Restore and Run Again
 * with the result. ui_fpstune chooses the buttons (fpstune_updateMenu). The menu is drawn in every measurement, so
 * they compare the same; the HUD of cgame (the FPS counter) is not drawn while a menu is open.
 */

#define FPSTUNE_MAP                 "mp_toujane"
#define FPSTUNE_MENU                "cod2x_fpstune"     // menu with the buttons (ui_mp/cod2x_fpstune.menu)
#define FPSTUNE_VALUES              4           // values of one setting, the first one is the current value
#define FPSTUNE_COMBINATIONS        72          // 2 timers * 3 sleep types * 3 priorities * 4 processor choices
#define FPSTUNE_SWEEP_VALUES        20          // resolutions of the timer measured at the end, the list + the one of the player
#define FPSTUNE_SWEEP_MS            1500        // measurement of one of them
#define FPSTUNE_LOAD_TIMEOUT_MS     120000
#define FPSTUNE_GAMETYPE            "strat"     // zPAM: cheats are on, bots by scr_bots_add
#define FPSTUNE_TEAM_MENU           "team_britishgerman"    // team menu of the map
#define FPSTUNE_BOTS                10
#define FPSTUNE_CLIENTS             12          // sv_maxclients needed
#define FPSTUNE_WARMUP_MS           10000       // the scene is built after the map is loaded
#define FPSTUNE_VIEW_MS             500         // ... the view is set
#define FPSTUNE_SMOKE_MS            1000        // ... the smoke grenades are thrown
#define FPSTUNE_BOTS_MS             2500        // ... the bots are added (one every 0.25 s)
#define FPSTUNE_FREEZE_MS           9000        // ... the smoke is full and frozen
#define FPSTUNE_TOTAL_MS            96000       // all combinations together, both measurements ...
#define FPSTUNE_BLOCK_MIN_MS        1200        // ... but one combination at least this (a computer with many combinations)
#define FPSTUNE_BLOCK_MAX_MS        12000       // ... and at most this (a computer with few combinations)
#define FPSTUNE_SETTLE_MS           300         // after a combination is set, not measured
#define FPSTUNE_SERVER_FRAMES       3           // frames not counted after a frame of the own server
#define FPSTUNE_SERVER_FPS          20          // frames of the own server in a second
#define FPSTUNE_FRAMES_MIN          50          // a measurement with fewer counted frames is not used
#define FPSTUNE_LIMIT_FRAMES        60          // the measurement with the FPS limit is long enough for this many counted frames
#define FPSTUNE_LIMIT_MIN           125         // FPS limits a zPAM server allows
#define FPSTUNE_LIMIT_MAX           250
#define FPSTUNE_BUCKET_USEC         50          // histogram of the frame times
#define FPSTUNE_BUCKETS             2001        // 100 ms, the last one is everything longer
#define FPSTUNE_EVEN_PERCENT        25          // a combination holds the limit as evenly as the best one: unevenness at most
#define FPSTUNE_EVEN_FPS            4.0f        // ... this much more than the best one + this many FPS
#define FPSTUNE_MATRIX_HEAT_FPS     80.0f       // unevenness that is fully red in the matrix
#define FPSTUNE_MATRIX_LINES        3           // text lines of a cell of the matrix
#define FPSTUNE_STOPPED_MS          10000       // the message of a stopped tuning stays on the screen
#define FPSTUNE_TEXT_MS             250
#define FPSTUNE_LINES               56

enum {
    FPSTUNE_IDLE,
    FPSTUNE_LOADING,
    FPSTUNE_WARMUP,
    FPSTUNE_TESTING,
    FPSTUNE_SWEEP,              // the resolutions of the timer with the best combination
    FPSTUNE_RESULT,
};

enum {
    FPSTUNE_TIMER,
    FPSTUNE_LIMITER,
    FPSTUNE_PRIORITY,
    FPSTUNE_AFFINITY,
    FPSTUNE_SETTINGS
};

// Buttons of the menu, ui_fpstune
enum {
    FPSTUNE_MENU_NONE,          // the menu is closed
    FPSTUNE_MENU_RUNNING,       // Cancel
    FPSTUNE_MENU_RESULT,        // Close, Run Again (nothing was changed)
    FPSTUNE_MENU_CHANGED,       // Save, Restore, Run Again
};

// Measurements of one combination
enum {
    FPSTUNE_MODE_FREE,          // without an FPS limit
    FPSTUNE_MODE_LIMIT,         // with the FPS limit of the player
    FPSTUNE_MODES
};

enum {
    FPSTUNE_COLOR_TEXT,
    FPSTUNE_COLOR_TITLE,
    FPSTUNE_COLOR_DIM,          // not measured yet
    FPSTUNE_COLOR_ACTIVE,       // measured right now
    FPSTUNE_COLOR_GOOD,         // the value that is used
    FPSTUNE_COLOR_BAD,
    FPSTUNE_COLORS
};

// Columns of the table on the screen
enum {
    FPSTUNE_CELL_NAME,
    FPSTUNE_CELL_COMMAND,
    FPSTUNE_CELL_NOTE,
    FPSTUNE_CELLS
};

enum {
    FPSTUNE_LINE_TEXT,          // one text over the whole width
    FPSTUNE_LINE_BAR,           // progress bar
    FPSTUNE_LINE_ROW,           // row of the table
};

// Line drawn on the screen
typedef struct {
    int type;
    int color;
    bool marked;                            // lighter background
    bool matrix;                            // the head of the table, the matrix starts on this line
    char text[256];
    char cells[FPSTUNE_CELLS][128];
} fpstune_line_t;

// Frames of one measurement
typedef struct {
    int frames;
    long long usec;
    long long longUsec;                     // time of the frames in the last bucket
    long long lateUsec;                     // time over the frame of the FPS limit (FPSTUNE_MODE_LIMIT)
    int histogram[FPSTUNE_BUCKETS];
} fpstune_block_t;

// Numbers of one measurement, or the average of the measurements with one value
typedef struct {
    int count;                              // measurements in it, 0 = none
    float fps;                              // average
    float minFps;                           // FPS of the slowest 1 % of the frames
    float maxFps;                           // FPS of the fastest 1 % of the frames
    float lostMsec;                         // stutter, ms per second (FPSTUNE_MODE_LIMIT)
} fpstune_stats_t;

typedef struct {
    const char* name;
    const char* title;
    const char* dvar;
    int count;                              // values, 1 = nothing to choose from
    int values[FPSTUNE_VALUES];             // [0] is the value before the tuning
    int best;                               // index of the value that is used from now on (after the measuring)
    fpstune_stats_t stats[FPSTUNE_VALUES][FPSTUNE_MODES];
} fpstune_setting_t;

static int fpstune_state;
static dvar_t* ui_fpstune;                  // buttons of the menu, FPSTUNE_MENU_*
static LONGLONG fpstune_stateTicks;         // start of the state / of a measurement
static LONGLONG fpstune_lastTicks;          // last frame
static LONGLONG fpstune_textTicks;          // last fpstune_updateLines
static fpstune_setting_t fpstune_settings[FPSTUNE_SETTINGS];
static fpstune_block_t fpstune_blocks[FPSTUNE_COMBINATIONS][FPSTUNE_MODES];
static fpstune_stats_t fpstune_stats[FPSTUNE_COMBINATIONS][FPSTUNE_MODES];
static int fpstune_order[FPSTUNE_COMBINATIONS];    // combinations in the order they are measured
static int fpstune_count;                   // combinations

// The sweep: with the best combination, when its timer is on, the resolutions of the timer are measured with the FPS limit
// (com_timerResolutionValue). The best one differs between computers, mostly it is a bit above 0.5 ms.
static const float fpstune_sweepList[] = { 0.5f, 0.51f, 0.52f, 0.53f, 0.54f, 0.55f, 0.56f, 0.57f, 0.58f, 0.59f, 0.6f,
    0.65f, 0.7f, 0.75f, 0.8f, 0.9f, 1.0f };
#define FPSTUNE_SWEEP_LIST_COUNT    ((int)(sizeof(fpstune_sweepList) / sizeof(fpstune_sweepList[0])))
static_assert(sizeof(fpstune_sweepList) / sizeof(fpstune_sweepList[0]) + 1 <= FPSTUNE_SWEEP_VALUES, "fpstune_sweepList");
static float fpstune_sweepValues[FPSTUNE_SWEEP_VALUES];
static fpstune_block_t fpstune_sweepBlocks[FPSTUNE_SWEEP_VALUES];
static fpstune_stats_t fpstune_sweepStats[FPSTUNE_SWEEP_VALUES];
static int fpstune_sweepCount;              // 0 = not measured (yet)
static int fpstune_sweepPosition;
static int fpstune_sweepBest = -1;          // index of the resolution used from now on, -1 = not chosen yet
static float fpstune_timerBefore;           // com_timerResolutionValue of the player before the tuning, 0 = none yet
static bool fpstune_timerChanged;           // the sweep found a better resolution
static int fpstune_position;                // in fpstune_order
static int fpstune_mode;                    // measurement that runs, FPSTUNE_MODE_*: all combinations without a limit, then with it
static int fpstune_best;                    // combination used from now on (after the measuring)
static int fpstune_serverTime;              // svs_time of the last frame
static int fpstune_serverFrames;            // frames not counted yet after a frame of the own server
static int fpstune_blockMsec[FPSTUNE_MODES];    // time of one measurement
static int fpstune_limit;                   // FPS limit of FPSTUNE_MODE_LIMIT
static int fpstune_totalSeconds;            // time of the whole measuring
static bool fpstune_finished;               // all combinations are measured
static bool fpstune_restorable;             // the tuning changed settings, "fpstune restore" puts them back
static bool fpstune_gameSaved;              // the cvars of the game are changed for the measuring
static int fpstune_gameMaxFps;              // com_maxfps of the player
static int fpstune_playerMaxFps = -1;       // com_maxfps from before the map, when its zPAM server does not allow it, -1 = nothing to put back
static int fpstune_gameDrawFps;             // cg_drawFPS of the player
static bool fpstune_barShown;               // the bar of the lagometer recording was started by the tuning
static char fpstune_gameType[32];           // g_gametype of the player
static int fpstune_gameClients;             // sv_maxclients of the player, 0 = not changed
static int fpstune_sceneStep;               // steps of the scene done
static bool fpstune_mapLoading;             // the map command was given in the map, the game did not leave it yet
static bool fpstune_mapStarted;             // the own server has the map, from now on the player can leave it
static fpstune_line_t fpstune_lines[FPSTUNE_LINES];
static int fpstune_lineCount;
static float fpstune_progress;              // 0 - 1


static int fpstune_getMsec(LONGLONG since)
{
    return (int)qpc_ticksToMsec(qpc_getTicks() - since);
}

static const char* fpstune_getValueName(int setting, int value)
{
    switch (setting) {
        case FPSTUNE_TIMER: {
            // On: the resolution of com_timerResolutionValue, the one the sweep found when it is done
            static char on[24];
            if (!value) {
                return "off (1 ms)";
            }
            snprintf(on, sizeof(on), "%g ms", com_timerResolutionValue->value.decimal);
            return on;
        }
        case FPSTUNE_LIMITER:   return frame_limiter_getName(value);
        case FPSTUNE_PRIORITY:  return affinity_getPriorityName(value);
        default:                return affinity_getName(value);
    }
}

// Short name for the head of the matrix
static const char* fpstune_getShortName(int setting, int value)
{
    static const char* priorities[AFFINITY_PRIORITY_COUNT] = { "normal", "above", "high" };
    static const char* processors[AFFINITY_COUNT] = { "all", "perf", "no HT", "perf no HT" };

    switch (setting) {
        case FPSTUNE_PRIORITY:  return priorities[value];
        case FPSTUNE_AFFINITY:  return processors[value];
        default:                return fpstune_getValueName(setting, value);
    }
}

static int fpstune_getValue(int setting)
{
    switch (setting) {
        case FPSTUNE_TIMER:     return com_timerResolution->value.boolean ? 1 : 0;
        case FPSTUNE_LIMITER:   return com_frameSleepType->value.integer;
        case FPSTUNE_PRIORITY:  return com_priority->value.integer;
        default:                return com_affinity->value.integer;
    }
}

// Sets the value of a setting, it is used from the next frame at the latest
static void fpstune_setValue(int setting, int value)
{
    if (fpstune_getValue(setting) == value) {
        return;
    }
    switch (setting) {
        case FPSTUNE_TIMER:
            Dvar_SetBool(com_timerResolution, value);       // applied by timer_frame
            break;
        case FPSTUNE_LIMITER:
            Dvar_SetInt(com_frameSleepType, value);         // applied by frame_limiter_frame
            break;
        default: {
            // Applied right now, without the message of affinity_frame
            dvar_t* dvar = setting == FPSTUNE_PRIORITY ? com_priority : com_affinity;
            Dvar_SetInt(dvar, value);
            dvar->modified = false;
            affinity_apply(false);
            break;
        }
    }
}

// Index of the value of the setting in the combination
static int fpstune_getCombinationValue(int combination, int setting)
{
    for (int s = 0; s < setting; s++) {
        combination /= fpstune_settings[s].count;
    }
    return combination % fpstune_settings[setting].count;
}

// Step of the combination number that changes only this setting
static int fpstune_getStep(int setting)
{
    int step = 1;

    for (int s = 0; s < setting; s++) {
        step *= fpstune_settings[s].count;
    }
    return step;
}

// Index of the cvar value in the values of the setting, -1 = not measured
static int fpstune_getValueIndex(int setting, int value)
{
    for (int v = 0; v < fpstune_settings[setting].count; v++) {
        if (fpstune_settings[setting].values[v] == value) return v;
    }
    return -1;
}

static void fpstune_setCombination(int combination)
{
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_setValue(s, fpstune_settings[s].values[fpstune_getCombinationValue(combination, s)]);
    }
}

// "timer 0.5 ms  +  priority high  +  all processors"
static const char* fpstune_getCombinationName(int combination)
{
    static char name[224];
    int length = 0;

    name[0] = '\0';
    for (int s = 0; s < FPSTUNE_SETTINGS && length < (int)sizeof(name) - 1; s++) {
        length += snprintf(name + length, sizeof(name) - length, "%s%s%s", s ? "  +  " : "", fpstune_settings[s].name,
            fpstune_getValueName(s, fpstune_settings[s].values[fpstune_getCombinationValue(combination, s)]));
    }
    return name;
}

// Sets a cvar of the game of the type bool or int
static void fpstune_setGameDvar(const char* name, int value)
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

// Sets the FPS limit. Written directly: a zPAM server (also the own one in the strat mode) allows only 125 - 250 FPS
// (g_competitive, competitive.cpp), the measuring runs without a limit on the own server only.
static void fpstune_setMaxFps(int value)
{
    dvar_t* dvar = Dvar_GetDvarByName("com_maxfps");

    if (dvar) {
        dvar->value.integer = value;
        dvar->latchedValue.integer = value;
    }
}

// The game is prepared for the measuring: no FPS limit, the FPS counter is drawn, the bar of the lagometer recording is shown
static void fpstune_prepareGame()
{
    if (!fpstune_gameSaved) {
        fpstune_gameSaved = true;
        fpstune_gameMaxFps = Dvar_GetInt("com_maxfps");
        fpstune_gameDrawFps = Dvar_GetInt("cg_drawFPS");
        fpstune_barShown = lagometer_record_startLight();
    }
    if (!fpstune_gameDrawFps) {
        fpstune_setGameDvar("cg_drawFPS", 1);   // "Simple"
    }
    fpstune_setMaxFps(0);
}

// Lets the smoke go and removes the bots (not needed when the player leaves the map: the server ends)
static void fpstune_removeScene(bool leaving)
{
    if (fpstune_sceneStep) {
        fpstune_sceneStep = 0;
        fpstune_setGameDvar("fx_freeze", 0);
        if (!leaving) {
            Cbuf_AddText("set scr_bots_removeAll 1\n");
        }
    }
}

// The cvars of the game are put back as the player had them
static void fpstune_restoreGame()
{
    if (fpstune_gameSaved) {
        fpstune_gameSaved = false;
        fpstune_setMaxFps(fpstune_gameMaxFps);
        fpstune_setGameDvar("cg_drawFPS", fpstune_gameDrawFps);
        if (fpstune_barShown) {
            lagometer_record_stopLight();
        }
    }
    // Used by the next map the player starts
    if (fpstune_gameType[0]) {
        Cbuf_AddText(va("set g_gametype %s\n", fpstune_gameType));
        fpstune_gameType[0] = '\0';
    }
    if (fpstune_gameClients) {
        Cbuf_AddText(va("set sv_maxclients %i\n", fpstune_gameClients));
        fpstune_gameClients = 0;
    }
}

// Turns the view of the player to the world angles (see debug_input_setViewAngles)
static void fpstune_setViewAngles(float pitch, float yaw)
{
    playerState_t* ps = &cg.predictedPlayerState;

    cl_viewangles[PITCH] = AngleNormalize180(pitch - SHORT2ANGLE(ps->delta_angles[PITCH]));
    cl_viewangles[YAW] = AngleNormalize180(yaw - SHORT2ANGLE(ps->delta_angles[YAW]));
}

// Drops a smoke grenade to the place, it starts to smoke when it lies on the ground
static void fpstune_throwSmoke(float x, float y, float z)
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

// Builds the scene step by step in the time since the map is loaded. The view is held every frame, so the mouse does
// not turn it.
static void fpstune_updateScene(int msec)
{
    // View from above a roof over a street of the map, the bots of one team are under it
    const float viewOrigin[3] = { -450, 850, 520 };
    const float viewPitch = 28, viewYaw = 33;

    if (strcasecmp(Dvar_GetString("g_gametype"), FPSTUNE_GAMETYPE)) {
        return;     // no zPAM: the plain map is measured
    }
    if (fpstune_sceneStep < 1) {
        fpstune_sceneStep = 1;
        Cbuf_AddText("openscriptmenu " FPSTUNE_TEAM_MENU " spectator\n");
    }
    if (fpstune_sceneStep < 2 && msec >= FPSTUNE_VIEW_MS) {
        fpstune_sceneStep = 2;
        Cbuf_AddText(va("setviewpos %i %i %i %i\n", (int)viewOrigin[0], (int)viewOrigin[1], (int)viewOrigin[2], (int)viewYaw));
    }
    if (fpstune_sceneStep < 3 && msec >= FPSTUNE_SMOKE_MS) {
        fpstune_sceneStep = 3;
        fpstune_throwSmoke(140, 1230, 250);
        fpstune_throwSmoke(370, 1400, 250);
    }
    // zPAM adds no bots (or only some) in the first moments of a map
    if (fpstune_sceneStep < 4 && msec >= FPSTUNE_BOTS_MS) {
        fpstune_sceneStep = 4;
        Cbuf_AddText(va("set scr_bots_add %i\n", FPSTUNE_BOTS));
    }
    if (fpstune_sceneStep < 5 && msec >= FPSTUNE_FREEZE_MS) {
        fpstune_sceneStep = 5;
        fpstune_setGameDvar("fx_freeze", 1);
    }
    if (fpstune_sceneStep >= 2) {
        fpstune_setViewAngles(viewPitch, viewYaw);
    }
}

// Adds a line with one text over the whole width
static fpstune_line_t* fpstune_addLine(int color, const char* format, ...)
{
    static fpstune_line_t overflow;
    fpstune_line_t* line = fpstune_lineCount < FPSTUNE_LINES ? &fpstune_lines[fpstune_lineCount++] : &overflow;
    va_list args;

    memset(line, 0, sizeof(*line));
    line->type = FPSTUNE_LINE_TEXT;
    line->color = color;
    va_start(args, format);
    vsnprintf(line->text, sizeof(line->text), format, args);
    va_end(args);
    return line;
}

// Adds a row of the table, the cells are filled by fpstune_setCell
static fpstune_line_t* fpstune_addRow(int color)
{
    fpstune_line_t* line = fpstune_addLine(color, "");

    line->type = FPSTUNE_LINE_ROW;
    return line;
}

static void fpstune_setCell(fpstune_line_t* line, int cell, const char* format, ...)
{
    va_list args;

    va_start(args, format);
    vsnprintf(line->cells[cell], sizeof(line->cells[0]), format, args);
    va_end(args);
}

// Adds the time of one frame to a measurement
static void fpstune_addFrame(fpstune_block_t* block, int usec)
{
    int bucket = usec / FPSTUNE_BUCKET_USEC;
    int limitUsec = 1000000 / fpstune_limit;

    if (bucket >= FPSTUNE_BUCKETS - 1) {
        bucket = FPSTUNE_BUCKETS - 1;
        block->longUsec += usec;
    }
    if (usec > limitUsec) {
        block->lateUsec += usec - limitUsec;
    }
    block->histogram[bucket]++;
    block->frames++;
    block->usec += usec;
}

// Frame time the given part (0 - 1) of the frames of a measurement is shorter than, 0 = no frames
static int fpstune_getFrameTime(const fpstune_block_t* block, float part)
{
    int count = 0;
    int wanted = (int)(block->frames * part);

    for (int i = 0; i < FPSTUNE_BUCKETS && block->frames; i++) {
        count += block->histogram[i];
        if (count > wanted || count >= block->frames) {
            // The last bucket is everything longer: the average of it
            if (i == FPSTUNE_BUCKETS - 1 && block->histogram[i]) {
                return (int)(block->longUsec / block->histogram[i]);
            }
            return i * FPSTUNE_BUCKET_USEC + FPSTUNE_BUCKET_USEC / 2;
        }
    }
    return 0;
}

// Numbers of one measurement
static void fpstune_computeBlockStats(const fpstune_block_t* block, fpstune_stats_t* stats)
{
    memset(stats, 0, sizeof(*stats));
    if (block->frames < FPSTUNE_FRAMES_MIN || block->usec <= 0) {
        return;
    }
    int slow = fpstune_getFrameTime(block, 0.99f);
    int fast = fpstune_getFrameTime(block, 0.01f);
    stats->count = 1;
    stats->fps = (float)((double)block->frames * 1000000.0 / (double)block->usec);
    stats->minFps = slow ? 1000000.0f / slow : 0;
    stats->maxFps = fast ? 1000000.0f / fast : 0;
    stats->lostMsec = (float)((double)block->lateUsec * 1000.0 / (double)block->usec);
}

// Numbers of all measurements done so far, and of the values of the settings from them
static void fpstune_computeStats()
{
    for (int c = 0; c < fpstune_count; c++) {
        for (int m = 0; m < FPSTUNE_MODES; m++) {
            fpstune_computeBlockStats(&fpstune_blocks[c][m], &fpstune_stats[c][m]);
        }
    }
    for (int i = 0; i < fpstune_sweepCount; i++) {
        fpstune_computeBlockStats(&fpstune_sweepBlocks[i], &fpstune_sweepStats[i]);
    }

    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_setting_t* setting = &fpstune_settings[s];

        for (int v = 0; v < setting->count; v++) {
            for (int m = 0; m < FPSTUNE_MODES; m++) {
                fpstune_stats_t* sum = &setting->stats[v][m];

                memset(sum, 0, sizeof(*sum));
                for (int c = 0; c < fpstune_count; c++) {
                    const fpstune_stats_t* stats = &fpstune_stats[c][m];
                    if (fpstune_getCombinationValue(c, s) != v || !stats->count) {
                        continue;
                    }
                    sum->count++;
                    sum->fps += stats->fps;
                    sum->minFps += stats->minFps;
                    sum->maxFps += stats->maxFps;
                    sum->lostMsec += stats->lostMsec;
                }
                if (sum->count) {
                    sum->fps /= sum->count;
                    sum->minFps /= sum->count;
                    sum->maxFps /= sum->count;
                    sum->lostMsec /= sum->count;
                }
            }
        }
    }
}

// How unevenly the combination holds the FPS limit, in FPS: min - max apart and the average away from the limit
static float fpstune_getUnevenness(const fpstune_stats_t* stats)
{
    float off = stats->fps - fpstune_limit;
    return stats->maxFps - stats->minFps + 2 * (off < 0 ? -off : off);
}

// The combination used from now on: of those that hold the limit about as evenly as the most even one, the one with
// the most FPS without a limit
static int fpstune_chooseCombination()
{
    float even = -1;

    for (int c = 0; c < fpstune_count; c++) {
        const fpstune_stats_t* limit = &fpstune_stats[c][FPSTUNE_MODE_LIMIT];
        if (limit->count && (even < 0 || fpstune_getUnevenness(limit) < even)) even = fpstune_getUnevenness(limit);
    }
    if (even < 0) {
        return 0;
    }
    int best = -1;
    for (int c = 0; c < fpstune_count; c++) {
        const fpstune_stats_t* limit = &fpstune_stats[c][FPSTUNE_MODE_LIMIT];
        if (!limit->count || fpstune_getUnevenness(limit) > even * (100 + FPSTUNE_EVEN_PERCENT) / 100 + FPSTUNE_EVEN_FPS) {
            continue;
        }
        if (best < 0 || fpstune_stats[c][FPSTUNE_MODE_FREE].fps > fpstune_stats[best][FPSTUNE_MODE_FREE].fps) {
            best = c;
        }
    }
    return best;
}

// "/com_priority 1"
static const char* fpstune_getCommand(int setting, int value)
{
    static char command[48];

    snprintf(command, sizeof(command), "/%s %i", fpstune_settings[setting].dvar, value);
    return command;
}

static const char* fpstune_getModeName(int mode)
{
    static char name[32];

    snprintf(name, sizeof(name), mode == FPSTUNE_MODE_LIMIT ? "with FPS limit %i" : "without FPS limit", fpstune_limit);
    return name;
}

// Hardware-accelerated GPU scheduling of Windows is not measured, it changes only after a restart of Windows: the player is told
// how to compare it with the other state. False when there is nothing to choose from.
static bool fpstune_getGpuSchedulingHint(char* line1, int size1, char* line2, int size2)
{
    int state = system_getGpuScheduling();

    if (state != SYSTEM_GPU_SCHEDULING_ON && state != SYSTEM_GPU_SCHEDULING_OFF) {
        return false;
    }
    bool on = state == SYSTEM_GPU_SCHEDULING_ON;
    snprintf(line1, size1, "GPU scheduling of Windows is %s (not tested here, it needs a restart). To compare it:", on ? "ON" : "OFF");
    snprintf(line2, size2, "turn it %s in Settings > System > Display > Graphics, restart the PC and run fpstune again.", on ? "OFF" : "ON");
    return true;
}

// All combinations are measured: chooses the value of every setting and uses it from now on
static void fpstune_finish()
{
    fpstune_computeStats();
    fpstune_finished = true;
    fpstune_restorable = false;

    Com_Printf("fpstune: all combinations in the order they were measured:\n");
    for (int i = 0; i < fpstune_count; i++) {
        const fpstune_stats_t* stats = fpstune_stats[fpstune_order[i]];
        Com_Printf("    limit %i: %6.1f FPS (min %4.0f, max %4.0f), stutter %6.2f ms/s | no limit %6.1f FPS | %s\n",
            fpstune_limit, stats[FPSTUNE_MODE_LIMIT].fps, stats[FPSTUNE_MODE_LIMIT].minFps, stats[FPSTUNE_MODE_LIMIT].maxFps,
            stats[FPSTUNE_MODE_LIMIT].lostMsec, stats[FPSTUNE_MODE_FREE].fps, fpstune_getCombinationName(fpstune_order[i]));
    }

    fpstune_best = fpstune_chooseCombination();
    Com_Printf("fpstune: the best combination: %s\n", fpstune_getCombinationName(fpstune_best));

    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_setting_t* setting = &fpstune_settings[s];

        setting->best = fpstune_getCombinationValue(fpstune_best, s);
        fpstune_setValue(s, setting->values[setting->best]);
        if (setting->best) fpstune_restorable = true;

        Com_Printf("fpstune: %s, average of the combinations with the value:\n", setting->title);
        for (int v = 0; v < setting->count; v++) {
            const fpstune_stats_t* stats = setting->stats[v];
            Com_Printf("    %-24s %-32s limit %i: %6.1f FPS (min %4.0f, max %4.0f) | no limit %6.1f FPS%s%s\n",
                fpstune_getCommand(s, setting->values[v]), fpstune_getValueName(s, setting->values[v]), fpstune_limit,
                stats[FPSTUNE_MODE_LIMIT].fps, stats[FPSTUNE_MODE_LIMIT].minFps, stats[FPSTUNE_MODE_LIMIT].maxFps,
                stats[FPSTUNE_MODE_FREE].fps, v ? "" : " | your setting", v == setting->best ? "  <-- used" : "");
        }
    }

    char hint1[128], hint2[128];
    if (fpstune_getGpuSchedulingHint(hint1, sizeof(hint1), hint2, sizeof(hint2))) {
        Com_Printf("fpstune: %s\nfpstune: %s\n", hint1, hint2);
    }
}

// Sets the resolution of the timer (com_timerResolutionValue), applied by timer_frame
static void fpstune_setTimerValue(float value)
{
    if (com_timerResolutionValue->value.decimal != value) {
        Dvar_SetFloat(com_timerResolutionValue, value);
    }
}

// Time one resolution of the sweep is measured: at least as long as a combination with the limit
static int fpstune_getSweepBlockMsec()
{
    return FPSTUNE_SWEEP_MS > fpstune_blockMsec[FPSTUNE_MODE_LIMIT] ? FPSTUNE_SWEEP_MS : fpstune_blockMsec[FPSTUNE_MODE_LIMIT];
}

// Starts the measurement of the resolution of the current position of the sweep
static void fpstune_startSweepBlock()
{
    memset(&fpstune_sweepBlocks[fpstune_sweepPosition], 0, sizeof(fpstune_block_t));
    fpstune_setTimerValue(fpstune_sweepValues[fpstune_sweepPosition]);
    fpstune_setMaxFps(fpstune_limit);
    fpstune_stateTicks = qpc_getTicks();
}

// Starts the sweep when the timer of the best combination is on: the resolutions of the list and the one of the player.
// False when there is nothing to measure.
static bool fpstune_startSweep()
{
    fpstune_sweepCount = 0;
    fpstune_sweepBest = -1;
    if (!com_timerResolution->value.boolean) {
        return false;
    }

    bool listed = false;
    for (int i = 0; i < FPSTUNE_SWEEP_LIST_COUNT; i++) {
        fpstune_sweepValues[fpstune_sweepCount++] = fpstune_sweepList[i];
        if (fpstune_sweepList[i] == fpstune_timerBefore) listed = true;
    }
    if (!listed) {
        fpstune_sweepValues[fpstune_sweepCount++] = fpstune_timerBefore;
    }
    memset(fpstune_sweepStats, 0, sizeof(fpstune_sweepStats));
    fpstune_sweepPosition = 0;
    fpstune_startSweepBlock();
    return true;
}

// The sweep is measured: the resolution used from now on. The one of the player stays when it holds the limit about as
// evenly as the most even one (the differences are small, so a measurement alone does not change it), else the most even.
static void fpstune_finishSweep()
{
    int even = -1, before = -1;

    fpstune_computeStats();
    Com_Printf("fpstune: resolutions of the timer with the best combination (com_timerResolutionValue):\n");
    for (int i = 0; i < fpstune_sweepCount; i++) {
        const fpstune_stats_t* stats = &fpstune_sweepStats[i];
        if (fpstune_sweepValues[i] == fpstune_timerBefore) before = i;
        if (!stats->count) {
            continue;
        }
        if (even < 0 || fpstune_getUnevenness(stats) < fpstune_getUnevenness(&fpstune_sweepStats[even])) even = i;
        Com_Printf("    %5g ms   limit %i: %6.1f FPS (min %4.0f, max %4.0f), unevenness %5.1f%s\n", fpstune_sweepValues[i], fpstune_limit,
            stats->fps, stats->minFps, stats->maxFps, fpstune_getUnevenness(stats), i == before ? " | your setting" : "");
    }

    fpstune_sweepBest = before;
    if (even >= 0 && (before < 0 || !fpstune_sweepStats[before].count || fpstune_getUnevenness(&fpstune_sweepStats[before]) >
        fpstune_getUnevenness(&fpstune_sweepStats[even]) * (100 + FPSTUNE_EVEN_PERCENT) / 100 + FPSTUNE_EVEN_FPS)) {
        fpstune_sweepBest = even;
    }
    float value = fpstune_sweepBest >= 0 ? fpstune_sweepValues[fpstune_sweepBest] : fpstune_timerBefore;
    fpstune_setTimerValue(value);
    fpstune_timerChanged = value != fpstune_timerBefore;
    if (fpstune_timerChanged) fpstune_restorable = true;
    Com_Printf("fpstune: the resolution of the timer used: %g ms%s\n", value, fpstune_timerChanged ? "" : " (your setting)");
}

// Seconds the rest of the measuring takes
static int fpstune_getTimeLeft()
{
    int msec = 0;

    for (int m = fpstune_mode; m < FPSTUNE_MODES; m++) {
        msec += (fpstune_count - (m == fpstune_mode ? fpstune_position : 0)) * fpstune_blockMsec[m];
    }
    // The sweep: not known before the best combination is, counted as if it ran
    if (fpstune_state == FPSTUNE_SWEEP) {
        msec += (fpstune_sweepCount - fpstune_sweepPosition) * fpstune_getSweepBlockMsec() - fpstune_getMsec(fpstune_stateTicks);
    } else {
        msec += FPSTUNE_SWEEP_LIST_COUNT * fpstune_getSweepBlockMsec();
    }
    if (fpstune_state == FPSTUNE_TESTING) msec -= fpstune_getMsec(fpstune_stateTicks);
    if (fpstune_state == FPSTUNE_WARMUP) msec += FPSTUNE_WARMUP_MS - fpstune_getMsec(fpstune_stateTicks);
    if (fpstune_state == FPSTUNE_LOADING) msec += FPSTUNE_WARMUP_MS;
    return msec > 0 ? (msec + 999) / 1000 : 0;
}

// Texts drawn on the screen: what is going on and the table of all settings and their values
static void fpstune_updateLines()
{
    bool result = fpstune_state == FPSTUNE_RESULT;
    bool testing = fpstune_state == FPSTUNE_TESTING;
    int combination = testing ? fpstune_order[fpstune_position] : -1;
    int changed = 0;
    fpstune_line_t* line;

    fpstune_lineCount = 0;
    fpstune_textTicks = qpc_getTicks();
    if (testing) {
        fpstune_computeStats();
    }
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        if (fpstune_finished && fpstune_settings[s].best) changed++;
    }
    if (result && fpstune_finished && fpstune_timerChanged) changed++;

    if (result) {
        fpstune_addLine(FPSTUNE_COLOR_TITLE, "FPS TUNE FINISHED");
        if (changed) {
            fpstune_addLine(FPSTUNE_COLOR_GOOD, "%i setting%s changed to a better one and saved to your config (the green rows).", changed, changed > 1 ? "s were" : " was");
        } else {
            fpstune_addLine(FPSTUNE_COLOR_GOOD, "Nothing was changed: your settings are already the best ones for this computer.");
        }
    } else {
        int left = fpstune_getTimeLeft();
        fpstune_progress = fpstune_totalSeconds > 0 ? 1.0f - (float)left / fpstune_totalSeconds : 0;
        fpstune_addLine(FPSTUNE_COLOR_TITLE, "FPS TUNE      %i:%02i left      do not touch the game      Cancel = stop", left / 60, left % 60);
        fpstune_addLine(FPSTUNE_COLOR_TEXT, "")->type = FPSTUNE_LINE_BAR;
        if (fpstune_state == FPSTUNE_LOADING) {
            fpstune_addLine(FPSTUNE_COLOR_ACTIVE, "Loading the map " FPSTUNE_MAP " ...");
            fpstune_addLine(FPSTUNE_COLOR_TEXT, "");
        } else if (fpstune_state == FPSTUNE_WARMUP) {
            fpstune_addLine(FPSTUNE_COLOR_ACTIVE, fpstune_sceneStep ? "Preparing the scene: %i bots and smoke ..." : "Waiting for the game to calm down ...", FPSTUNE_BOTS);
            fpstune_addLine(FPSTUNE_COLOR_TEXT, "");
        } else if (fpstune_state == FPSTUNE_SWEEP) {
            fpstune_computeStats();
            const fpstune_stats_t* stats = &fpstune_sweepStats[fpstune_sweepPosition];
            fpstune_addLine(FPSTUNE_COLOR_ACTIVE, "Timer resolution %i of %i, with FPS limit %i and the best combination:   %g ms", fpstune_sweepPosition + 1,
                fpstune_sweepCount, fpstune_limit, fpstune_sweepValues[fpstune_sweepPosition]);
            if (stats->count) {
                fpstune_addLine(FPSTUNE_COLOR_ACTIVE, "FPS now:   %.0f average,   %.0f min,   %.0f max", stats->fps, stats->minFps, stats->maxFps);
            } else {
                fpstune_addLine(FPSTUNE_COLOR_ACTIVE, "FPS now:   ...");
            }
        } else {
            const fpstune_stats_t* stats = &fpstune_stats[combination][fpstune_mode];
            fpstune_addLine(FPSTUNE_COLOR_ACTIVE, "Test %i of %i, %s:   %s", fpstune_mode * fpstune_count + fpstune_position + 1, fpstune_count * FPSTUNE_MODES, fpstune_getModeName(fpstune_mode), fpstune_getCombinationName(combination));
            if (stats->count) {
                fpstune_addLine(FPSTUNE_COLOR_ACTIVE, "FPS now:   %.0f average,   %.0f min,   %.0f max", stats->fps, stats->minFps, stats->maxFps);
            } else {
                fpstune_addLine(FPSTUNE_COLOR_ACTIVE, "FPS now:   ...");
            }
        }
    }
    fpstune_addLine(FPSTUNE_COLOR_TEXT, "");

    // Head of the table
    int tableStart = fpstune_lineCount;
    line = fpstune_addRow(FPSTUNE_COLOR_DIM);
    line->matrix = true;
    fpstune_setCell(line, FPSTUNE_CELL_NAME, "setting");
    fpstune_setCell(line, FPSTUNE_CELL_COMMAND, "command");

    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        const fpstune_setting_t* setting = &fpstune_settings[s];

        line = fpstune_addRow(FPSTUNE_COLOR_TITLE);
        fpstune_setCell(line, FPSTUNE_CELL_NAME, "%s", setting->title);
        if (setting->count < 2) {
            fpstune_setCell(line, FPSTUNE_CELL_NOTE, "nothing to choose from");
        }

        // In the order of the values of the cvar
        for (int value = 0; value < FPSTUNE_VALUES; value++) {
            int v = 0;
            while (v < setting->count && setting->values[v] != value) v++;
            if (v >= setting->count) {
                continue;
            }

            bool now = testing && fpstune_getCombinationValue(combination, s) == v;
            bool used = fpstune_finished && v == setting->best;
            bool measured = setting->stats[v][0].count || setting->stats[v][1].count;

            line = fpstune_addRow(now ? FPSTUNE_COLOR_ACTIVE : (used ? FPSTUNE_COLOR_GOOD : (measured ? FPSTUNE_COLOR_TEXT : FPSTUNE_COLOR_DIM)));
            line->marked = now || used;
            fpstune_setCell(line, FPSTUNE_CELL_NAME, "%s %s", now ? ">" : " ", fpstune_getValueName(s, value));
            fpstune_setCell(line, FPSTUNE_CELL_COMMAND, "%s", fpstune_getCommand(s, value));
            if (used) {
                fpstune_setCell(line, FPSTUNE_CELL_NOTE, v ? "<- BETTER, USED NOW" : "<- USED (your setting)");
            } else if (v == 0 && setting->count > 1) {
                fpstune_setCell(line, FPSTUNE_CELL_NOTE, fpstune_finished ? "(your setting before)" : (now ? "<- testing (your setting)" : "(your setting)"));
            } else if (now) {
                fpstune_setCell(line, FPSTUNE_CELL_NOTE, "<- testing");
            }
        }
    }

    // The texts under the table start under the matrix (its head and the rows of the sleep types and timers)
    int matrixLines = 2 + fpstune_settings[FPSTUNE_LIMITER].count * fpstune_settings[FPSTUNE_TIMER].count * FPSTUNE_MATRIX_LINES;
    while (fpstune_lineCount - tableStart < matrixLines && fpstune_lineCount < FPSTUNE_LINES) {
        fpstune_addLine(FPSTUNE_COLOR_TEXT, "");
    }

    fpstune_addLine(FPSTUNE_COLOR_TEXT, "");
    fpstune_addLine(FPSTUNE_COLOR_DIM, "Every combination is a cell of the matrix:  average FPS with FPS limit %i,  min - max with it (the slowest / fastest 1%% of the frames),", fpstune_limit);
    fpstune_addLine(FPSTUNE_COLOR_DIM, "average FPS without a limit.  Color = how evenly the limit is held (min - max close, average close to %i), green is best.", fpstune_limit);
    fpstune_addLine(FPSTUNE_COLOR_DIM, "Used = of the combinations about as even as the most even one, the one with the most FPS without a limit.");
    fpstune_addLine(FPSTUNE_COLOR_DIM, "White frame = testing now,  green = used now,  grey = your settings before.");

    // The sweep: 6 resolutions on a line with their unevenness
    if (fpstune_sweepCount) {
        fpstune_addLine(FPSTUNE_COLOR_TEXT, "");
        fpstune_addLine(FPSTUNE_COLOR_TITLE, "RESOLUTION OF THE TIMER (/com_timerResolutionValue) with the best combination:  unevenness of the FPS limit in FPS, lower is better");
        for (int first = 0; first < fpstune_sweepCount; first += 6) {
            char text[256];
            int length = 0;
            text[0] = '\0';
            for (int i = first; i < first + 6 && i < fpstune_sweepCount && length < (int)sizeof(text) - 1; i++) {
                const fpstune_stats_t* stats = &fpstune_sweepStats[i];
                const char* mark = i == fpstune_sweepBest ? "*" : (fpstune_state == FPSTUNE_SWEEP && i == fpstune_sweepPosition ? ">" : " ");
                if (stats->count) {
                    length += snprintf(text + length, sizeof(text) - length, "%s%4g ms %5.1f     ", mark, fpstune_sweepValues[i], fpstune_getUnevenness(stats));
                } else {
                    length += snprintf(text + length, sizeof(text) - length, "%s%4g ms   ...     ", mark, fpstune_sweepValues[i]);
                }
            }
            fpstune_addLine(FPSTUNE_COLOR_TEXT, "%s", text);
        }
        if (fpstune_sweepBest >= 0) {
            fpstune_addLine(FPSTUNE_COLOR_GOOD, fpstune_timerChanged ? "* %g ms  <- BETTER, USED NOW (before %g ms)" : "* %g ms  <- USED (your setting)",
                fpstune_sweepValues[fpstune_sweepBest], fpstune_timerBefore);
        }
    }
    if (result) {
        char hint1[128], hint2[128];
        if (fpstune_getGpuSchedulingHint(hint1, sizeof(hint1), hint2, sizeof(hint2))) {
            fpstune_addLine(FPSTUNE_COLOR_TEXT, "");
            fpstune_addLine(FPSTUNE_COLOR_TITLE, "%s", hint1);
            fpstune_addLine(FPSTUNE_COLOR_TITLE, "%s", hint2);
        }
        fpstune_addLine(FPSTUNE_COLOR_TEXT, "");
        fpstune_addLine(FPSTUNE_COLOR_TEXT, "The game is as before again (FPS limit, FPS counter). The buttons below:");
        line = fpstune_addRow(FPSTUNE_COLOR_ACTIVE);
        fpstune_setCell(line, FPSTUNE_CELL_NAME, changed ? "  Save" : "  Close");
        fpstune_setCell(line, FPSTUNE_CELL_COMMAND, changed ? "keep the new settings and leave the map" : "close this and leave the map");
        if (changed) {
            line = fpstune_addRow(FPSTUNE_COLOR_ACTIVE);
            fpstune_setCell(line, FPSTUNE_CELL_NAME, "  Restore");
            fpstune_setCell(line, FPSTUNE_CELL_COMMAND, "put your settings from before back and leave the map");
        }
        line = fpstune_addRow(FPSTUNE_COLOR_ACTIVE);
        fpstune_setCell(line, FPSTUNE_CELL_NAME, "  Run Again");
        fpstune_setCell(line, FPSTUNE_CELL_COMMAND, "measure again, starting from the settings used now");
        line = fpstune_addRow(FPSTUNE_COLOR_TEXT);
        fpstune_setCell(line, FPSTUNE_CELL_NAME, "  /fpstune reset");
        fpstune_setCell(line, FPSTUNE_CELL_COMMAND, "(console) set the defaults of the game (timer 0.5 ms, frame sleep of the game, priority normal, all processors)");
    }
}

// Starts the measurement of the combination of the current position
static void fpstune_startBlock()
{
    int combination = fpstune_order[fpstune_position];

    memset(&fpstune_blocks[combination][fpstune_mode], 0, sizeof(fpstune_block_t));
    fpstune_setCombination(combination);
    fpstune_setMaxFps(fpstune_mode == FPSTUNE_MODE_LIMIT ? fpstune_limit : 0);
    fpstune_stateTicks = qpc_getTicks();
    fpstune_updateLines();
}

// The measurement that runs is done: starts the next one - the next combination, then the sweep. False when all is measured.
static bool fpstune_startNextBlock()
{
    if (fpstune_state == FPSTUNE_SWEEP) {
        if (++fpstune_sweepPosition >= fpstune_sweepCount) {
            fpstune_finishSweep();
            return false;
        }
        fpstune_startSweepBlock();
        return true;
    }

    if (++fpstune_position >= fpstune_count) {
        fpstune_position = 0;
        fpstune_mode++;
    }
    if (fpstune_mode < FPSTUNE_MODES) {
        fpstune_startBlock();
        return true;
    }

    // The best combination is used; the resolutions of its timer are measured with it
    fpstune_finish();
    if (!fpstune_startSweep()) {
        return false;
    }
    fpstune_state = FPSTUNE_SWEEP;
    return true;
}

// Stops the tuning and puts the settings back as they were
static void fpstune_abort(const char* reason)
{
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        if (fpstune_settings[s].count) {
            fpstune_setValue(s, fpstune_settings[s].values[0]);
        }
    }
    if (fpstune_timerBefore > 0) {
        fpstune_setTimerValue(fpstune_timerBefore);
    }
    fpstune_sweepCount = 0;
    fpstune_timerChanged = false;
    fpstune_restoreGame();
    fpstune_finished = false;
    fpstune_state = FPSTUNE_RESULT;
    fpstune_stateTicks = qpc_getTicks();
    fpstune_lineCount = 0;
    fpstune_addLine(FPSTUNE_COLOR_BAD, "FPS TUNE STOPPED: %s", reason);
    fpstune_addLine(FPSTUNE_COLOR_TEXT, "The settings are as they were before.");
    Com_Printf("fpstune: stopped, %s. The settings are as they were before.\n", reason);
}

// Closes the result on the screen. The result of a finished tuning leaves the map too.
static void fpstune_close()
{
    if (fpstune_state != FPSTUNE_RESULT) {
        return;
    }
    fpstune_state = FPSTUNE_IDLE;
    if (fpstune_finished && clientState == CLIENT_STATE_ACTIVE && sv_running->value.boolean) {
        fpstune_removeScene(true);
        Cbuf_AddText("disconnect\n");
    } else {
        fpstune_removeScene(false);
    }
}

// True when the game runs its own server on the map and the player is in it.
// The listen server may load a fixed version of the map (mp_toujane_fix).
static bool fpstune_isInMap()
{
    return clientState == CLIENT_STATE_ACTIVE && sv_running->value.boolean && !demo_isPlaying &&
        !strncasecmp(Dvar_GetString("mapname"), FPSTUNE_MAP, strlen(FPSTUNE_MAP));
}

// True while the own server has the map and the player is in it or joins it, so also while the map loads again (the server
// keeps running then). The address is needed too: "connect" to another server leaves the own server running.
static bool fpstune_isOnMapServer()
{
    return clientState >= CLIENT_STATE_CONNECTING && clc_serverAddress.type == NA_LOOPBACK && sv_running->value.boolean &&
        !strncasecmp(Dvar_GetString("mapname"), FPSTUNE_MAP, strlen(FPSTUNE_MAP));
}

// The menu with the buttons over the game, while the player is in the map of the tuning. While it measures it is the
// only menu: the menus the server opens for a new player (server info, team) are closed, the player sees the game.
// With the result another menu the player opened (ESC) stays.
static void fpstune_updateMenu()
{
    int buttons = FPSTUNE_MENU_NONE;
    if (fpstune_isInMap()) {
        if (fpstune_state == FPSTUNE_WARMUP || fpstune_state == FPSTUNE_TESTING || fpstune_state == FPSTUNE_SWEEP) {
            buttons = FPSTUNE_MENU_RUNNING;
        } else if (fpstune_state == FPSTUNE_RESULT && fpstune_finished) {
            buttons = fpstune_restorable ? FPSTUNE_MENU_CHANGED : FPSTUNE_MENU_RESULT;
        }
    }
    if (ui_fpstune->value.integer != buttons) {
        Dvar_SetInt(ui_fpstune, buttons);
    }

    menuDef_t* focused = (cls_keyCatchers & KEYCATCH_UI) ? Menu_GetFocused(ui_displayContext) : NULL;
    bool open = focused && focused->window.name && !strcasecmp(focused->window.name, FPSTUNE_MENU);

    if (buttons == FPSTUNE_MENU_NONE) {
        if (open) {
            UI_SetActiveMenu(0);
        }
        return;
    }
    if (open || (focused && buttons != FPSTUNE_MENU_RUNNING)) {
        return;
    }
    if (cls_keyCatchers & KEYCATCH_UI) {
        UI_SetActiveMenu(0);
    }
    CL_SetKeyCatchers(cls_keyCatchers | KEYCATCH_UI);
    Menus_OpenByName(FPSTUNE_MENU, ui_displayContext);
}

// The tuning: the map is loaded, the scene is built, the combinations are measured, the result is shown
static void fpstune_frameState()
{
    if (fpstune_state == FPSTUNE_IDLE) {
        return;
    }

    // The start of the frame, when the FPS limit let it go (see the comment on the top)
    LONGLONG now = frame_limiter_getFrameStart();
    if (!now) now = qpc_getTicks();
    LONGLONG last = fpstune_lastTicks;
    int msec = (int)qpc_ticksToMsec(now - fpstune_stateTicks);
    fpstune_lastTicks = now;

    switch (fpstune_state) {
        case FPSTUNE_LOADING:
            if (fpstune_isOnMapServer()) {
                fpstune_mapStarted = true;
            } else if (fpstune_mapStarted) {
                fpstune_abort("the game left the map");
                break;
            }
            if (!fpstune_isInMap()) {
                fpstune_mapLoading = false;     // the old game is left
            }
            if (fpstune_isInMap() && !fpstune_mapLoading) {
                fpstune_state = FPSTUNE_WARMUP;
                fpstune_stateTicks = now;
                fpstune_sceneStep = 0;
            } else if (msec >= FPSTUNE_LOAD_TIMEOUT_MS) {
                fpstune_abort("the map " FPSTUNE_MAP " could not be started");
            }
            break;

        case FPSTUNE_WARMUP:
            if (!fpstune_isOnMapServer()) {
                fpstune_abort("the game left the map");
            } else if (!fpstune_isInMap()) {
                // The map is loading again (the listen server loads the map of zPAM after the plain one): the scene is built again
                fpstune_state = FPSTUNE_LOADING;
                fpstune_stateTicks = now;
                fpstune_sceneStep = 0;
            } else if (msec >= FPSTUNE_WARMUP_MS) {
                fpstune_state = FPSTUNE_TESTING;
                fpstune_position = 0;
                fpstune_startBlock();
            } else {
                fpstune_prepareGame();
                fpstune_updateScene(msec);
            }
            break;

        case FPSTUNE_TESTING:
        case FPSTUNE_SWEEP: {
            bool sweep = fpstune_state == FPSTUNE_SWEEP;
            fpstune_block_t* block = sweep ? &fpstune_sweepBlocks[fpstune_sweepPosition] : &fpstune_blocks[fpstune_order[fpstune_position]][fpstune_mode];
            int settle = FPSTUNE_SETTLE_MS;

            if (!fpstune_isInMap()) {
                fpstune_abort("the game left the map");
                break;
            }
            fpstune_updateScene(FPSTUNE_WARMUP_MS);

            // The frames around a frame of the own server are not counted (see the comment on the top)
            if (svs_time != fpstune_serverTime) {
                fpstune_serverTime = svs_time;
                fpstune_serverFrames = FPSTUNE_SERVER_FRAMES;
            }
            bool serverFrame = fpstune_serverFrames > 0;
            if (serverFrame) fpstune_serverFrames--;

            if (msec >= settle && !serverFrame) {
                int usec = (int)qpc_ticksToUsec(now - last);
                // The first frame of the measurement started before it
                if (msec - usec / 1000 >= settle) {
                    fpstune_addFrame(block, usec);
                }
            }
            if (msec >= (sweep ? fpstune_getSweepBlockMsec() : fpstune_blockMsec[fpstune_mode])) {
                if (!fpstune_startNextBlock()) {
                    fpstune_restoreGame();
                    fpstune_state = FPSTUNE_RESULT;
                    fpstune_stateTicks = now;
                    fpstune_updateLines();
                    Com_Printf("fpstune: finished. %s\n", fpstune_lines[1].text);
                    Com_Printf("fpstune: enter \"fpstune\" to leave the map%s, \"fpstune reset\" to set the defaults of the game.\n",
                        fpstune_restorable ? ", \"fpstune restore\" to put your settings from before back" : "");
                }
            }
            break;
        }

        case FPSTUNE_RESULT:
            // The result of a finished tuning stays until the player closes it or leaves the map, the message of a
            // stopped one FPSTUNE_STOPPED_MS (also when it stopped because the game left the map)
            if (fpstune_finished ? !fpstune_isInMap() : msec >= FPSTUNE_STOPPED_MS) {
                fpstune_state = FPSTUNE_IDLE;
                fpstune_removeScene(!fpstune_isInMap());
            }
            return;
    }

    if (fpstune_state != FPSTUNE_RESULT && qpc_ticksToMsec(now - fpstune_textTicks) >= FPSTUNE_TEXT_MS) {
        fpstune_updateLines();
    }
}

// The zPAM server of the tuning changed an FPS limit it does not allow (competitive_frame), also when the tuning was
// stopped. It is put back when such a limit is allowed again: the player left the map.
static void fpstune_restorePlayerMaxFps()
{
    if (fpstune_playerMaxFps < 0 || clientState != CLIENT_STATE_DISCONNECTED ||
        (fpstune_state != FPSTUNE_IDLE && fpstune_state != FPSTUNE_RESULT)) {
        return;
    }
    dvar_t* dvar = Dvar_GetDvarByName("com_maxfps");
    if (fpstune_playerMaxFps < dvar->limits.integer.min || fpstune_playerMaxFps > dvar->limits.integer.max) {
        return;
    }
    // Another value was chosen by the player meanwhile
    if (dvar->value.integer == FPSTUNE_LIMIT_MAX) {
        Dvar_SetInt(dvar, fpstune_playerMaxFps);
    }
    fpstune_playerMaxFps = -1;
}

/** True from the start of the tuning until it ends or is stopped: the cvars have test values, the config is not written. */
bool fpstune_isRunning()
{
    return fpstune_state != FPSTUNE_IDLE && fpstune_state != FPSTUNE_RESULT;
}

/** Called every frame on frame start. */
void fpstune_frame()
{
    fpstune_restorePlayerMaxFps();

    // The menu also when the tuning ended (it is closed)
    if (fpstune_state != FPSTUNE_IDLE || (ui_fpstune && ui_fpstune->value.integer != FPSTUNE_MENU_NONE)) {
        fpstune_frameState();
        fpstune_updateMenu();
    }
}

// Matrix of all combinations: a row for every sleep type and timer, a column for every priority and processor choice
typedef struct {
    int rows[FPSTUNE_VALUES * FPSTUNE_VALUES][2];   // value indexes of FPSTUNE_LIMITER, FPSTUNE_TIMER
    int columns[FPSTUNE_VALUES * FPSTUNE_VALUES][2];// value indexes of FPSTUNE_PRIORITY, FPSTUNE_AFFINITY
    int rowCount;
    int columnCount;
    float labelWidth;
    float cellWidth;
    float width;
} fpstune_matrix_t;

// Rows and columns of the matrix in the order of the values of the cvars, and its size with the text scale
static void fpstune_layoutMatrix(fpstune_matrix_t* matrix, float scale, float k)
{
    matrix->rowCount = matrix->columnCount = 0;
    matrix->labelWidth = UI_TextWidth("processors", INT_MAX, fontConsole, scale);
    matrix->cellWidth = UI_TextWidth("999 - 999", INT_MAX, fontConsole, scale);

    for (int a = 0; a < FPSTUNE_VALUES; a++) {
        int valueA = fpstune_getValueIndex(FPSTUNE_LIMITER, a);
        for (int b = 0; b < FPSTUNE_VALUES && valueA >= 0; b++) {
            int valueB = fpstune_getValueIndex(FPSTUNE_TIMER, b);
            if (valueB < 0) continue;
            matrix->rows[matrix->rowCount][0] = valueA;
            matrix->rows[matrix->rowCount][1] = valueB;
            matrix->rowCount++;
            float w = UI_TextWidth(fpstune_getValueName(FPSTUNE_LIMITER, a), INT_MAX, fontConsole, scale);
            if (w > matrix->labelWidth) matrix->labelWidth = w;
        }
    }
    for (int a = 0; a < FPSTUNE_VALUES; a++) {
        int valueA = fpstune_getValueIndex(FPSTUNE_PRIORITY, a);
        for (int b = 0; b < FPSTUNE_VALUES && valueA >= 0; b++) {
            int valueB = fpstune_getValueIndex(FPSTUNE_AFFINITY, b);
            if (valueB < 0) continue;
            matrix->columns[matrix->columnCount][0] = valueA;
            matrix->columns[matrix->columnCount][1] = valueB;
            matrix->columnCount++;
            float w = UI_TextWidth(fpstune_getShortName(FPSTUNE_AFFINITY, b), INT_MAX, fontConsole, scale);
            if (w > matrix->cellWidth) matrix->cellWidth = w;
        }
    }
    matrix->cellWidth += 6 * k;
    matrix->labelWidth += 8 * k;
    matrix->width = matrix->labelWidth + matrix->columnCount * matrix->cellWidth;
}

// Combination of a cell of the matrix
static int fpstune_getMatrixCombination(const fpstune_matrix_t* matrix, int row, int column)
{
    return matrix->rows[row][0] * fpstune_getStep(FPSTUNE_LIMITER) + matrix->rows[row][1] * fpstune_getStep(FPSTUNE_TIMER) +
        matrix->columns[column][0] * fpstune_getStep(FPSTUNE_PRIORITY) + matrix->columns[column][1] * fpstune_getStep(FPSTUNE_AFFINITY);
}

// Color of the unevenness in the matrix: green - yellow - red
static void fpstune_getHeatColor(float unevenness, float* color)
{
    float t = logf(1.0f + (unevenness > 0 ? unevenness : 0)) / logf(1.0f + FPSTUNE_MATRIX_HEAT_FPS);
    if (t > 1) t = 1;

    if (t < 0.5f) {
        t *= 2;
        color[0] = 0.2f + 0.65f * t;
        color[1] = 0.7f;
    } else {
        t = (t - 0.5f) * 2;
        color[0] = 0.85f;
        color[1] = 0.7f - 0.5f * t;
    }
    color[2] = 0.15f;
    color[3] = 0.45f;
}

// Frame around a rectangle, in screen pixels
static void fpstune_drawFrame(float x, float y, float w, float h, float size, const float* color)
{
    R_AddCmdDrawStretchPic(x, y, w, size, 0, 0, 0, 0, color, shaderWhite);
    R_AddCmdDrawStretchPic(x, y + h - size, w, size, 0, 0, 0, 0, color, shaderWhite);
    R_AddCmdDrawStretchPic(x, y, size, h, 0, 0, 0, 0, color, shaderWhite);
    R_AddCmdDrawStretchPic(x + w - size, y, size, h, 0, 0, 0, 0, color, shaderWhite);
}

/** Draws the state of the tuning in the left top corner of the screen. */
void fpstune_draw()
{
    static float colorBackground[4] = { 0.0f, 0.0f, 0.0f, 0.88f };
    static float colorBar[4] = { 1.0f, 0.8f, 0.3f, 1.0f };
    static float colorBarBack[4] = { 1.0f, 1.0f, 1.0f, 0.15f };
    static float colorBand[4] = { 1.0f, 1.0f, 1.0f, 0.05f };
    static float colorMarked[4] = { 1.0f, 1.0f, 1.0f, 0.09f };
    static float colorBefore[4] = { 0.6f, 0.6f, 0.6f, 1.0f };
    static float colors[FPSTUNE_COLORS][4] = {
        { 0.85f, 0.85f, 0.85f, 1.0f },
        { 1.0f, 0.8f, 0.3f, 1.0f },
        { 0.55f, 0.55f, 0.55f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 0.4f, 1.0f, 0.4f, 1.0f },
        { 1.0f, 0.4f, 0.35f, 1.0f },
    };
    const float baseScale = 0.1425f;
    const float left = 8, top = 70, padding = 6;     // under the console lines of the top

    if (fpstune_state == FPSTUNE_IDLE || !fpstune_lineCount) {
        return;
    }

    // Units of the 640x480 screen from the left top viewable edge
    float fullX = 0, fullY = 0, fullW = 640, fullH = 480;
    CalcScreenPlacement(&fullX, &fullY, &fullW, &fullH, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_FULLSCREEN);
    float unit = fullH / 480.0f;
    float available = fullW / unit - (left + padding) * 2;

    // The matrix is right of the table, from the head of the table on
    int firstRow = -1, lastRow = -1;
    for (int i = 0; i < fpstune_lineCount && firstRow < 0; i++) {
        if (fpstune_lines[i].matrix) firstRow = lastRow = i;
    }
    while (firstRow >= 0 && lastRow + 1 < fpstune_lineCount && fpstune_lines[lastRow + 1].type == FPSTUNE_LINE_ROW) {
        lastRow++;
    }
    bool matrixShown = firstRow >= 0 && fpstune_count > 0;
    fpstune_matrix_t matrix;

    // Columns of the table and the matrix: the same size the whole time (they do not depend on what is measured or noted).
    // The text is made smaller when they do not fit the screen; the texts over the whole width may run over it.
    static const char* notes[] = { "<- BETTER, USED NOW", "<- USED (your setting)", "(your setting before)", "<- testing (your setting)",
        "(your setting)", "<- testing", "nothing to choose from" };
    float scale = baseScale;
    float columnX[FPSTUNE_CELLS], columnWidth[FPSTUNE_CELLS];
    float width = 0, matrixX = 0;
    for (int pass = 0; pass < 2; pass++) {
        float k = scale / baseScale;
        float x = 0;

        for (int c = 0; c < FPSTUNE_CELLS; c++) {
            columnWidth[c] = 0;
        }
        // The names and the commands of the values (the titles of the settings run over the commands)
        for (int i = firstRow; i <= lastRow && firstRow >= 0; i++) {
            const fpstune_line_t* line = &fpstune_lines[i];
            if (!line->cells[FPSTUNE_CELL_COMMAND][0]) {
                continue;
            }
            for (int c = FPSTUNE_CELL_NAME; c <= FPSTUNE_CELL_COMMAND; c++) {
                float w = UI_TextWidth(line->cells[c], INT_MAX, fontConsole, scale);
                if (w > columnWidth[c]) columnWidth[c] = w;
            }
        }
        for (int i = 0; i < (int)(sizeof(notes) / sizeof(notes[0])); i++) {
            float w = UI_TextWidth(notes[i], INT_MAX, fontConsole, scale);
            if (w > columnWidth[FPSTUNE_CELL_NOTE]) columnWidth[FPSTUNE_CELL_NOTE] = w;
        }
        for (int c = 0; c < FPSTUNE_CELLS; c++) {
            x += (c == 0 ? 0 : 14) * k;
            columnX[c] = x;
            x += columnWidth[c];
        }
        width = x;
        if (matrixShown) {
            fpstune_layoutMatrix(&matrix, scale, k);
            matrixX = x + 24 * k;
            width = matrixX + matrix.width;
        }
        if (pass || width <= available || width <= 0) {
            break;
        }
        scale *= available / width;
    }
    float k = scale / baseScale;

    // The background over the whole width of the screen, the same for every text
    float lineHeight = UI_TextHeight(fontConsole, scale) + 2.0f;
    float boxX = fullX, boxY = fullY + top * unit;
    float rowWidth = fullW / unit - left * 2 - padding;    // marked rows and the progress bar
    int boxLines = fpstune_lineCount;
    if (matrixShown && firstRow + 2 + matrix.rowCount * FPSTUNE_MATRIX_LINES > boxLines) boxLines = firstRow + 2 + matrix.rowCount * FPSTUNE_MATRIX_LINES;
    R_AddCmdDrawStretchPic(boxX, boxY, fullW, (boxLines * lineHeight + padding * 2) * unit, 0, 0, 0, 0, colorBackground, shaderWhite);

    for (int i = 0; i < fpstune_lineCount; i++) {
        const fpstune_line_t* line = &fpstune_lines[i];
        float textY = top + padding + (i + 1) * lineHeight - 2;
        float rowY = boxY + (padding + i * lineHeight) * unit;
        float rowX = fullX + (left + padding * 0.5f) * unit;

        if (line->marked) {
            // Only under the table, not under the matrix
            float w = matrixShown && i >= firstRow && i <= lastRow ? matrixX - 12 * k + padding : rowWidth + padding;
            R_AddCmdDrawStretchPic(rowX, rowY, w * unit, lineHeight * unit, 0, 0, 0, 0, colorMarked, shaderWhite);
        }
        switch (line->type) {
            case FPSTUNE_LINE_TEXT:
                UI_DrawText(line->text, INT_MAX, fontConsole, left + padding, textY, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, scale, colors[line->color], TEXT_STYLE_NORMAL);
                break;

            case FPSTUNE_LINE_BAR: {
                float progress = fpstune_progress < 0 ? 0 : (fpstune_progress > 1 ? 1 : fpstune_progress);
                float y = rowY + lineHeight * 0.3f * unit;
                float barX = fullX + (left + padding) * unit;
                R_AddCmdDrawStretchPic(barX, y, (rowWidth - padding) * unit, lineHeight * 0.4f * unit, 0, 0, 0, 0, colorBarBack, shaderWhite);
                R_AddCmdDrawStretchPic(barX, y, (rowWidth - padding) * progress * unit, lineHeight * 0.4f * unit, 0, 0, 0, 0, colorBar, shaderWhite);
                break;
            }

            default:
                for (int c = 0; c < FPSTUNE_CELLS; c++) {
                    if (!line->cells[c][0]) {
                        continue;
                    }
                    UI_DrawText(line->cells[c], INT_MAX, fontConsole, left + padding + columnX[c], textY, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, scale, colors[line->color], TEXT_STYLE_NORMAL);
                }
                break;
        }
    }

    if (!matrixShown) {
        return;
    }

    // Matrix: 2 lines of the head (priority, processors), then FPSTUNE_MATRIX_LINES for every row: average and min - max
    // with the limit, average without it; the color is how evenly the limit is held
    float x0 = left + padding + matrixX;                // label column, units
    float cellsX = x0 + matrix.labelWidth;
    int testing = fpstune_state == FPSTUNE_TESTING ? fpstune_order[fpstune_position] : -1;
    int used = fpstune_finished ? fpstune_best : -1;    // combination used from now on

    for (int h = 0; h < 2; h++) {
        float textY = top + padding + (firstRow + h + 1) * lineHeight - 2;
        UI_DrawText(h ? "processors" : "priority", INT_MAX, fontConsole, x0, textY, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, scale, colors[FPSTUNE_COLOR_DIM], TEXT_STYLE_NORMAL);
        for (int c = 0; c < matrix.columnCount; c++) {
            int setting = h ? FPSTUNE_AFFINITY : FPSTUNE_PRIORITY;
            int value = fpstune_settings[setting].values[matrix.columns[c][h]];
            // The priority once over all its columns
            int span = 1;
            if (!h) {
                if (c && matrix.columns[c - 1][0] == matrix.columns[c][0]) continue;
                while (c + span < matrix.columnCount && matrix.columns[c + span][0] == matrix.columns[c][0]) span++;
            }
            const char* text = fpstune_getShortName(setting, value);
            float w = UI_TextWidth(text, INT_MAX, fontConsole, scale);
            UI_DrawText(text, INT_MAX, fontConsole, cellsX + c * matrix.cellWidth + (span * matrix.cellWidth - w) / 2, textY,
                HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, scale, colors[h ? FPSTUNE_COLOR_DIM : FPSTUNE_COLOR_TITLE], TEXT_STYLE_NORMAL);
        }
    }

    for (int r = 0; r < matrix.rowCount; r++) {
        int line = firstRow + 2 + r * FPSTUNE_MATRIX_LINES;
        float textY = top + padding + (line + 1) * lineHeight - 2;
        int sleep = fpstune_settings[FPSTUNE_LIMITER].values[matrix.rows[r][0]];
        int timer = fpstune_settings[FPSTUNE_TIMER].values[matrix.rows[r][1]];

        UI_DrawText(fpstune_getValueName(FPSTUNE_LIMITER, sleep), INT_MAX, fontConsole, x0, textY, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP,
            scale, colors[FPSTUNE_COLOR_TEXT], TEXT_STYLE_NORMAL);
        UI_DrawText(va("timer %s", fpstune_getValueName(FPSTUNE_TIMER, timer)), INT_MAX, fontConsole, x0, textY + lineHeight, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP,
            scale, colors[FPSTUNE_COLOR_DIM], TEXT_STYLE_NORMAL);

        for (int c = 0; c < matrix.columnCount; c++) {
            int combination = fpstune_getMatrixCombination(&matrix, r, c);
            const fpstune_stats_t* limit = &fpstune_stats[combination][FPSTUNE_MODE_LIMIT];
            const fpstune_stats_t* noLimit = &fpstune_stats[combination][FPSTUNE_MODE_FREE];
            float cellX = fullX + (cellsX + c * matrix.cellWidth + 1) * unit;
            float cellY = boxY + (padding + line * lineHeight + 0.5f) * unit;
            float cellW = (matrix.cellWidth - 2) * unit, cellH = (lineHeight * FPSTUNE_MATRIX_LINES - 1) * unit;
            float heat[4];

            if (limit->count) {
                fpstune_getHeatColor(fpstune_getUnevenness(limit), heat);
                R_AddCmdDrawStretchPic(cellX, cellY, cellW, cellH, 0, 0, 0, 0, heat, shaderWhite);
            } else {
                R_AddCmdDrawStretchPic(cellX, cellY, cellW, cellH, 0, 0, 0, 0, colorBand, shaderWhite);
            }
            if (combination == testing) {
                fpstune_drawFrame(cellX, cellY, cellW, cellH, unit, colors[FPSTUNE_COLOR_ACTIVE]);
            } else if (combination == used) {
                fpstune_drawFrame(cellX, cellY, cellW, cellH, unit, colors[FPSTUNE_COLOR_GOOD]);
            } else if (combination == 0 && fpstune_finished) {
                fpstune_drawFrame(cellX, cellY, cellW, cellH, unit, colorBefore);
            }

            // Every line ends at the right edge of its usual text centered in the cell: the digits are under each other
            static const char* templates[FPSTUNE_MATRIX_LINES] = { "250.0", "999 - 999", "999" };
            for (int part = 0; part < FPSTUNE_MATRIX_LINES; part++) {
                const char* text = "";
                if (part == 0 && limit->count) text = va("%.1f", limit->fps);
                if (part == 1 && limit->count) text = va("%.0f - %.0f", limit->minFps, limit->maxFps);
                if (part == 2 && noLimit->count) text = va("%.0f", noLimit->fps);
                if (!text[0]) continue;
                float w = UI_TextWidth(text, INT_MAX, fontConsole, scale);
                float end = cellsX + c * matrix.cellWidth + (matrix.cellWidth + UI_TextWidth(templates[part], INT_MAX, fontConsole, scale)) / 2;
                UI_DrawText(text, INT_MAX, fontConsole, end - w, textY + part * lineHeight,
                    HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, scale, colors[part == 2 ? FPSTUNE_COLOR_DIM : FPSTUNE_COLOR_ACTIVE], TEXT_STYLE_NORMAL);
            }
        }
    }
}

// "com_timerResolution 1, com_frameSleepType 0, ..." with the current values
static const char* fpstune_getDvarsText()
{
    static char text[200];

    snprintf(text, sizeof(text), "com_timerResolution %i, com_timerResolutionValue %g, com_frameSleepType %i, com_priority %i, com_affinity %i",
        fpstune_getValue(FPSTUNE_TIMER), com_timerResolutionValue->value.decimal, fpstune_getValue(FPSTUNE_LIMITER),
        fpstune_getValue(FPSTUNE_PRIORITY), fpstune_getValue(FPSTUNE_AFFINITY));
    return text;
}

// Fills the values to measure: the current one first, then the other ones the computer has
static void fpstune_addSetting(int index, const char* name, const char* title, const char* dvar, int count)
{
    fpstune_setting_t* setting = &fpstune_settings[index];

    memset(setting, 0, sizeof(*setting));
    setting->name = name;
    setting->title = title;
    setting->dvar = dvar;
    setting->values[setting->count++] = fpstune_getValue(index);
    for (int value = 0; value < count && setting->count < FPSTUNE_VALUES; value++) {
        if (value == setting->values[0] || (index == FPSTUNE_AFFINITY && !affinity_isAvailable(value))) {
            continue;
        }
        setting->values[setting->count++] = value;
    }
}

// Console command "fpstune": starts / stops the tuning, "restore" and "reset" the settings
static void fpstune_cmdFpstune()
{
    const char* argument = Cmd_Argc() >= 2 ? Cmd_Argv(1) : "";
    bool running = fpstune_state != FPSTUNE_IDLE && fpstune_state != FPSTUNE_RESULT;

    if (!strcasecmp(argument, "reset")) {
        if (running) {
            fpstune_abort("the command fpstune was entered again");
        }
        fpstune_setValue(FPSTUNE_TIMER, 1);
        fpstune_setValue(FPSTUNE_LIMITER, FRAME_LIMITER_GAME);
        fpstune_setValue(FPSTUNE_PRIORITY, AFFINITY_PRIORITY_START);
        fpstune_setValue(FPSTUNE_AFFINITY, AFFINITY_ALL);
        fpstune_setTimerValue(com_timerResolutionValue->defaultValue.decimal);
        fpstune_restorable = false;
        fpstune_close();
        Com_Printf("fpstune: the default settings are back (%s).\n", fpstune_getDvarsText());
        return;
    }
    if (!strcasecmp(argument, "restore")) {
        if (running) {
            fpstune_abort("the command fpstune was entered again");
        } else if (!fpstune_restorable) {
            Com_Printf("fpstune: nothing to restore, the last tuning did not change the settings.\n");
        } else {
            for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
                fpstune_setValue(s, fpstune_settings[s].values[0]);
            }
            fpstune_setTimerValue(fpstune_timerBefore);
            fpstune_restorable = false;
            Com_Printf("fpstune: your settings from before the tuning are back (%s).\n", fpstune_getDvarsText());
        }
        fpstune_close();
        return;
    }
    // Cancel of the menu: stops it, the settings are put back, the map is left
    if (!strcasecmp(argument, "cancel")) {
        if (running) {
            fpstune_abort("cancelled");
        }
        if (fpstune_state == FPSTUNE_RESULT) {
            bool inMap = fpstune_isInMap();
            fpstune_state = FPSTUNE_IDLE;
            fpstune_removeScene(inMap);
            if (inMap) {
                Cbuf_AddText("disconnect\n");
            }
        }
        return;
    }
    bool again = !strcasecmp(argument, "again");
    if (argument[0] && !again) {
        Com_Printf("Usage: fpstune          - starts the tuning (stops it while it runs, closes its result)\n"
                   "       fpstune restore  - puts the settings from before the last tuning back\n"
                   "       fpstune reset    - sets the defaults of the game\n"
                   "       fpstune again    - starts the tuning again (the settings used now are the ones before)\n"
                   "       fpstune cancel   - stops the tuning, puts the settings back and leaves the map\n");
        return;
    }
    if (running && !again) {
        fpstune_abort("the command fpstune was entered again");
        return;
    }
    // The result of a finished tuning is on the screen: closed, the settings stay
    if (fpstune_state == FPSTUNE_RESULT && fpstune_finished && !again) {
        fpstune_close();
        Com_Printf("fpstune: closed, the settings stay (%s).\n", fpstune_getDvarsText());
        return;
    }
    // Run Again: the map is loaded again below, the scene is built again
    if (again) {
        if (running) {
            // The cvars of the player are put back by commands: started when they are done, they are saved again below
            fpstune_abort("started again");
            Cbuf_AddText("fpstune again\n");
            return;
        }
        fpstune_state = FPSTUNE_IDLE;
        fpstune_removeScene(true);
    }
    if (Dvar_GetString("fs_game")[0]) {
        Com_Printf("fpstune: a mod is loaded (fs_game %s). Start the game without mods and run fpstune again.\n", Dvar_GetString("fs_game"));
        return;
    }
    fpstune_close();    // message of a stopped tuning

    fpstune_addSetting(FPSTUNE_TIMER, "timer ", "TIMER OF WINDOWS", "com_timerResolution", 2);
    fpstune_addSetting(FPSTUNE_LIMITER, "sleep ", "FRAME SLEEP OF THE FPS LIMIT", "com_frameSleepType", FRAME_LIMITER_COUNT);
    fpstune_addSetting(FPSTUNE_PRIORITY, "priority ", "PRIORITY OF THE GAME", "com_priority", AFFINITY_PRIORITY_COUNT);
    fpstune_addSetting(FPSTUNE_AFFINITY, "", "PROCESSORS THE GAME RUNS ON", "com_affinity", AFFINITY_COUNT);

    // The FPS limit the player plays with, the one of a match when there is none
    fpstune_limit = Dvar_GetInt("com_maxfps");
    if (fpstune_limit < FPSTUNE_LIMIT_MIN || fpstune_limit > FPSTUNE_LIMIT_MAX) {
        fpstune_playerMaxFps = fpstune_limit;
        fpstune_limit = FPSTUNE_LIMIT_MAX;
    }

    // Every combination once, in the order of the matrix: its rows (sleep type, timer), in a row its columns (priority,
    // processors), each in the order of the values of the cvar
    static const int matrixOrder[FPSTUNE_SETTINGS] = { FPSTUNE_LIMITER, FPSTUNE_TIMER, FPSTUNE_PRIORITY, FPSTUNE_AFFINITY };
    fpstune_count = 0;
    for (int value = 0; value < FPSTUNE_VALUES * FPSTUNE_VALUES * FPSTUNE_VALUES * FPSTUNE_VALUES; value++) {
        int combination = 0, rest = value;
        for (int i = FPSTUNE_SETTINGS - 1; i >= 0 && combination >= 0; i--) {
            int v = fpstune_getValueIndex(matrixOrder[i], rest % FPSTUNE_VALUES);
            rest /= FPSTUNE_VALUES;
            combination = v < 0 ? -1 : combination + v * fpstune_getStep(matrixOrder[i]);
        }
        if (combination >= 0 && fpstune_count < FPSTUNE_COMBINATIONS) {
            fpstune_order[fpstune_count++] = combination;
        }
    }
    int blockMsec = FPSTUNE_TOTAL_MS / (fpstune_count * FPSTUNE_MODES);
    if (blockMsec < FPSTUNE_BLOCK_MIN_MS / FPSTUNE_MODES) blockMsec = FPSTUNE_BLOCK_MIN_MS / FPSTUNE_MODES;
    if (blockMsec > FPSTUNE_BLOCK_MAX_MS / FPSTUNE_MODES) blockMsec = FPSTUNE_BLOCK_MAX_MS / FPSTUNE_MODES;
    // With the FPS limit only fpstune_limit - 60 frames in a second are counted: 65 with the limit 125
    int limitMsec = FPSTUNE_SETTLE_MS + FPSTUNE_LIMIT_FRAMES * 1000 / (fpstune_limit - FPSTUNE_SERVER_FRAMES * FPSTUNE_SERVER_FPS);
    fpstune_blockMsec[FPSTUNE_MODE_FREE] = blockMsec;
    fpstune_blockMsec[FPSTUNE_MODE_LIMIT] = blockMsec > limitMsec ? blockMsec : limitMsec;
    memset(fpstune_blocks, 0, sizeof(fpstune_blocks));
    memset(fpstune_stats, 0, sizeof(fpstune_stats));

    fpstune_timerBefore = com_timerResolutionValue->value.decimal;
    fpstune_timerChanged = false;
    fpstune_sweepCount = 0;
    fpstune_sweepBest = -1;
    fpstune_position = 0;
    fpstune_mode = 0;
    fpstune_best = 0;
    fpstune_serverTime = 0;
    fpstune_serverFrames = 0;
    fpstune_finished = false;
    fpstune_restorable = false;
    fpstune_mapStarted = false;
    fpstune_state = FPSTUNE_LOADING;
    fpstune_stateTicks = fpstune_lastTicks = qpc_getTicks();
    fpstune_totalSeconds = fpstune_getTimeLeft();

    // Always loaded again: the same scene every time. The game type and the number of players are put back at the end.
    fpstune_mapLoading = fpstune_isInMap();
    fpstune_sceneStep = 0;
    // Both are latched: after a tuning the value is still the one of the tuning, the player's one waits for the next map.
    snprintf(fpstune_gameType, sizeof(fpstune_gameType), "%s", Dvar_GetDvarByName("g_gametype")->latchedValue.string);
    fpstune_gameClients = 0;
    int clients = Dvar_GetDvarByName("sv_maxclients")->latchedValue.integer;
    if (clients < FPSTUNE_CLIENTS) {
        fpstune_gameClients = clients;
        Cbuf_AddText(va("set sv_maxclients %i\n", FPSTUNE_CLIENTS));
    }
    Cbuf_AddText("set g_gametype " FPSTUNE_GAMETYPE "\nmap " FPSTUNE_MAP "\n");

    fpstune_updateLines();
    Com_Printf("fpstune: started, %i combinations without an FPS limit and with the limit %i, it takes %i seconds after the map is loaded.\n"
        "Do not touch the game and do not start other programs meanwhile. Enter the command fpstune again to stop it.\n",
        fpstune_count, fpstune_limit, fpstune_totalSeconds);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void fpstune_init()
{
    Cmd_AddCommand("fpstune", fpstune_cmdFpstune);
    ui_fpstune = Dvar_RegisterInt("ui_fpstune", FPSTUNE_MENU_NONE, FPSTUNE_MENU_NONE, FPSTUNE_MENU_CHANGED, (enum dvarFlags_e)0);
}

/** Called before the DLL is unloaded (hot reload). */
void fpstune_unload()
{
    Cmd_RemoveCommand("fpstune");
    if (fpstune_state != FPSTUNE_IDLE && fpstune_state != FPSTUNE_RESULT) {
        fpstune_abort("the game code is reloaded");
    }
    fpstune_removeScene(false);
    fpstune_state = FPSTUNE_IDLE;
}
