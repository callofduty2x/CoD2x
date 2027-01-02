#include "fpstune_internal.h"

#include <stdio.h>
#include <stdarg.h>

#include "shared.h"
#include "system.h"

// Texts of fpstune on the screen: what is going on, the table of the settings and their values, the resolutions of the
// timer and what the player can do with the result. Drawn by fpstune_draw.cpp.

#define FPSTUNE_TEXT_EVENEST        12          // the most even resolutions shown while the fine ones are measured
#define FPSTUNE_TEXT_RESOLUTIONS    6           // resolutions on one line

fpstune_line_t fpstune_text_lines[FPSTUNE_LINES];
int fpstune_text_count;
float fpstune_text_progress;
LONGLONG fpstune_text_ticks;


// Adds a line with one text over the whole width
static fpstune_line_t* fpstune_text_addLine(int color, const char* format, ...)
{
    static fpstune_line_t overflow;
    fpstune_line_t* line = fpstune_text_count < FPSTUNE_LINES ? &fpstune_text_lines[fpstune_text_count++] : &overflow;
    va_list args;

    memset(line, 0, sizeof(*line));
    line->type = FPSTUNE_LINE_TEXT;
    line->color = color;
    va_start(args, format);
    vsnprintf(line->text, sizeof(line->text), format, args);
    va_end(args);
    return line;
}

static void fpstune_text_addEmptyLine()
{
    fpstune_text_addLine(FPSTUNE_COLOR_TEXT, "");
}

// Adds a row of the table, its other cells are filled by fpstune_text_setCell
static fpstune_line_t* fpstune_text_addRow(int color, const char* name, const char* command)
{
    fpstune_line_t* line = fpstune_text_addLine(color, "");

    line->type = FPSTUNE_LINE_ROW;
    snprintf(line->cells[FPSTUNE_CELL_NAME], sizeof(line->cells[0]), "%s", name);
    snprintf(line->cells[FPSTUNE_CELL_COMMAND], sizeof(line->cells[0]), "%s", command);
    return line;
}

static void fpstune_text_setNote(fpstune_line_t* line, const char* note)
{
    snprintf(line->cells[FPSTUNE_CELL_NOTE], sizeof(line->cells[0]), "%s", note);
}

/**
 * Hardware-accelerated GPU scheduling of Windows is not measured, it changes only after a restart of Windows: the player is told
 * how to compare it with the other state. False when there is nothing to choose from.
 */
bool fpstune_text_getGpuSchedulingHint(char* line1, int size1, char* line2, int size2)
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

// FPS of the measurement that runs
static void fpstune_text_addFpsNow(const fpstune_stats_t* stats)
{
    if (stats->count) {
        fpstune_text_addLine(FPSTUNE_COLOR_ACTIVE, "FPS now:   %.0f average,   %.0f min,   %.0f max", stats->fps, stats->minFps, stats->maxFps);
    } else {
        fpstune_text_addLine(FPSTUNE_COLOR_ACTIVE, "FPS now:   ...");
    }
}

