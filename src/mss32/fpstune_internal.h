#ifndef FPSTUNE_INTERNAL_H
#define FPSTUNE_INTERNAL_H

// Parts of the command "fpstune" that use each other, only for fpstune*.cpp:
//   fpstune.cpp            what the tuning does (the comment on the top), its state, the command
//   fpstune_test.cpp       what a test measures and how long it takes
//   fpstune_settings.cpp   the measured settings, their values and the combinations of them
//   fpstune_stats.cpp      frames of a measurement, the numbers from them, the choice of the best combination
//   fpstune_sweep.cpp      the resolutions of the timer, measured with the best combination
//   fpstune_game.cpp       the map, the scene in it and the cvars of the game changed for the measuring
//   fpstune_menu.cpp       the menu with the buttons and the popups that choose the test
//   fpstune_text.cpp       the texts on the screen
//   fpstune_draw.cpp       drawing of the texts and of the matrix of the combinations

#include <windows.h>

#define FPSTUNE_MAP                 "mp_toujane"
#define FPSTUNE_VALUES              4           // values of one setting, the first one is the current value
#define FPSTUNE_COMBINATIONS        72          // 2 timers * 3 sleep types * 3 priorities * 4 processor choices
#define FPSTUNE_BOTS                10
#define FPSTUNE_WARMUP_MS           10000       // the scene is built after the map is loaded
#define FPSTUNE_SETTLE_MS           300         // after a combination is set, not measured
#define FPSTUNE_SERVER_FRAMES       3           // frames not counted after a frame of the own server
#define FPSTUNE_LIST_VALUES         17          // resolutions of the timer in fpstune_sweep_list
#define FPSTUNE_FINE_VALUES         40          // ... measured around the best ones of the list, in steps of 0.001 ms
#define FPSTUNE_FINAL_VALUES        8           // the most even ones and the one of the player are measured again ...
#define FPSTUNE_FINAL_MS            4000        // ... measurement of one of them
#define FPSTUNE_SWEEP_VALUES        (FPSTUNE_LIST_VALUES + 1 + FPSTUNE_FINE_VALUES)     // the most resolutions measured, + the one of the player
#define FPSTUNE_EVEN_PERCENT        25          // a combination holds the limit as evenly as the best one: unevenness at most
#define FPSTUNE_EVEN_FPS            4.0f        // ... this much more than the best one + this many FPS
#define FPSTUNE_BUCKETS             2001        // histogram of the frame times, the last one is everything longer
#define FPSTUNE_MATRIX_LINES        3           // text lines of a cell of the matrix
#define FPSTUNE_LINES               56

// State of the tuning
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

// What the player wants, ui_fpstune_goal
enum {
    FPSTUNE_GOAL_STABLE,        // measured with the FPS limit
    FPSTUNE_GOAL_MAX,           // ... without an FPS limit
    FPSTUNE_GOAL_BOTH,
    FPSTUNE_GOALS
};

// How long one combination is measured, ui_fpstune_length
enum {
    FPSTUNE_LENGTH_SHORT,
    FPSTUNE_LENGTH_NORMAL,
    FPSTUNE_LENGTH_LONG,
    FPSTUNE_LENGTHS
};

