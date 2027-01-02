#include "fpstune_internal.h"

#include "shared.h"

// Measurements of fpstune: the frames, the numbers computed from them and the choice of the best combination.

#define FPSTUNE_STATS_FRAMES_MIN        50      // a measurement with fewer counted frames is not used
#define FPSTUNE_STATS_BUCKET_USEC       50      // histogram of the frame times of a combination: 100 ms
#define FPSTUNE_STATS_MORE_FPS_PERCENT  5       // less FPS than this without a limit is not a reason to change a setting

fpstune_stats_t fpstune_stats[FPSTUNE_COMBINATIONS][FPSTUNE_MODES];
static fpstune_block_t fpstune_stats_blocks[FPSTUNE_COMBINATIONS][FPSTUNE_MODES];


/** Forgets all measurements of the combinations. */
void fpstune_stats_clear()
{
    memset(fpstune_stats_blocks, 0, sizeof(fpstune_stats_blocks));
    memset(fpstune_stats, 0, sizeof(fpstune_stats));
}

/** The measurement of the combination in the mode. */
fpstune_block_t* fpstune_stats_getBlock(int combination, int mode)
{
    return &fpstune_stats_blocks[combination][mode];
}

/** Empties a measurement before it starts. */
void fpstune_stats_clearBlock(fpstune_block_t* block, int bucketUsec)
{
    memset(block, 0, sizeof(*block));
    block->bucketUsec = bucketUsec;
}

/** Empties the measurement of the combination in the mode before it starts. */
void fpstune_stats_startBlock(int combination, int mode)
{
    fpstune_stats_clearBlock(&fpstune_stats_blocks[combination][mode], FPSTUNE_STATS_BUCKET_USEC);
}

/** Adds the time of one frame to a measurement. */
void fpstune_stats_addFrame(fpstune_block_t* block, int usec)
{
    int bucket = usec / block->bucketUsec;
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
static int fpstune_stats_getFrameTime(const fpstune_block_t* block, float part)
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
            return i * block->bucketUsec + block->bucketUsec / 2;
        }
    }
    return 0;
}

/** Numbers of one measurement. */
void fpstune_stats_computeBlock(const fpstune_block_t* block, fpstune_stats_t* stats)
{
    memset(stats, 0, sizeof(*stats));
    if (block->frames < FPSTUNE_STATS_FRAMES_MIN || block->usec <= 0) {
        return;
    }
    int slow = fpstune_stats_getFrameTime(block, 0.99f);
    int fast = fpstune_stats_getFrameTime(block, 0.01f);
    stats->count = 1;
    stats->fps = (float)((double)block->frames * 1000000.0 / (double)block->usec);
    stats->minFps = slow ? 1000000.0f / slow : 0;
    stats->maxFps = fast ? 1000000.0f / fast : 0;
    stats->lostMsec = (float)((double)block->lateUsec * 1000.0 / (double)block->usec);
}

// Average of the measurements in the mode of all combinations with the value of the setting
static void fpstune_stats_computeAverage(int setting, int valueIndex, int mode, fpstune_stats_t* average)
{
    memset(average, 0, sizeof(*average));
    for (int c = 0; c < fpstune_count; c++) {
        const fpstune_stats_t* stats = &fpstune_stats[c][mode];
        if (fpstune_settings_getCombinationValue(c, setting) != valueIndex || !stats->count) {
            continue;
        }
        average->count++;
        average->fps += stats->fps;
        average->minFps += stats->minFps;
        average->maxFps += stats->maxFps;
    }
    if (average->count) {
        average->fps /= average->count;
        average->minFps /= average->count;
        average->maxFps /= average->count;
    }
}

/** Numbers of all measurements done so far, and of the values of the settings from them. */
void fpstune_stats_compute()
{
    for (int c = 0; c < fpstune_count; c++) {
        for (int m = 0; m < FPSTUNE_MODES; m++) {
            fpstune_stats_computeBlock(&fpstune_stats_blocks[c][m], &fpstune_stats[c][m]);
        }
    }
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        for (int v = 0; v < fpstune_settings[s].count; v++) {
            for (int m = 0; m < FPSTUNE_MODES; m++) {
                fpstune_stats_computeAverage(s, v, m, &fpstune_settings[s].stats[v][m]);
            }
        }
    }
}

