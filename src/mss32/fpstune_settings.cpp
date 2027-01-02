#include "fpstune_internal.h"

#include <stdio.h>

#include "shared.h"
#include "affinity.h"
#include "frame_limiter.h"
#include "timer.h"
#include "../shared/cod2_dvars.h"

// The settings fpstune measures. A combination is one number: the indexes of the values of all settings, like the digits
// of a number. Combination 0 are the settings of the player.

fpstune_setting_t fpstune_settings[FPSTUNE_SETTINGS];
float fpstune_settings_timerBefore;


/** Name of the value of the setting. */
const char* fpstune_settings_getValueName(int setting, int value)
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

/** Short name for the head of the matrix. */
const char* fpstune_settings_getShortName(int setting, int value)
{
    static const char* priorities[AFFINITY_PRIORITY_COUNT] = { "normal", "above", "high" };
    static const char* processors[AFFINITY_COUNT] = { "all", "perf", "no HT", "perf no HT" };

    switch (setting) {
        case FPSTUNE_PRIORITY:  return priorities[value];
        case FPSTUNE_AFFINITY:  return processors[value];
        default:                return fpstune_settings_getValueName(setting, value);
    }
}

static int fpstune_settings_getValue(int setting)
{
    switch (setting) {
        case FPSTUNE_TIMER:     return com_timerResolution->value.boolean ? 1 : 0;
        case FPSTUNE_LIMITER:   return com_frameSleepType->value.integer;
        case FPSTUNE_PRIORITY:  return com_priority->value.integer;
        default:                return com_affinity->value.integer;
    }
}

// Sets the value of a setting, it is used from the next frame at the latest
static void fpstune_settings_setValue(int setting, int value)
{
    if (fpstune_settings_getValue(setting) == value) {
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

/** Sets the resolution of the timer (com_timerResolutionValue), applied by timer_frame. */
void fpstune_settings_setTimerValue(float value)
{
    if (com_timerResolutionValue->value.decimal != value) {
        Dvar_SetFloat(com_timerResolutionValue, value);
    }
}

/** Puts the settings from before the tuning back. */
void fpstune_settings_restore()
{
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_settings_setValue(s, fpstune_settings[s].values[0]);
    }
    fpstune_settings_setTimerValue(fpstune_settings_timerBefore);
}

/** Sets the defaults of the game. */
void fpstune_settings_reset()
{
    fpstune_settings_setValue(FPSTUNE_TIMER, 1);
    fpstune_settings_setValue(FPSTUNE_LIMITER, FRAME_LIMITER_GAME);
    fpstune_settings_setValue(FPSTUNE_PRIORITY, AFFINITY_PRIORITY_START);
    fpstune_settings_setValue(FPSTUNE_AFFINITY, AFFINITY_ALL);
    fpstune_settings_setTimerValue(com_timerResolutionValue->defaultValue.decimal);
}

/** Values of the setting: the current one first, then, when it is tested, the other ones the computer has. Returns their number. */
int fpstune_settings_getValues(int setting, bool tested, int* values)
{
    static const int counts[FPSTUNE_SETTINGS] = { 2, FRAME_LIMITER_COUNT, AFFINITY_PRIORITY_COUNT, AFFINITY_COUNT };
    int count = 0;

    values[count++] = fpstune_settings_getValue(setting);
    for (int value = 0; tested && value < counts[setting] && count < FPSTUNE_VALUES; value++) {
        if (value != values[0] && (setting != FPSTUNE_AFFINITY || affinity_isAvailable(value))) {
            values[count++] = value;
        }
    }
    return count;
}

/** Fills the settings with the values the test measures, the current ones are the ones of the player. */
void fpstune_settings_fill(const fpstune_test_t* test)
{
    static const struct { const char* name; const char* title; const char* dvar; } texts[FPSTUNE_SETTINGS] = {
        { "timer ", "TIMER OF WINDOWS", "com_timerResolution" },
        { "sleep ", "FRAME SLEEP OF THE FPS LIMIT", "com_frameSleepType" },
        { "priority ", "PRIORITY OF THE GAME", "com_priority" },
        { "", "PROCESSORS THE GAME RUNS ON", "com_affinity" },
    };

    memset(fpstune_settings, 0, sizeof(fpstune_settings));
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_settings[s].name = texts[s].name;
        fpstune_settings[s].title = texts[s].title;
        fpstune_settings[s].dvar = texts[s].dvar;
        fpstune_settings[s].count = fpstune_settings_getValues(s, test->settings[s], fpstune_settings[s].values);
    }
    fpstune_settings_timerBefore = com_timerResolutionValue->value.decimal;
}

