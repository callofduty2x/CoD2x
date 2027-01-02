#include "fpstune.h"
#include "fpstune_internal.h"

#include "shared.h"
#include "frame_limiter.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_server.h"

/*
 * Command "fpstune": finds the settings of the game process that give the most stable FPS on this computer.
 *
 * It starts a listen server on FPSTUNE_MAP in the strat mode of zPAM and builds a scene that loads the computer like a
 * match and is the same every time (fpstune_game_updateScene): FPSTUNE_BOTS standing bots, the player as a spectator at a
 * fixed place above the map, two smoke grenades in the view, frozen when they are full (fx_freeze). Then it measures
 * every combination of the settings, in the order of the matrix on the screen:
 *  - timer of Windows, off or on (com_timerResolution)
 *  - frame sleep type of the FPS limit (com_frameSleepType)
 *  - priority of the process (com_priority)
 *  - processors the game may run on (com_affinity)
 * What is measured is a test (fpstune_test_t): its goal, the settings in the combinations, the resolutions of the timer and
 * the length. The goal (FPSTUNE_GOAL_*) chooses the measurements of every combination (FPSTUNE_MODE_*), first all of them
 * without an FPS limit, then all with it:
 *  - max FPS: without an FPS limit (com_maxfps 0), the average FPS, what the computer can do with the settings
 *  - stable FPS: with the FPS limit of the player (125 - 250, else 250), the average FPS and the slowest / fastest 1 % of
 *    the frames (min / max), how exactly the game holds the FPS that is played with
 *  - both
 * The length is the time of one combination (fpstune_test_getTimes).
 *
 * The best combination is used from now on (fpstune_stats_chooseCombination): of those that hold the limit about as evenly
 * as the most even one (min - max close together, the average close to the limit) and have about the most FPS without a
 * limit, the one that changes the fewest settings of the player. Small differences are only noise.
 *
 * When the timer of the best combination is on, its resolution is measured at the end (the sweep, fpstune_sweep.cpp):
 * the values of fpstune_sweep_list and the one of the player (com_timerResolutionValue), with the best combination and
 * the FPS limit. The resolution of the player stays unless another one holds the limit clearly more evenly.
 *
 * With the fine resolutions (FPSTUNE_RESOLUTIONS_FINE) the ones around the best ones of the list are measured too, in steps
 * of 0.001 ms. All of them from 0.5 to 1 ms would take 9 minutes. Then the resolutions are always measured: it chooses only
 * from the combinations with the timer on. One of that many short measurements is the best one also by luck, so the most
 * even ones and the one of the player are measured again in a last round, longer, and only that round decides. The normal
 * length has the last round for the list too.
 *
 * No test takes more than 5 minutes, also the longest one with the FPS limit 125 (fpstune_test.cpp).
 *
 * The player chooses the test in the popups of Options - Graphics (cod2x_options_graphics.menu): the goal, then the length,
 * with the other parts of the test preset (fpstune_test_getPreset), or everything in Advanced (fpstune_menu_getAdvanced).
 * The popups show how long the tests take (fpstune_menu_updatePopups).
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
 *  - "fpstune again" measures again, the same test (the settings found are the ones of the player then)
 * "fpstune" while it measures stops it and puts the settings back, "fpstune cancel" also leaves the map.
 *
 * In the map a menu (ui_mp/cod2x_fpstune.menu) is open over the game, so the player has the cursor and its buttons run
 * these commands: Cancel while it measures; Save (Close when nothing changed), Restore and Run Again with the result.
 * ui_fpstune chooses the buttons (fpstune_menu_update). The menu is drawn in every measurement, so they compare the
 * same; the HUD of cgame (the FPS counter) is not drawn while a menu is open.
 */

#define FPSTUNE_LOAD_TIMEOUT_MS     120000
#define FPSTUNE_STOPPED_MS          10000       // the message of a stopped tuning stays on the screen
#define FPSTUNE_TEXT_MS             250

