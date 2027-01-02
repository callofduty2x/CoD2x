#include "fpstune_internal.h"

#include <math.h>
#include <algorithm>

#include "shared.h"
#include "timer.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"

// The sweep of fpstune: with the best combination, when its timer is on, the resolutions of the timer are measured with the
// FPS limit (com_timerResolutionValue). The best one differs between computers, mostly it is a bit above 0.5 ms.

#define FPSTUNE_SWEEP_FINE_STEPS        5       // fine resolutions on both sides of one of the list: half the way to the next one
#define FPSTUNE_SWEEP_BUCKET_USEC       10      // histogram of 20 ms: the 50 us of a combination are 3 FPS with the limit 250, too coarse to compare
#define FPSTUNE_SWEEP_FINAL_PERCENT     10      // FPSTUNE_EVEN_PERCENT for the last round, its measurements are longer
#define FPSTUNE_SWEEP_FINAL_FPS         1.0f    // ... FPSTUNE_EVEN_FPS
#define FPSTUNE_SWEEP_SAME_MS           0.00005f    // the same resolution for Windows, it counts in 0.0001 ms

static const float fpstune_sweep_list[] = { 0.5f, 0.51f, 0.52f, 0.53f, 0.54f, 0.55f, 0.56f, 0.57f, 0.58f, 0.59f, 0.6f,
    0.65f, 0.7f, 0.75f, 0.8f, 0.9f, 1.0f };
static_assert(sizeof(fpstune_sweep_list) / sizeof(fpstune_sweep_list[0]) == FPSTUNE_LIST_VALUES, "fpstune_sweep_list");

bool fpstune_sweep_fine;
bool fpstune_sweep_final;
float fpstune_sweep_values[FPSTUNE_SWEEP_VALUES];
fpstune_stats_t fpstune_sweep_stats[FPSTUNE_SWEEP_VALUES];
fpstune_block_t fpstune_sweep_block;
int fpstune_sweep_count;
int fpstune_sweep_position;
int fpstune_sweep_best = -1;
bool fpstune_sweep_changed;


/** Nothing is measured yet. */
void fpstune_sweep_reset()
{
    fpstune_sweep_count = 0;
    fpstune_sweep_position = 0;
    fpstune_sweep_best = -1;
    fpstune_sweep_fine = false;
    fpstune_sweep_final = false;
    fpstune_sweep_changed = false;
}

/** Time one resolution is measured in the round that runs. */
int fpstune_sweep_getBlockMsec()
{
    return fpstune_sweep_final ? FPSTUNE_FINAL_MS : (fpstune_sweep_fine ? fpstune_times.fineMsec : fpstune_times.listMsec);
}

// Starts the measurement of the resolution at the position
static void fpstune_sweep_startBlock(int position)
{
    fpstune_sweep_position = position;
    fpstune_stats_clearBlock(&fpstune_sweep_block, FPSTUNE_SWEEP_BUCKET_USEC);
    fpstune_settings_setTimerValue(fpstune_sweep_values[position]);
    fpstune_game_setMaxFps(fpstune_limit);
    fpstune_stateTicks = qpc_getTicks();
}

/**
 * Starts the sweep when the timer of the best combination is on: the resolutions of the list and the one of the player.
 * False when there is nothing to measure.
 */
bool fpstune_sweep_start()
{
    fpstune_sweep_reset();
    if (!com_timerResolution->value.boolean || !fpstune_times.listMsec) {
        return false;
    }

    bool listed = false;
    for (int i = 0; i < FPSTUNE_LIST_VALUES; i++) {
        float value = fpstune_sweep_list[i];
        if (fabsf(value - fpstune_settings_timerBefore) < FPSTUNE_SWEEP_SAME_MS) {
            value = fpstune_settings_timerBefore;
            listed = true;
        }
        fpstune_sweep_values[fpstune_sweep_count++] = value;
    }
    if (!listed) {
        fpstune_sweep_values[fpstune_sweep_count++] = fpstune_settings_timerBefore;
    }
    memset(fpstune_sweep_stats, 0, sizeof(fpstune_sweep_stats));
    fpstune_sweep_startBlock(0);
    return true;
}

/** Indexes of the most even resolutions measured so far, the most even one first. Returns their number. */
int fpstune_sweep_getEvenest(int* list, int size)
{
    int count = 0;

    for (int i = 0; i < fpstune_sweep_count; i++) {
        if (!fpstune_sweep_stats[i].count) {
            continue;
        }
        float unevenness = fpstune_stats_getUnevenness(&fpstune_sweep_stats[i]);
        int place = count;
        while (place > 0 && unevenness < fpstune_stats_getUnevenness(&fpstune_sweep_stats[list[place - 1]])) place--;
        if (place >= size) {
            continue;
        }
        if (count < size) count++;
        for (int j = count - 1; j > place; j--) {
            list[j] = list[j - 1];
        }
        list[place] = i;
    }
    return count;
}

// Adds a resolution to the sweep when it is from 0.5 to 1 ms and not in it yet
static void fpstune_sweep_addValue(float value)
{
    if (value < 0.4999f || value > 1.0001f) {
        return;
    }
    for (int i = 0; i < fpstune_sweep_count; i++) {
        if (fabsf(fpstune_sweep_values[i] - value) < FPSTUNE_SWEEP_SAME_MS) return;
    }
    fpstune_sweep_values[fpstune_sweep_count++] = value;
}

