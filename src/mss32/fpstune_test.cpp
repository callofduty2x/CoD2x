#include "fpstune_internal.h"

#include "shared.h"

// A test of fpstune: its goal, the settings in the combinations, the resolutions of the timer and the length.

#define FPSTUNE_TEST_SWEEP_MS           1000    // measurement of one resolution: of the list at least this, of the fine ones at most
#define FPSTUNE_TEST_FINAL_LIST_VALUES  6       // resolutions in the last round of the list with the normal length
#define FPSTUNE_TEST_LIMIT_FRAMES       60      // the measurement with the FPS limit is long enough for this many counted frames
#define FPSTUNE_TEST_SERVER_FPS         20      // frames of the own server in a second

const char* const fpstune_test_goalNames[FPSTUNE_GOALS] = { "stable", "max", "both" };
const char* const fpstune_test_lengthNames[FPSTUNE_LENGTHS] = { "short", "normal", "long" };


/** The test of a goal and a length when nothing else is chosen. */
fpstune_test_t fpstune_test_getPreset(int goal, int length)
{
    // The sleep type and the timer are about the FPS limit, they are not measured for the max FPS
    bool limit = goal != FPSTUNE_GOAL_MAX;
    int resolutions = length == FPSTUNE_LENGTH_LONG ? FPSTUNE_RESOLUTIONS_FINE : FPSTUNE_RESOLUTIONS_LIST;
    fpstune_test_t test = { goal, length, limit ? resolutions : FPSTUNE_RESOLUTIONS_NONE, {} };

    test.settings[FPSTUNE_TIMER] = test.settings[FPSTUNE_LIMITER] = limit;
    test.settings[FPSTUNE_PRIORITY] = test.settings[FPSTUNE_AFFINITY] = true;
    return test;
}

/** Number of the combinations of the test, 1 = there is nothing to choose from. */
int fpstune_test_getCount(const fpstune_test_t* test)
{
    int count = 1, values[FPSTUNE_VALUES];

    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        count *= fpstune_settings_getValues(s, test->settings[s], values);
    }
    return count;
}

/** True when the goal needs the measurements in this mode. */
bool fpstune_test_hasMode(const fpstune_test_t* test, int mode)
{
    return test->goal == FPSTUNE_GOAL_BOTH || test->goal == (mode == FPSTUNE_MODE_FREE ? FPSTUNE_GOAL_MAX : FPSTUNE_GOAL_STABLE);
}

/**
 * True when only the resolutions of the timer are measured: for stable FPS no other setting is chosen. Nothing is lost
 * without the timer off, it is the 1 ms of the game and that resolution is measured too.
 */
bool fpstune_test_isTimerOnly(const fpstune_test_t* test)
{
    return test->goal == FPSTUNE_GOAL_STABLE && test->resolutions && !test->settings[FPSTUNE_LIMITER] &&
        !test->settings[FPSTUNE_PRIORITY] && !test->settings[FPSTUNE_AFFINITY];
}

// The time, but long enough for FPSTUNE_TEST_LIMIT_FRAMES with the FPS limit: only limit - 60 frames in a second are
// counted, 65 with the limit 125
static int fpstune_test_getLimitMsec(int msec, int limit)
{
    int least = FPSTUNE_SETTLE_MS + FPSTUNE_TEST_LIMIT_FRAMES * 1000 / (limit - FPSTUNE_SERVER_FRAMES * FPSTUNE_TEST_SERVER_FPS);
    return msec > least ? msec : least;
}

// Time one combination is measured in every mode, before fpstune_test_getLimitMsec. The times are chosen so that all FPSTUNE_COMBINATIONS with the fine
// resolutions take less than 5 minutes. They do not depend on the number of the combinations: a setting that is switched off
// in Advanced makes the test shorter. Only the test of the max FPS has longer ones, it has 12 combinations; with more of
// them (Advanced) all together take at most maxTotals.
static int fpstune_test_getBlockMsec(const fpstune_test_t* test)
{
    static const int lengths[FPSTUNE_GOALS][FPSTUNE_LENGTHS] = {
        { 700, 1500, 2300 },        // FPSTUNE_GOAL_STABLE
        { 2800, 6000, 12000 },      // FPSTUNE_GOAL_MAX
        { 700, 1000, 1250 },        // FPSTUNE_GOAL_BOTH, every combination is measured twice
    };
    static const int maxTotals[FPSTUNE_LENGTHS] = { 90000, 180000, 280000 };
    int msec = lengths[test->goal][test->length];

    if (test->goal == FPSTUNE_GOAL_MAX) {
        int most = maxTotals[test->length] / fpstune_test_getCount(test);
        if (msec > most) msec = most;
    }
    return msec;
}

/** The times of all measurements of the test with the FPS limit. */
fpstune_times_t fpstune_test_getTimes(const fpstune_test_t* test, int limit)
{
    fpstune_times_t times = {};
    int msec = fpstune_test_getBlockMsec(test);
    int limitMsec = fpstune_test_getLimitMsec(msec, limit);

    if (!fpstune_test_isTimerOnly(test)) {
        if (fpstune_test_hasMode(test, FPSTUNE_MODE_FREE)) times.blockMsec[FPSTUNE_MODE_FREE] = msec;
        if (fpstune_test_hasMode(test, FPSTUNE_MODE_LIMIT)) times.blockMsec[FPSTUNE_MODE_LIMIT] = limitMsec;
    }

    // The resolutions are measured with the FPS limit
    if (!test->resolutions || !fpstune_test_hasMode(test, FPSTUNE_MODE_LIMIT)) {
        return times;
    }
    times.listMsec = limitMsec > FPSTUNE_TEST_SWEEP_MS ? limitMsec : FPSTUNE_TEST_SWEEP_MS;
    if (test->resolutions == FPSTUNE_RESOLUTIONS_FINE) {
        times.fineMsec = fpstune_test_getLimitMsec(msec < FPSTUNE_TEST_SWEEP_MS ? msec : FPSTUNE_TEST_SWEEP_MS, limit);
    }
    if (times.fineMsec || test->length == FPSTUNE_LENGTH_LONG) {
        times.finalCount = FPSTUNE_FINAL_VALUES;
    } else if (test->length == FPSTUNE_LENGTH_NORMAL) {
        times.finalCount = FPSTUNE_TEST_FINAL_LIST_VALUES;
    }
    return times;
}

/** Seconds the whole test takes after the map is loaded, 0 = there is nothing to choose from. */
int fpstune_test_getSeconds(const fpstune_test_t* test, int limit)
{
    int count = fpstune_test_getCount(test);

    if (count < 2) {
        return 0;
    }
    fpstune_times_t times = fpstune_test_getTimes(test, limit);
    int msec = FPSTUNE_WARMUP_MS + count * (times.blockMsec[FPSTUNE_MODE_FREE] + times.blockMsec[FPSTUNE_MODE_LIMIT]);
    // The sweep: not known before the best combination is, counted as if it ran
    msec += (FPSTUNE_LIST_VALUES + 1) * times.listMsec + FPSTUNE_FINE_VALUES * times.fineMsec + times.finalCount * FPSTUNE_FINAL_MS;
    return (msec + 999) / 1000;
}