int fpstune_state;
LONGLONG fpstune_stateTicks;
fpstune_test_t fpstune_test;
fpstune_times_t fpstune_times;
int fpstune_totalSeconds;
int fpstune_limit;
int fpstune_count;
int fpstune_order[FPSTUNE_COMBINATIONS];
int fpstune_position;
int fpstune_mode;
int fpstune_best;
bool fpstune_finished;
bool fpstune_restorable;
static LONGLONG fpstune_lastTicks;          // last frame
static int fpstune_serverTime;              // svs_time of the last frame
static int fpstune_serverFrames;            // frames not counted yet after a frame of the own server
static bool fpstune_mapLoading;             // the map command was given in the map, the game did not leave it yet
static bool fpstune_mapStarted;             // the own server has the map, from now on the player can leave it


/** True from the start of the tuning until it ends or is stopped: the cvars have test values, the config is not written. */
bool fpstune_isRunning()
{
    return fpstune_state != FPSTUNE_IDLE && fpstune_state != FPSTUNE_RESULT;
}

/** The measurement of the combinations after the given one (-1 = the first one), FPSTUNE_MODES = no more. */
int fpstune_getNextMode(int mode)
{
    do mode++; while (mode < FPSTUNE_MODES && !fpstune_times.blockMsec[mode]);
    return mode;
}

/** Seconds the rest of the measuring takes. */
int fpstune_getTimeLeft()
{
    int msec = 0;

    if (fpstune_state == FPSTUNE_LOADING || fpstune_state == FPSTUNE_WARMUP) msec += FPSTUNE_WARMUP_MS;
    if (fpstune_state != FPSTUNE_LOADING) {
        msec -= (int)qpc_ticksToMsec(qpc_getTicks() - fpstune_stateTicks);
    }
    for (int m = fpstune_mode; m < FPSTUNE_MODES; m++) {
        msec += (fpstune_count - (m == fpstune_mode ? fpstune_position : 0)) * fpstune_times.blockMsec[m];
    }
    // The sweep: not known before the best combination is, counted as if it ran
    if (fpstune_state == FPSTUNE_SWEEP) {
        msec += (fpstune_sweep_count - fpstune_sweep_position) * fpstune_sweep_getBlockMsec();
    } else {
        msec += (FPSTUNE_LIST_VALUES + 1) * fpstune_times.listMsec;
    }
    if (!fpstune_sweep_final) {
        if (!fpstune_sweep_fine) msec += FPSTUNE_FINE_VALUES * fpstune_times.fineMsec;
        msec += fpstune_times.finalCount * FPSTUNE_FINAL_MS;
    }
    return msec > 0 ? (msec + 999) / 1000 : 0;
}

static void fpstune_printCombinations()
{
    Com_Printf("fpstune: all combinations in the order they were measured:\n");
    for (int i = 0; i < fpstune_count; i++) {
        const fpstune_stats_t* limit = &fpstune_stats[fpstune_order[i]][FPSTUNE_MODE_LIMIT];
        const fpstune_stats_t* noLimit = &fpstune_stats[fpstune_order[i]][FPSTUNE_MODE_FREE];
        Com_Printf("    limit %i: %6.1f FPS (min %4.0f, max %4.0f), stutter %6.2f ms/s | no limit %6.1f FPS | %s\n",
            fpstune_limit, limit->fps, limit->minFps, limit->maxFps, limit->lostMsec, noLimit->fps, fpstune_settings_getCombinationName(fpstune_order[i]));
    }
}

static void fpstune_printSettings()
{
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        const fpstune_setting_t* setting = &fpstune_settings[s];

        Com_Printf("fpstune: %s, average of the combinations with the value:\n", setting->title);
        for (int v = 0; v < setting->count; v++) {
            const fpstune_stats_t* limit = &setting->stats[v][FPSTUNE_MODE_LIMIT];
            const fpstune_stats_t* noLimit = &setting->stats[v][FPSTUNE_MODE_FREE];
            Com_Printf("    %-24s %-32s limit %i: %6.1f FPS (min %4.0f, max %4.0f) | no limit %6.1f FPS%s%s\n",
                fpstune_settings_getCommand(s, setting->values[v]), fpstune_settings_getValueName(s, setting->values[v]), fpstune_limit,
                limit->fps, limit->minFps, limit->maxFps, noLimit->fps, v ? "" : " | your setting", v == setting->best ? "  <-- used" : "");
        }
    }
}

// The combination is used from now on, 0 = the settings of the player
static void fpstune_useCombination(int combination)
{
    fpstune_best = combination;
    fpstune_settings_setCombination(combination);
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_settings[s].best = fpstune_settings_getCombinationValue(combination, s);
    }
    fpstune_restorable = combination != 0;
}