// Starts the round of the fine resolutions: the ones around the most even one of the list in steps of 0.001 ms, then around
// the second one, until there are FPSTUNE_FINE_VALUES of them. They are added to the sweep. False when nothing was measured.
static bool fpstune_sweep_startFine()
{
    int list[FPSTUNE_LIST_VALUES + 1];
    int count = fpstune_sweep_getEvenest(list, FPSTUNE_LIST_VALUES + 1);
    int first = fpstune_sweep_count;

    for (int i = 0; i < count; i++) {
        int middle = (int)(fpstune_sweep_values[list[i]] * 1000 + 0.5f);     // 0.001 ms
        for (int step = -FPSTUNE_SWEEP_FINE_STEPS; step <= FPSTUNE_SWEEP_FINE_STEPS && fpstune_sweep_count < first + FPSTUNE_FINE_VALUES; step++) {
            fpstune_sweep_addValue((float)((middle + step) / 1000.0));
        }
    }
    if (fpstune_sweep_count == first) {
        return false;
    }
    fpstune_sweep_fine = true;
    fpstune_sweep_startBlock(first);
    return true;
}

// Starts the last round: the most even resolutions and the one of the player are measured again, longer. They replace the
// values of the sweep. False when nothing was measured.
static bool fpstune_sweep_startFinal()
{
    int list[FPSTUNE_FINAL_VALUES];
    bool chosen[FPSTUNE_SWEEP_VALUES] = {};
    int count = fpstune_sweep_getEvenest(list, fpstune_times.finalCount - 1);

    if (!count) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        chosen[list[i]] = true;
    }

    Com_Printf("fpstune: unevenness of the FPS limit %i with every resolution of the timer, * = measured again:", fpstune_limit);
    count = 0;
    for (int i = 0; i < fpstune_sweep_count; i++) {
        float value = fpstune_sweep_values[i];
        if (value == fpstune_settings_timerBefore) chosen[i] = true;
        Com_Printf("%s%s%g ms %.1f", i % 8 ? "   " : "\n    ", chosen[i] ? "*" : "", value, fpstune_stats_getUnevenness(&fpstune_sweep_stats[i]));
        if (chosen[i]) fpstune_sweep_values[count++] = value;
    }
    Com_Printf("\n");

    // The fine ones are behind the list
    std::sort(fpstune_sweep_values, fpstune_sweep_values + count);
    fpstune_sweep_count = count;
    fpstune_sweep_final = true;
    memset(fpstune_sweep_stats, 0, sizeof(fpstune_sweep_stats));
    fpstune_sweep_startBlock(0);
    return true;
}

// The sweep is measured: the resolution used from now on. The one of the player stays when it holds the limit about as
// evenly as the most even one (the differences are small, so a measurement alone does not change it), else the most even.
static void fpstune_sweep_finish()
{
    int even = -1, before = -1;
    int evenPercent = fpstune_sweep_final ? FPSTUNE_SWEEP_FINAL_PERCENT : FPSTUNE_EVEN_PERCENT;
    float evenFps = fpstune_sweep_final ? FPSTUNE_SWEEP_FINAL_FPS : FPSTUNE_EVEN_FPS;

    Com_Printf("fpstune: resolutions of the timer with the best combination (com_timerResolutionValue):\n");
    for (int i = 0; i < fpstune_sweep_count; i++) {
        const fpstune_stats_t* stats = &fpstune_sweep_stats[i];
        if (fpstune_sweep_values[i] == fpstune_settings_timerBefore) before = i;
        if (!stats->count) {
            continue;
        }
        if (even < 0 || fpstune_stats_getUnevenness(stats) < fpstune_stats_getUnevenness(&fpstune_sweep_stats[even])) even = i;
        Com_Printf("    %5g ms   limit %i: %6.1f FPS (min %4.0f, max %4.0f), unevenness %5.1f%s\n", fpstune_sweep_values[i], fpstune_limit,
            stats->fps, stats->minFps, stats->maxFps, fpstune_stats_getUnevenness(stats), i == before ? " | your setting" : "");
    }

    // Too few FPS: no resolution has enough counted frames, none is chosen and the one of the player stays
    fpstune_sweep_best = even >= 0 ? before : -1;
    if (even >= 0 && (before < 0 || !fpstune_sweep_stats[before].count || fpstune_stats_getUnevenness(&fpstune_sweep_stats[before]) >
        fpstune_stats_getUnevenness(&fpstune_sweep_stats[even]) * (100 + evenPercent) / 100 + evenFps)) {
        fpstune_sweep_best = even;
    }
    float value = fpstune_sweep_best >= 0 ? fpstune_sweep_values[fpstune_sweep_best] : fpstune_settings_timerBefore;
    fpstune_settings_setTimerValue(value);
    fpstune_sweep_changed = value != fpstune_settings_timerBefore;
    if (fpstune_sweep_changed) fpstune_restorable = true;
    Com_Printf("fpstune: the resolution of the timer used: %g ms%s\n", value, fpstune_sweep_changed ? "" : " (your setting)");
}

/**
 * The measurement that runs is done: starts the next one, in this round or the next round. False when all is measured,
 * the best resolution is used then (fpstune_sweep_best, -1 = nothing could be measured).
 */
bool fpstune_sweep_next()
{
    fpstune_stats_computeBlock(&fpstune_sweep_block, &fpstune_sweep_stats[fpstune_sweep_position]);
    if (fpstune_sweep_position + 1 < fpstune_sweep_count) {
        fpstune_sweep_startBlock(fpstune_sweep_position + 1);
        return true;
    }
    if (!fpstune_sweep_final) {
        if (fpstune_times.fineMsec && !fpstune_sweep_fine && fpstune_sweep_startFine()) {
            return true;
        }
        if (fpstune_times.finalCount && fpstune_sweep_startFinal()) {
            return true;
        }
    }
    fpstune_sweep_finish();
    return false;
}