/** How unevenly the FPS limit is held, in FPS: min - max apart and the average away from the limit. */
float fpstune_stats_getUnevenness(const fpstune_stats_t* stats)
{
    float off = stats->fps - fpstune_limit;
    return stats->maxFps - stats->minFps + 2 * (off < 0 ? -off : off);
}

// True when the combination can be chosen. With the fine resolutions of the timer only with the timer on: nothing is lost, off
// is the 1 ms of the game and that resolution is measured too.
static bool fpstune_stats_isCandidate(int combination)
{
    int mode = fpstune_test_hasMode(&fpstune_test, FPSTUNE_MODE_LIMIT) ? FPSTUNE_MODE_LIMIT : FPSTUNE_MODE_FREE;

    if (!fpstune_stats[combination][mode].count) {
        return false;
    }
    return !fpstune_times.fineMsec ||
        fpstune_settings[FPSTUNE_TIMER].values[fpstune_settings_getCombinationValue(combination, FPSTUNE_TIMER)];
}

// True when the combination holds the limit about as evenly as the most even one (all of them when it is not measured)
static bool fpstune_stats_isEven(int combination, float even)
{
    if (!fpstune_stats_isCandidate(combination)) {
        return false;
    }
    return !fpstune_test_hasMode(&fpstune_test, FPSTUNE_MODE_LIMIT) ||
        fpstune_stats_getUnevenness(&fpstune_stats[combination][FPSTUNE_MODE_LIMIT]) <= even * (100 + FPSTUNE_EVEN_PERCENT) / 100 + FPSTUNE_EVEN_FPS;
}

// True when the combination is chosen rather than the other one, both are even and have about the most FPS: it changes fewer
// settings of the player, else it has more FPS, without that measurement (mostFps 0) it is more even
static bool fpstune_stats_isBetter(int combination, int other, float mostFps)
{
    int changes = fpstune_settings_getChangeCount(combination) - fpstune_settings_getChangeCount(other);

    if (changes) {
        return changes < 0;
    }
    if (mostFps > 0) {
        return fpstune_stats[combination][FPSTUNE_MODE_FREE].fps > fpstune_stats[other][FPSTUNE_MODE_FREE].fps;
    }
    return fpstune_stats_getUnevenness(&fpstune_stats[combination][FPSTUNE_MODE_LIMIT]) <
        fpstune_stats_getUnevenness(&fpstune_stats[other][FPSTUNE_MODE_LIMIT]);
}

/**
 * The combination used from now on: of those that hold the limit about as evenly as the most even one and have about the
 * most FPS without a limit (when it was measured), the one that changes the fewest settings of the player.
 */
int fpstune_stats_chooseCombination()
{
    // Only the timer: nothing was measured yet, the settings of the player with the timer on
    if (fpstune_test_isTimerOnly(&fpstune_test)) {
        return fpstune_settings_getValueIndex(FPSTUNE_TIMER, 1) * fpstune_settings_getStep(FPSTUNE_TIMER);
    }

    float even = -1;
    for (int c = 0; c < fpstune_count; c++) {
        float unevenness = fpstune_stats_getUnevenness(&fpstune_stats[c][FPSTUNE_MODE_LIMIT]);
        if (fpstune_stats_isCandidate(c) && (even < 0 || unevenness < even)) even = unevenness;
    }
    if (even < 0) {
        return 0;
    }

    float mostFps = 0;
    for (int c = 0; c < fpstune_count; c++) {
        float fps = fpstune_stats[c][FPSTUNE_MODE_FREE].fps;
        if (fpstune_stats_isEven(c, even) && fps > mostFps) mostFps = fps;
    }

    int best = -1;
    for (int c = 0; c < fpstune_count; c++) {
        if (!fpstune_stats_isEven(c, even) ||
            fpstune_stats[c][FPSTUNE_MODE_FREE].fps * (100 + FPSTUNE_STATS_MORE_FPS_PERCENT) / 100 < mostFps) {
            continue;
        }
        if (best < 0 || fpstune_stats_isBetter(c, best, mostFps)) best = c;
    }
    return best;
}