// All combinations are measured: chooses the best one and uses it from now on
static void fpstune_finishCombinations()
{
    bool measured = !fpstune_test_isTimerOnly(&fpstune_test);

    fpstune_stats_compute();
    fpstune_useCombination(fpstune_stats_chooseCombination());
    fpstune_finished = true;

    if (measured) fpstune_printCombinations();
    Com_Printf("fpstune: the %s combination: %s\n", measured ? "best" : "used", fpstune_settings_getCombinationName(fpstune_best));
    if (measured) fpstune_printSettings();

    char hint1[128], hint2[128];
    if (fpstune_text_getGpuSchedulingHint(hint1, sizeof(hint1), hint2, sizeof(hint2))) {
        Com_Printf("fpstune: %s\nfpstune: %s\n", hint1, hint2);
    }
}

// Starts the measurement of the combination of the current position
static void fpstune_startBlock()
{
    int combination = fpstune_order[fpstune_position];

    fpstune_stats_startBlock(combination, fpstune_mode);
    fpstune_settings_setCombination(combination);
    fpstune_game_setMaxFps(fpstune_mode == FPSTUNE_MODE_LIMIT ? fpstune_limit : 0);
    fpstune_stateTicks = qpc_getTicks();
    fpstune_text_update();
}

// The best combination is used; the resolutions of its timer are measured with it. False when they are not.
static bool fpstune_startSweep()
{
    fpstune_finishCombinations();
    if (!fpstune_sweep_start()) {
        return false;
    }
    fpstune_state = FPSTUNE_SWEEP;
    return true;
}

// The measurement that runs is done: starts the next one - the next combination, then the sweep. False when all is measured.
static bool fpstune_startNextBlock()
{
    if (fpstune_state == FPSTUNE_SWEEP) {
        if (fpstune_sweep_next()) {
            return true;
        }
        // Only the timer and nothing could be measured: it was turned on for the sweep, it is as before again
        if (fpstune_test_isTimerOnly(&fpstune_test) && fpstune_sweep_best < 0) {
            fpstune_useCombination(0);
        }
        return false;
    }
    if (++fpstune_position >= fpstune_count) {
        fpstune_position = 0;
        fpstune_mode = fpstune_getNextMode(fpstune_mode);
    }
    if (fpstune_mode >= FPSTUNE_MODES) {
        return fpstune_startSweep();
    }
    fpstune_startBlock();
    return true;
}

// Everything is measured: the game is put back, the result is shown
static void fpstune_finish(LONGLONG now)
{
    fpstune_game_restore();
    fpstune_state = FPSTUNE_RESULT;
    fpstune_stateTicks = now;
    fpstune_text_update();
    Com_Printf("fpstune: finished. %s\n", fpstune_text_lines[1].text);
    Com_Printf("fpstune: enter \"fpstune\" to leave the map%s, \"fpstune reset\" to set the defaults of the game.\n",
        fpstune_restorable ? ", \"fpstune restore\" to put your settings from before back" : "");
}

// Stops the tuning that runs and puts the settings back as they were
static void fpstune_abort(const char* reason)
{
    fpstune_settings_restore();
    fpstune_sweep_reset();
    fpstune_game_restore();
    fpstune_finished = false;
    fpstune_restorable = false;
    fpstune_state = FPSTUNE_RESULT;
    fpstune_stateTicks = qpc_getTicks();
    fpstune_text_setStopped(reason);
    Com_Printf("fpstune: stopped, %s. The settings are as they were before.\n", reason);
}

// Closes the result on the screen. The result of a finished tuning leaves the map too.
static void fpstune_close()
{
    if (fpstune_state != FPSTUNE_RESULT) {
        return;
    }
    fpstune_state = FPSTUNE_IDLE;
    fpstune_game_end(fpstune_finished && clientState == CLIENT_STATE_ACTIVE && sv_running->value.boolean);
}