// The time left, the progress bar and what is measured right now
static void fpstune_text_addProgress()
{
    static const char* goals[FPSTUNE_GOALS] = { "STABLE FPS", "MAX FPS", "STABLE AND MAX FPS" };
    static const char* lengths[FPSTUNE_LENGTHS] = { "SHORT", "NORMAL", "LONG" };
    int left = fpstune_getTimeLeft();

    fpstune_text_progress = fpstune_totalSeconds > 0 ? 1.0f - (float)left / fpstune_totalSeconds : 0;
    fpstune_text_addLine(FPSTUNE_COLOR_TITLE, "FPS TUNE, %s, %s TEST      %i:%02i left      do not touch the game      Cancel = stop",
        fpstune_test_isTimerOnly(&fpstune_test) ? "TIMER RESOLUTION" : goals[fpstune_test.goal], lengths[fpstune_test.length], left / 60, left % 60);
    fpstune_text_addLine(FPSTUNE_COLOR_TEXT, "")->type = FPSTUNE_LINE_BAR;

    switch (fpstune_state) {
        case FPSTUNE_LOADING:
            fpstune_text_addLine(FPSTUNE_COLOR_ACTIVE, "Loading the map " FPSTUNE_MAP " ...");
            fpstune_text_addEmptyLine();
            break;

        case FPSTUNE_WARMUP:
            if (fpstune_game_sceneStep) {
                fpstune_text_addLine(FPSTUNE_COLOR_ACTIVE, "Preparing the scene: %i bots and smoke ...", FPSTUNE_BOTS);
            } else {
                fpstune_text_addLine(FPSTUNE_COLOR_ACTIVE, "Waiting for the game to calm down ...");
            }
            fpstune_text_addEmptyLine();
            break;

        case FPSTUNE_SWEEP: {
            fpstune_stats_t* stats = &fpstune_sweep_stats[fpstune_sweep_position];
            fpstune_stats_computeBlock(&fpstune_sweep_block, stats);
            fpstune_text_addLine(FPSTUNE_COLOR_ACTIVE, "%s %i of %i, with FPS limit %i:   %g ms",
                fpstune_sweep_final ? "Last round, the most even timer resolutions again:" :
                    (fpstune_sweep_fine ? "Timer resolutions around the best ones:" : "Timer resolution"), fpstune_sweep_position + 1,
                fpstune_sweep_count, fpstune_limit, fpstune_sweep_values[fpstune_sweep_position]);
            fpstune_text_addFpsNow(stats);
            break;
        }

        default: {
            int combination = fpstune_order[fpstune_position];
            int modes = fpstune_test.goal == FPSTUNE_GOAL_BOTH ? 2 : 1;
            int test = (fpstune_mode - fpstune_getNextMode(-1)) * fpstune_count + fpstune_position + 1;
            char mode[32];
            snprintf(mode, sizeof(mode), fpstune_mode == FPSTUNE_MODE_LIMIT ? "with FPS limit %i" : "without FPS limit", fpstune_limit);
            fpstune_text_addLine(FPSTUNE_COLOR_ACTIVE, "Test %i of %i, %s:   %s", test, fpstune_count * modes, mode,
                fpstune_settings_getCombinationName(combination));
            fpstune_text_addFpsNow(&fpstune_stats[combination][fpstune_mode]);
            break;
        }
    }
}

// Row of the table: a value of a setting. testing is the combination measured right now, -1 = none. A setting with only
// the value of the player is not tested.
static void fpstune_text_addValue(int s, int v, int testing)
{
    const fpstune_setting_t* setting = &fpstune_settings[s];
    bool now = testing >= 0 && setting->count > 1 && fpstune_settings_getCombinationValue(testing, s) == v;
    bool used = fpstune_finished && v == setting->best;
    bool measured = setting->stats[v][FPSTUNE_MODE_FREE].count || setting->stats[v][FPSTUNE_MODE_LIMIT].count;
    int color = now ? FPSTUNE_COLOR_ACTIVE : (used ? FPSTUNE_COLOR_GOOD : (measured ? FPSTUNE_COLOR_TEXT : FPSTUNE_COLOR_DIM));

    char name[128];
    snprintf(name, sizeof(name), "%s %s", now ? ">" : " ", fpstune_settings_getValueName(s, setting->values[v]));
    fpstune_line_t* line = fpstune_text_addRow(color, name, fpstune_settings_getCommand(s, setting->values[v]));
    line->marked = now || used;
    if (used) {
        fpstune_text_setNote(line, v ? "<- BETTER, USED NOW" : "<- USED (your setting)");
    } else if (v == 0 && setting->count > 1) {
        fpstune_text_setNote(line, fpstune_finished ? "(your setting before)" : (now ? "<- testing (your setting)" : "(your setting)"));
    } else if (now) {
        fpstune_text_setNote(line, "<- testing");
    }
}

// The table of all settings and their values
static void fpstune_text_addTable()
{
    int testing = fpstune_state == FPSTUNE_TESTING ? fpstune_order[fpstune_position] : -1;

    fpstune_text_addRow(FPSTUNE_COLOR_DIM, "setting", "command")->matrix = true;
    for (int s = 0; s < FPSTUNE_SETTINGS; s++) {
        fpstune_line_t* line = fpstune_text_addRow(FPSTUNE_COLOR_TITLE, fpstune_settings[s].title, "");
        if (fpstune_settings[s].count < 2) {
            fpstune_text_setNote(line, fpstune_test.settings[s] ? "nothing to choose from" : "not tested");
        }
        // In the order of the values of the cvar
        for (int value = 0; value < FPSTUNE_VALUES; value++) {
            int v = fpstune_settings_getValueIndex(s, value);
            if (v >= 0) fpstune_text_addValue(s, v, testing);
        }
    }
}