/** Index of the cvar value in the values of the setting, -1 = not measured. */
int fpstune_settings_getValueIndex(int setting, int value)
{
    for (int v = 0; v < fpstune_settings[setting].count; v++) {
        if (fpstune_settings[setting].values[v] == value) return v;
    }
    return -1;
}

/** "/com_priority 1" */
const char* fpstune_settings_getCommand(int setting, int value)
{
    static char command[48];

    snprintf(command, sizeof(command), "/%s %i", fpstune_settings[setting].dvar, value);
    return command;
}

/** "com_timerResolution 1, com_frameSleepType 0, ..." with the current values. */
const char* fpstune_settings_getDvarsText()
{
    static char text[200];

    snprintf(text, sizeof(text), "com_timerResolution %i, com_timerResolutionValue %g, com_frameSleepType %i, com_priority %i, com_affinity %i",
        fpstune_settings_getValue(FPSTUNE_TIMER), com_timerResolutionValue->value.decimal, fpstune_settings_getValue(FPSTUNE_LIMITER),
        fpstune_settings_getValue(FPSTUNE_PRIORITY), fpstune_settings_getValue(FPSTUNE_AFFINITY));
    return text;
}

/** Step of the combination number that changes only this setting. */
int fpstune_settings_getStep(int setting)
{
    int step = 1;

    for (int s = 0; s < setting; s++) {
        step *= fpstune_settings[s].count;
    }
    return step;
}

/** Index of the value of the setting in the combination. */
int fpstune_settings_getCombinationValue(int combination, int setting)
{
    return combination / fpstune_settings_getStep(setting) % fpstune_settings[setting].count;
}

/** Sets the values of the combination. */
void fpstune_settings_setCombination(int combination)
{
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_settings_setValue(s, fpstune_settings[s].values[fpstune_settings_getCombinationValue(combination, s)]);
    }
}

/** "timer 0.5 ms  +  priority high  +  all processors" */
const char* fpstune_settings_getCombinationName(int combination)
{
    static char name[224];
    int length = 0;

    name[0] = '\0';
    for (int s = 0; s < FPSTUNE_SETTINGS && length < (int)sizeof(name) - 1; s++) {
        length += snprintf(name + length, sizeof(name) - length, "%s%s%s", s ? "  +  " : "", fpstune_settings[s].name,
            fpstune_settings_getValueName(s, fpstune_settings[s].values[fpstune_settings_getCombinationValue(combination, s)]));
    }
    return name;
}

/** Number of the settings of the player the combination changes. */
int fpstune_settings_getChangeCount(int combination)
{
    int count = 0;

    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        if (fpstune_settings_getCombinationValue(combination, s)) count++;
    }
    return count;
}

/**
 * Every combination once, in the order of the matrix: its rows (sleep type, timer), in a row its columns (priority,
 * processors), each in the order of the values of the cvar. Returns their number, at most FPSTUNE_COMBINATIONS.
 */
int fpstune_settings_orderCombinations(int* order)
{
    static const int matrixOrder[FPSTUNE_SETTINGS] = { FPSTUNE_LIMITER, FPSTUNE_TIMER, FPSTUNE_PRIORITY, FPSTUNE_AFFINITY };
    int count = 0;

    for (int value = 0; value < FPSTUNE_VALUES * FPSTUNE_VALUES * FPSTUNE_VALUES * FPSTUNE_VALUES; value++) {
        int combination = 0, rest = value;
        for (int i = FPSTUNE_SETTINGS - 1; i >= 0 && combination >= 0; i--) {
            int v = fpstune_settings_getValueIndex(matrixOrder[i], rest % FPSTUNE_VALUES);
            rest /= FPSTUNE_VALUES;
            combination = v < 0 ? -1 : combination + v * fpstune_settings_getStep(matrixOrder[i]);
        }
        if (combination >= 0 && count < FPSTUNE_COMBINATIONS) {
            order[count++] = combination;
        }
    }
    return count;
}