// Waits until the map is loaded and the player is in it
static void fpstune_frameLoading(LONGLONG now, int msec)
{
    if (fpstune_game_isOnMapServer()) {
        fpstune_mapStarted = true;
    } else if (fpstune_mapStarted) {
        fpstune_abort("the game left the map");
        return;
    }
    if (!fpstune_game_isInMap()) {
        fpstune_mapLoading = false;     // the old game is left
    }
    if (fpstune_game_isInMap() && !fpstune_mapLoading) {
        fpstune_state = FPSTUNE_WARMUP;
        fpstune_stateTicks = now;
        fpstune_game_sceneStep = 0;
    } else if (msec >= FPSTUNE_LOAD_TIMEOUT_MS) {
        fpstune_abort("the map " FPSTUNE_MAP " could not be started");
    }
}

// Builds the scene, then starts the first measurement
static void fpstune_frameWarmup(LONGLONG now, int msec)
{
    if (!fpstune_game_isOnMapServer()) {
        fpstune_abort("the game left the map");
    } else if (!fpstune_game_isInMap()) {
        // The map is loading again (the listen server loads the map of zPAM after the plain one): the scene is built again
        fpstune_state = FPSTUNE_LOADING;
        fpstune_stateTicks = now;
        fpstune_game_sceneStep = 0;
    } else if (msec < FPSTUNE_WARMUP_MS) {
        fpstune_game_prepare();
        fpstune_game_updateScene(msec);
    } else if (fpstune_test_isTimerOnly(&fpstune_test)) {
        fpstune_startSweep();           // the timer is on from now on, so the sweep always starts
    } else {
        fpstune_state = FPSTUNE_TESTING;
        fpstune_startBlock();
    }
}

// Adds the frame to the measurement that runs, starts the next one when it is long enough
static void fpstune_frameMeasure(LONGLONG now, LONGLONG last, int msec)
{
    bool sweep = fpstune_state == FPSTUNE_SWEEP;

    if (!fpstune_game_isInMap()) {
        fpstune_abort("the game left the map");
        return;
    }
    fpstune_game_updateScene(FPSTUNE_WARMUP_MS);

    // The frames around a frame of the own server are not counted (see the comment on the top)
    if (svs_time != fpstune_serverTime) {
        fpstune_serverTime = svs_time;
        fpstune_serverFrames = FPSTUNE_SERVER_FRAMES;
    }
    if (fpstune_serverFrames > 0) {
        fpstune_serverFrames--;
    } else {
        int usec = (int)qpc_ticksToUsec(now - last);
        // The first frame of the measurement started before it
        if (msec - usec / 1000 >= FPSTUNE_SETTLE_MS) {
            fpstune_stats_addFrame(sweep ? &fpstune_sweep_block : fpstune_stats_getBlock(fpstune_order[fpstune_position], fpstune_mode), usec);
        }
    }

    if (msec >= (sweep ? fpstune_sweep_getBlockMsec() : fpstune_times.blockMsec[fpstune_mode]) && !fpstune_startNextBlock()) {
        fpstune_finish(now);
    }
}

// The result of a finished tuning stays until the player closes it or leaves the map, the message of a stopped one
// FPSTUNE_STOPPED_MS (also when it stopped because the game left the map)
static void fpstune_frameResult(int msec)
{
    bool inMap = fpstune_game_isInMap();

    if (fpstune_finished ? !inMap : msec >= FPSTUNE_STOPPED_MS) {
        fpstune_state = FPSTUNE_IDLE;
        fpstune_game_removeScene(!inMap);
    }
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
        case FPSTUNE_LOADING:   fpstune_frameLoading(now, msec); break;
        case FPSTUNE_WARMUP:    fpstune_frameWarmup(now, msec); break;
        case FPSTUNE_TESTING:
        case FPSTUNE_SWEEP:     fpstune_frameMeasure(now, last, msec); break;
        case FPSTUNE_RESULT:    fpstune_frameResult(msec); break;
    }

    if (fpstune_isRunning() && qpc_ticksToMsec(now - fpstune_text_ticks) >= FPSTUNE_TEXT_MS) {
        fpstune_text_update();
    }
}

/** Called every frame on frame start. */
void fpstune_frame()
{
    fpstune_game_restorePlayerMaxFps();
    fpstune_menu_updatePopups();
    fpstune_frameState();
    fpstune_menu_update();
}