// What the matrix right of the table shows. tableStart is the line of the head of the table.
static void fpstune_text_addMatrixNotes(int tableStart)
{
    bool free = fpstune_test_hasMode(&fpstune_test, FPSTUNE_MODE_FREE);

    // Under the matrix (its head and the rows of the sleep types and timers)
    int matrixLines = 2 + fpstune_settings[FPSTUNE_LIMITER].count * fpstune_settings[FPSTUNE_TIMER].count * FPSTUNE_MATRIX_LINES;
    while (fpstune_text_count - tableStart < matrixLines && fpstune_text_count < FPSTUNE_LINES) {
        fpstune_text_addEmptyLine();
    }

    fpstune_text_addEmptyLine();
    if (fpstune_test_hasMode(&fpstune_test, FPSTUNE_MODE_LIMIT)) {
        fpstune_text_addLine(FPSTUNE_COLOR_DIM, "Every combination is a cell of the matrix:  average FPS with FPS limit %i,  min - max with it (the slowest / fastest 1%% of the frames)%s", fpstune_limit, free ? "," : ".");
        fpstune_text_addLine(FPSTUNE_COLOR_DIM, "%sColor = how evenly the limit is held (min - max close, average close to %i), green is best.", free ? "average FPS without a limit.  " : "", fpstune_limit);
        fpstune_text_addLine(FPSTUNE_COLOR_DIM, "Used = of the combinations about as even as the most even one%s, the one that changes the fewest of your settings.",
            free ? " and with about the most FPS without a limit" : "");
    } else {
        fpstune_text_addLine(FPSTUNE_COLOR_DIM, "Every combination is a cell of the matrix:  average FPS without an FPS limit,  min - max (the slowest / fastest 1%% of the frames).");
        fpstune_text_addLine(FPSTUNE_COLOR_DIM, "Color = the average FPS compared with the most FPS, green is best.");
        fpstune_text_addLine(FPSTUNE_COLOR_DIM, "Used = of the combinations with about the most FPS, the one that changes the fewest of your settings.");
    }
    fpstune_text_addLine(FPSTUNE_COLOR_DIM, "White frame = testing now,  green = used now,  grey = your settings before.");
}

// The sweep: the resolutions with their unevenness. With the fine ones there are too many of them: the most even ones so far.
static void fpstune_text_addSweep()
{
    int list[FPSTUNE_TEXT_EVENEST];
    bool evenest = fpstune_sweep_fine && !fpstune_sweep_final;
    int count = evenest ? fpstune_sweep_getEvenest(list, FPSTUNE_TEXT_EVENEST) : fpstune_sweep_count;

    fpstune_text_addEmptyLine();
    fpstune_text_addLine(FPSTUNE_COLOR_TITLE, "RESOLUTION OF THE TIMER (/com_timerResolutionValue) with %s%s:  unevenness of the FPS limit in FPS, lower is better",
        fpstune_test_isTimerOnly(&fpstune_test) ? "your settings" : "the best combination", evenest ? ", the best ones so far" : "");

    char text[256] = "";
    int length = 0;
    for (int n = 0; n < count; n++) {
        int i = evenest ? list[n] : n;
        const fpstune_stats_t* stats = &fpstune_sweep_stats[i];
        const char* mark = i == fpstune_sweep_best ? "*" : (fpstune_state == FPSTUNE_SWEEP && i == fpstune_sweep_position ? ">" : " ");

        if (length < (int)sizeof(text) - 1) {
            if (stats->count) {
                length += snprintf(text + length, sizeof(text) - length, "%s%4g ms %5.1f     ", mark, fpstune_sweep_values[i], fpstune_stats_getUnevenness(stats));
            } else {
                length += snprintf(text + length, sizeof(text) - length, "%s%4g ms   ...     ", mark, fpstune_sweep_values[i]);
            }
        }
        if (n + 1 == count || (n + 1) % FPSTUNE_TEXT_RESOLUTIONS == 0) {
            fpstune_text_addLine(FPSTUNE_COLOR_TEXT, "%s", text);
            length = 0;
        }
    }
    if (fpstune_sweep_best < 0) {
        return;
    }
    if (fpstune_sweep_changed) {
        fpstune_text_addLine(FPSTUNE_COLOR_GOOD, "* %g ms  <- BETTER, USED NOW (before %g ms)", fpstune_sweep_values[fpstune_sweep_best], fpstune_settings_timerBefore);
    } else {
        fpstune_text_addLine(FPSTUNE_COLOR_GOOD, "* %g ms  <- USED (your setting)", fpstune_sweep_values[fpstune_sweep_best]);
    }
}