// Resolutions of the timer, ui_fpstune_timer
enum {
    FPSTUNE_RESOLUTIONS_NONE,   // the timer stays as it is
    FPSTUNE_RESOLUTIONS_LIST,   // fpstune_sweep_list
    FPSTUNE_RESOLUTIONS_FINE,   // ... and around the best ones in steps of 0.001 ms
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

// What is measured
typedef struct {
    int goal;                               // FPSTUNE_GOAL_*
    int length;                             // FPSTUNE_LENGTH_*
    int resolutions;                        // FPSTUNE_RESOLUTIONS_*, not measured for the max FPS
    bool settings[FPSTUNE_SETTINGS];        // the settings in the combinations, the other ones stay as they are
} fpstune_test_t;

// Times of the measurements of a test, 0 = not measured
typedef struct {
    int blockMsec[FPSTUNE_MODES];           // one combination
    int listMsec;                           // one resolution of the list
    int fineMsec;                           // one of the fine resolutions
    int finalCount;                         // resolutions in the last round with the one of the player, FPSTUNE_FINAL_MS each
} fpstune_times_t;

// Frames of one measurement
typedef struct {
    int frames;
    int bucketUsec;                         // width of a bucket of the histogram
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
    float lostMsec;                         // stutter, ms per second (FPSTUNE_MODE_LIMIT), not in an average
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

// Line drawn on the screen
typedef struct {
    int type;
    int color;
    bool marked;                            // lighter background
    bool matrix;                            // the head of the table, the matrix starts on this line
    char text[256];
    char cells[FPSTUNE_CELLS][128];
} fpstune_line_t;


// ---------------------------------------------------------------------------
// fpstune.cpp
// ---------------------------------------------------------------------------

extern int fpstune_state;
extern LONGLONG fpstune_stateTicks;         // start of the state / of a measurement
extern fpstune_test_t fpstune_test;         // the test that runs or ran last
extern fpstune_times_t fpstune_times;       // ... its times
extern int fpstune_totalSeconds;            // ... time of the whole measuring
extern int fpstune_limit;                   // FPS limit of FPSTUNE_MODE_LIMIT
extern int fpstune_count;                   // combinations
extern int fpstune_order[FPSTUNE_COMBINATIONS];     // combinations in the order they are measured
extern int fpstune_position;                // in fpstune_order
extern int fpstune_mode;                    // measurement that runs, FPSTUNE_MODE_*: all combinations without a limit, then with it
extern int fpstune_best;                    // combination used from now on (after the measuring)
extern bool fpstune_finished;               // all combinations are measured
extern bool fpstune_restorable;             // the tuning changed settings, "fpstune restore" puts them back

int fpstune_getNextMode(int mode);
int fpstune_getTimeLeft();


// ---------------------------------------------------------------------------
// fpstune_test.cpp
// ---------------------------------------------------------------------------

extern const char* const fpstune_test_goalNames[FPSTUNE_GOALS];
extern const char* const fpstune_test_lengthNames[FPSTUNE_LENGTHS];

fpstune_test_t fpstune_test_getPreset(int goal, int length);
int fpstune_test_getCount(const fpstune_test_t* test);
bool fpstune_test_hasMode(const fpstune_test_t* test, int mode);
bool fpstune_test_isTimerOnly(const fpstune_test_t* test);
fpstune_times_t fpstune_test_getTimes(const fpstune_test_t* test, int limit);
int fpstune_test_getSeconds(const fpstune_test_t* test, int limit);


// ---------------------------------------------------------------------------
// fpstune_settings.cpp
// ---------------------------------------------------------------------------

extern fpstune_setting_t fpstune_settings[FPSTUNE_SETTINGS];
extern float fpstune_settings_timerBefore;  // com_timerResolutionValue of the player before the tuning

void fpstune_settings_fill(const fpstune_test_t* test);
int fpstune_settings_getValues(int setting, bool tested, int* values);
int fpstune_settings_getValueIndex(int setting, int value);
void fpstune_settings_setTimerValue(float value);
void fpstune_settings_restore();
void fpstune_settings_reset();
const char* fpstune_settings_getValueName(int setting, int value);
const char* fpstune_settings_getShortName(int setting, int value);
const char* fpstune_settings_getCommand(int setting, int value);
const char* fpstune_settings_getDvarsText();
int fpstune_settings_orderCombinations(int* order);
int fpstune_settings_getStep(int setting);
int fpstune_settings_getCombinationValue(int combination, int setting);
void fpstune_settings_setCombination(int combination);
const char* fpstune_settings_getCombinationName(int combination);
int fpstune_settings_getChangeCount(int combination);


// ---------------------------------------------------------------------------
// fpstune_stats.cpp
// ---------------------------------------------------------------------------

extern fpstune_stats_t fpstune_stats[FPSTUNE_COMBINATIONS][FPSTUNE_MODES];

void fpstune_stats_clear();
fpstune_block_t* fpstune_stats_getBlock(int combination, int mode);
void fpstune_stats_clearBlock(fpstune_block_t* block, int bucketUsec);
void fpstune_stats_startBlock(int combination, int mode);
void fpstune_stats_addFrame(fpstune_block_t* block, int usec);
void fpstune_stats_computeBlock(const fpstune_block_t* block, fpstune_stats_t* stats);
void fpstune_stats_compute();
float fpstune_stats_getUnevenness(const fpstune_stats_t* stats);
int fpstune_stats_chooseCombination();


// ---------------------------------------------------------------------------
// fpstune_sweep.cpp
// ---------------------------------------------------------------------------

extern bool fpstune_sweep_fine;             // the fine resolutions are added to fpstune_sweep_values
extern bool fpstune_sweep_final;            // the last round runs or is done: fpstune_sweep_values are only the most even ones
extern float fpstune_sweep_values[FPSTUNE_SWEEP_VALUES];
extern fpstune_stats_t fpstune_sweep_stats[FPSTUNE_SWEEP_VALUES];
extern fpstune_block_t fpstune_sweep_block; // the resolution measured right now
extern int fpstune_sweep_count;             // 0 = not measured (yet)
extern int fpstune_sweep_position;
extern int fpstune_sweep_best;              // index of the resolution used from now on, -1 = not chosen (yet, or nothing could be measured)
extern bool fpstune_sweep_changed;          // the sweep found a better resolution than the one of the player

void fpstune_sweep_reset();
bool fpstune_sweep_start();
bool fpstune_sweep_next();
int fpstune_sweep_getBlockMsec();
int fpstune_sweep_getEvenest(int* list, int size);


// ---------------------------------------------------------------------------
// fpstune_game.cpp
// ---------------------------------------------------------------------------

extern int fpstune_game_sceneStep;          // steps of the scene done

bool fpstune_game_isInMap();
bool fpstune_game_isOnMapServer();
void fpstune_game_startMap();
void fpstune_game_prepare();
void fpstune_game_restore();
void fpstune_game_updateScene(int msec);
void fpstune_game_removeScene(bool leaving);
void fpstune_game_end(bool leaveMap);
int fpstune_game_getPlayerLimit();
void fpstune_game_setMaxFps(int value);
void fpstune_game_restorePlayerMaxFps();


// ---------------------------------------------------------------------------
// fpstune_menu.cpp
// ---------------------------------------------------------------------------

int fpstune_menu_getGoal();
fpstune_test_t fpstune_menu_getAdvanced();
void fpstune_menu_updatePopups();
void fpstune_menu_update();
void fpstune_menu_init();


// ---------------------------------------------------------------------------
// fpstune_text.cpp
// ---------------------------------------------------------------------------

extern fpstune_line_t fpstune_text_lines[FPSTUNE_LINES];
extern int fpstune_text_count;
extern float fpstune_text_progress;         // 0 - 1
extern LONGLONG fpstune_text_ticks;         // last fpstune_text_update

bool fpstune_text_getGpuSchedulingHint(char* line1, int size1, char* line2, int size2);
void fpstune_text_setStopped(const char* reason);
void fpstune_text_update();

#endif