// Starts the test: the settings of the player are remembered, the map is loaded
static void fpstune_start(const fpstune_test_t* test)
{
    fpstune_test = *test;
    fpstune_limit = fpstune_game_getPlayerLimit();
    fpstune_times = fpstune_test_getTimes(test, fpstune_limit);
    fpstune_totalSeconds = fpstune_test_getSeconds(test, fpstune_limit);

    fpstune_settings_fill(test);
    fpstune_count = fpstune_settings_orderCombinations(fpstune_order);
    fpstune_stats_clear();
    fpstune_sweep_reset();
    fpstune_position = 0;
    fpstune_mode = fpstune_getNextMode(-1);
    fpstune_best = 0;
    fpstune_serverTime = 0;
    fpstune_serverFrames = 0;
    fpstune_finished = false;
    fpstune_restorable = false;
    fpstune_mapStarted = false;
    fpstune_mapLoading = fpstune_game_isInMap();
    fpstune_state = FPSTUNE_LOADING;
    fpstune_stateTicks = fpstune_lastTicks = qpc_getTicks();
    fpstune_game_startMap();

    fpstune_text_update();
    bool timerOnly = fpstune_test_isTimerOnly(test);
    Com_Printf("fpstune: started, goal %s, length %s, %i combinations, FPS limit %i, it takes %i seconds after the map is loaded.\n"
        "Do not touch the game and do not start other programs meanwhile. Enter the command fpstune again to stop it.\n",
        timerOnly ? "timer" : fpstune_test_goalNames[test->goal], fpstune_test_lengthNames[test->length],
        timerOnly ? 0 : fpstune_count, fpstune_limit, fpstune_totalSeconds);
}

// "fpstune reset": sets the defaults of the game
static void fpstune_cmdReset()
{
    if (fpstune_isRunning()) {
        fpstune_abort("the command fpstune was entered again");
    }
    fpstune_settings_reset();
    fpstune_restorable = false;
    fpstune_close();
    Com_Printf("fpstune: the default settings are back (%s).\n", fpstune_settings_getDvarsText());
}

// "fpstune restore": puts the settings from before the last tuning back
static void fpstune_cmdRestore()
{
    if (fpstune_isRunning()) {
        fpstune_abort("the command fpstune was entered again");
    } else if (!fpstune_restorable) {
        Com_Printf("fpstune: nothing to restore, the last tuning did not change the settings.\n");
    } else {
        fpstune_settings_restore();
        fpstune_restorable = false;
        Com_Printf("fpstune: your settings from before the tuning are back (%s).\n", fpstune_settings_getDvarsText());
    }
    fpstune_close();
}

// "fpstune cancel", Cancel of the menu: stops it, the settings are put back, the map is left
static void fpstune_cmdCancel()
{
    if (fpstune_isRunning()) {
        fpstune_abort("cancelled");
    }
    if (fpstune_state == FPSTUNE_RESULT) {
        fpstune_state = FPSTUNE_IDLE;
        fpstune_game_end(fpstune_game_isInMap());
    }
}

// The test of the arguments of the command. False when they are not the ones of a test.
//  - "stable", "max", "both" and the length
//  - "timer" and the length: only the resolution of the timer
//  - "chosen" and the length: the goal of ui_fpstune_goal, for the popup of the length
//  - "advanced": everything as it is set in the popup Advanced
static bool fpstune_getCommandTest(fpstune_test_t* test)
{
    const char* goal = Cmd_Argc() >= 2 ? Cmd_Argv(1) : "";
    int length = FPSTUNE_LENGTH_NORMAL;

    if (Cmd_Argc() >= 3) {
        for (length = 0; length < FPSTUNE_LENGTHS && strcasecmp(Cmd_Argv(2), fpstune_test_lengthNames[length]); length++) {}
        if (length >= FPSTUNE_LENGTHS) {
            return false;
        }
    }
    if (!strcasecmp(goal, "advanced")) {
        *test = fpstune_menu_getAdvanced();
        return true;
    }
    if (!strcasecmp(goal, "timer")) {
        *test = fpstune_test_getPreset(FPSTUNE_GOAL_STABLE, length);
        test->settings[FPSTUNE_LIMITER] = test->settings[FPSTUNE_PRIORITY] = test->settings[FPSTUNE_AFFINITY] = false;
        return true;
    }
    if (!strcasecmp(goal, "chosen")) {
        *test = fpstune_test_getPreset(fpstune_menu_getGoal(), length);
        return true;
    }
    for (int g = 0; g < FPSTUNE_GOALS; g++) {
        if (!strcasecmp(goal, fpstune_test_goalNames[g])) {
            *test = fpstune_test_getPreset(g, length);
            return true;
        }
    }
    return false;
}