// What the player can do with the result
static void fpstune_text_addResultHelp(bool changed)
{
    char hint1[128], hint2[128];

    if (fpstune_text_getGpuSchedulingHint(hint1, sizeof(hint1), hint2, sizeof(hint2))) {
        fpstune_text_addEmptyLine();
        fpstune_text_addLine(FPSTUNE_COLOR_TITLE, "%s", hint1);
        fpstune_text_addLine(FPSTUNE_COLOR_TITLE, "%s", hint2);
    }
    fpstune_text_addEmptyLine();
    fpstune_text_addLine(FPSTUNE_COLOR_TEXT, "The game is as before again (FPS limit, FPS counter). The buttons below:");
    if (changed) {
        fpstune_text_addRow(FPSTUNE_COLOR_ACTIVE, "  Save", "keep the new settings and leave the map");
        fpstune_text_addRow(FPSTUNE_COLOR_ACTIVE, "  Restore", "put your settings from before back and leave the map");
    } else {
        fpstune_text_addRow(FPSTUNE_COLOR_ACTIVE, "  Close", "close this and leave the map");
    }
    fpstune_text_addRow(FPSTUNE_COLOR_ACTIVE, "  Run Again", "measure again, starting from the settings used now");
    fpstune_text_addRow(FPSTUNE_COLOR_TEXT, "  /fpstune reset",
        "(console) set the defaults of the game (timer 0.5 ms, frame sleep of the game, priority normal, all processors)");
}

/** The texts of a stopped tuning. */
void fpstune_text_setStopped(const char* reason)
{
    fpstune_text_count = 0;
    fpstune_text_addLine(FPSTUNE_COLOR_BAD, "FPS TUNE STOPPED: %s", reason);
    fpstune_text_addLine(FPSTUNE_COLOR_TEXT, "The settings are as they were before.");
}

/** The texts of a running tuning or of its result. */
void fpstune_text_update()
{
    bool result = fpstune_state == FPSTUNE_RESULT;
    int changed = 0;

    fpstune_text_count = 0;
    fpstune_text_ticks = qpc_getTicks();
    if (fpstune_state == FPSTUNE_TESTING) {
        fpstune_stats_compute();
    }

    if (result) {
        changed = fpstune_settings_getChangeCount(fpstune_best) + (fpstune_sweep_changed ? 1 : 0);
        fpstune_text_addLine(FPSTUNE_COLOR_TITLE, "FPS TUNE FINISHED");
        if (changed) {
            fpstune_text_addLine(FPSTUNE_COLOR_GOOD, "%i setting%s changed to a better one and saved to your config (the green rows).", changed, changed > 1 ? "s were" : " was");
        } else if (fpstune_test_isTimerOnly(&fpstune_test) && fpstune_sweep_best < 0) {
            fpstune_text_addLine(FPSTUNE_COLOR_BAD, "Nothing was changed: the timer could not be measured, the FPS are too low.");
        } else {
            fpstune_text_addLine(FPSTUNE_COLOR_GOOD, "Nothing was changed: your settings are already the best ones for this computer.");
        }
    } else {
        fpstune_text_addProgress();
    }
    fpstune_text_addEmptyLine();

    int tableStart = fpstune_text_count;
    fpstune_text_addTable();
    if (!fpstune_test_isTimerOnly(&fpstune_test)) {
        fpstune_text_addMatrixNotes(tableStart);
    }
    if (fpstune_sweep_count) {
        fpstune_text_addSweep();
    }
    if (result) {
        fpstune_text_addResultHelp(changed > 0);
    }
}