// Console command "fpstune": starts / stops the tuning, "restore" and "reset" the settings
static void fpstune_cmdFpstune()
{
    const char* argument = Cmd_Argc() >= 2 ? Cmd_Argv(1) : "";

    if (!strcasecmp(argument, "reset")) {
        fpstune_cmdReset();
        return;
    }
    if (!strcasecmp(argument, "restore")) {
        fpstune_cmdRestore();
        return;
    }
    if (!strcasecmp(argument, "cancel")) {
        fpstune_cmdCancel();
        return;
    }

    // A test with a name starts like Run Again: also while a tuning runs or its result is on the screen
    fpstune_test_t test;
    bool named = fpstune_getCommandTest(&test);
    bool again = named || !strcasecmp(argument, "again");
    if (argument[0] && !again) {
        Com_Printf("Usage: fpstune          - starts the tuning, the same as fpstune both (stops it while it runs, closes its result)\n"
                   "       fpstune stable   - finds the settings that hold your FPS limit most evenly\n"
                   "       fpstune max      - ... that give the most FPS without an FPS limit\n"
                   "       fpstune both     - ... both\n"
                   "       fpstune timer    - only the resolution of the timer, with your other settings\n"
                   "       fpstune stable short, fpstune stable long\n"
                   "                        - a shorter or a longer test, also of the other ones. The long one also has\n"
                   "                          the timer resolutions around the best ones in steps of 0.001 ms\n"
                   "       fpstune advanced - the test set in Options - Graphics - Find Best Settings - Advanced\n"
                   "       fpstune restore  - puts the settings from before the last tuning back\n"
                   "       fpstune reset    - sets the defaults of the game\n"
                   "       fpstune again    - starts the last test again (the settings used now are the ones before)\n"
                   "       fpstune cancel   - stops the tuning, puts the settings back and leaves the map\n");
        return;
    }
    if (fpstune_isRunning() && !again) {
        fpstune_abort("the command fpstune was entered again");
        return;
    }
    // The result of a finished tuning is on the screen: closed, the settings stay
    if (fpstune_state == FPSTUNE_RESULT && fpstune_finished && !again) {
        fpstune_close();
        Com_Printf("fpstune: closed, the settings stay (%s).\n", fpstune_settings_getDvarsText());
        return;
    }

    if (!named) {
        test = again && fpstune_count ? fpstune_test : fpstune_test_getPreset(FPSTUNE_GOAL_BOTH, FPSTUNE_LENGTH_NORMAL);
    }
    // Before a tuning that runs is stopped
    if (fpstune_test_getCount(&test) < 2) {
        Com_Printf("fpstune: nothing to measure, the chosen settings have only one value on this computer.\n");
        return;
    }
    if (again && fpstune_isRunning()) {
        // The cvars of the player are put back by commands: started when they are done, they are saved again then
        fpstune_abort("started again");
        Cbuf_AddText(va("fpstune %s %s\n", argument, Cmd_Argc() >= 3 ? Cmd_Argv(2) : ""));
        return;
    }
    // Run Again: the map is loaded again, the scene is built again
    if (again) {
        fpstune_state = FPSTUNE_IDLE;
        fpstune_game_removeScene(true);
    }
    if (Dvar_GetString("fs_game")[0]) {
        Com_Printf("fpstune: a mod is loaded (fs_game %s). Start the game without mods and run fpstune again.\n", Dvar_GetString("fs_game"));
        return;
    }
    fpstune_close();    // message of a stopped tuning
    fpstune_start(&test);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void fpstune_init()
{
    Cmd_AddCommand("fpstune", fpstune_cmdFpstune);
    fpstune_menu_init();
}

/** Called before the DLL is unloaded (hot reload). */
void fpstune_unload()
{
    Cmd_RemoveCommand("fpstune");
    if (fpstune_isRunning()) {
        fpstune_abort("the game code is reloaded");
    }
    fpstune_game_removeScene(false);
    fpstune_state = FPSTUNE_IDLE;
}
