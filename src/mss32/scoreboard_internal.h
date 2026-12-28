#ifndef SCOREBOARD_INTERNAL_H
#define SCOREBOARD_INTERNAL_H

// Parts of the scoreboard of the server that use each other, only for scoreboard*.cpp:
//   scoreboard.cpp         data from the server (client_data.h) and the hooks of the scoreboard of the game
//   scoreboard_draw.cpp    drawing of the data
//   scoreboard_debug.cpp   console command that prints both for the tests (debug builds)

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "scoreboard.h"
#include "teams.h"
#include "../shared/data_format.h"

// Where a column or a section of the footer is shown
struct scoreboardTargets_t {
    std::string letters;            // SCOREBOARD_TARGET_LETTERS
    bool has(scoreboardTarget_e target) const { return letters.find(SCOREBOARD_TARGET_LETTERS[target]) != std::string::npos; }
};

struct scoreboardColumn_t {
    std::string name;
    bool icon = false;
    float width = 0.0f;             // 0 = the rest of the scoreboard
    char align = 'c';               // l / c / r
    float margin = SCOREBOARD_COLUMN_MARGIN / 1000.0f;      // from the edge on the side of the align to the content, not used for c
    std::string heading;            // not localized yet
    int headingRow = 0;             // 0 = the first line, 1 = the second one
    float headingScale = 0.0f;      // of the text
    float scale = 0.0f;             // of the values, an icon is as high as the rows
    scoreboardTargets_t targets;
    bool line = false;              // under the heading
    bool autohide = false;          // not shown when it is empty
    int cell = -1;                  // number of the column whose place it is drawn in, that one always has its own. -1 = its own place
};

// A background of the rows
struct scoreboardBackground_t {
    std::string name;
    char style = 0;                 // f = the whole row, g = fades out from the left edge, another one is not drawn
    float length = 0.0f;            // of the fade, 1 = the width of the row
    float alpha = 0.0f;
    scoreboardTargets_t targets;
};

// SERVER_DATA_SCOREBOARD_DEF
struct scoreboardDef_t {
    bool active = false;
    float tabWidth = SCOREBOARD_WIDTH_DEFAULT;
    float intermissionWidth = SCOREBOARD_WIDTH_DEFAULT;
    std::string order;
    float teamsScale = SCOREBOARD_FONT_TEAMS / 1000.0f;     // of the text
    float footerScale = SCOREBOARD_FONT_FOOTER / 1000.0f;
    std::string contextMenu;        // of a clicked player, "" = none
    std::vector<scoreboardColumn_t> columns;
    std::vector<scoreboardBackground_t> backgrounds;        // the later ones are over the ones before them
};

struct scoreboardRound_t {
    int team = 0;                   // number of the team (1 / 2), 0 = draw
    int icon = -1;                  // index of the icon, -1 = none
};

struct scoreboardTimeout_t {
    int rounds = 0;                 // number of the rounds before it
    int team = 1;                   // number of the team (1 / 2)
    int icon = -1;                  // index of the icon, -1 = none
};

// A half or an overtime
struct scoreboardSection_t {
    int halfRounds = 0;             // rounds of a half
    bool overtime = false;
    std::vector<scoreboardRound_t> rounds;
    std::vector<scoreboardTimeout_t> timeouts;
    int score[3] = {};              // by the number of the team

    // Boxes: also the rounds that were not played yet
    int slots() const { return std::max(std::max((int)rounds.size(), overtime ? 2 * halfRounds : halfRounds), 1); }
};

// SERVER_DATA_SCOREBOARD_PROGRESS
struct scoreboardProgress_t {
    bool shown = false;
    std::string teams[3] = { "", "allies", "axis" };    // names of the teams (teams.h) by their numbers 1 and 2
    std::vector<std::string> icons;
    std::vector<scoreboardSection_t> sections;
};

// A record of SERVER_DATA_SCOREBOARD_FOOTER
struct scoreboardFooter_t {
    std::string name;
    scoreboardTargets_t targets;
    std::string text;               // markdown, not localized yet
};

struct scoreboardValue_t {
    std::string text;               // not localized yet, an icon: the name of its material
    float size = 1.0f;              // of an icon, 1 = as the others in the column
    bool hasColor = false;          // of an icon, false = white or the color of the code in front of the name
    float color[3] = {};
};

// What a row has in a background
struct scoreboardBackgroundValue_t {
    bool shown = false;
    float color[3] = {};
    float alpha = -1.0f;            // -1 = the one of the background

    float getAlpha(const scoreboardBackground_t& background) const { return alpha < 0.0f ? background.alpha : alpha; }
};

// A record of SERVER_DATA_SCOREBOARD_TABLE
struct scoreboardRow_t {
    int clientNum = -1;             // -1 = made by the script, or a player in a snapshot
    int tag = 0;                    // number of the player in the slot, 1 = a player in a snapshot
    char relation = 0;              // t / e / o / s / 0, see scoreboard_format.h
    std::string teamName;           // of a row without a client number
    scoreboardBackgroundValue_t backgrounds[SCOREBOARD_BACKGROUNDS_MAX];    // one for each background
    std::vector<scoreboardValue_t> values;      // one for each column

    bool isPlayer() const { return clientNum >= 0 || tag > 0; }
};

// All what is drawn: the scoreboard of now or a snapshot of a previous map
struct scoreboardData_t {
    int snapshot = 0;               // its id, 0 = the scoreboard of now
    scoreboardDef_t def;
    scoreboardProgress_t progress;
    std::vector<scoreboardFooter_t> footers;
    std::vector<scoreboardRow_t> rows;
    std::vector<teamsTeam_t> snapshotTeams;

    const std::vector<teamsTeam_t>& getTeams() const { return snapshot ? snapshotTeams : teams_getAll(); }
};

// A record of SERVER_DATA_SCOREBOARD_SNAPSHOTS
struct scoreboardSnapshot_t {
    int id = 0;
    std::string label;              // not localized yet
    bool received = false;          // the data are here
    scoreboardData_t data;
};

// scoreboard.cpp
extern scoreboardData_t scoreboard_current;
extern std::vector<scoreboardSnapshot_t> scoreboard_snapshots;
scoreboardSnapshot_t* scoreboard_getSnapshot(int id);
int scoreboard_getRowTeam(const scoreboardData_t& data, const scoreboardRow_t& row);
std::string scoreboard_getObjective();
std::string scoreboard_localize(const std::string& text);

// scoreboard_draw.cpp
std::vector<int> scoreboard_draw_getTeams(const scoreboardData_t& data);
bool scoreboard_draw_isIntermission();
#if DEBUG
// Columns and values (texts and icons) of the last drawn scoreboard, printed by the command "scoreboard" for the tests
// cell = the column whose place it is in, "" = its own, the margin is the one of the place
struct scoreboardDrawnColumn_t { std::string name; float x; float width; std::string cell; float margin; };
struct scoreboardDrawnHeading_t { std::string name; float x; float width; float line; };    // x = its left edge, line = x of the vertical line, -1 = none
struct scoreboardDrawnValue_t { int clientNum; std::string column; float width; float maxWidth; float fullWidth; float x; };   // full = if it was not made smaller
struct scoreboardDrawnBackground_t { int clientNum; std::string text; };        // in the order they were drawn, also the highlight of the own row
struct scoreboardDrawnHeights_t { float headings, team, row, footer; };
struct scoreboardDrawnTab_t { std::string text; float x; float y; int snapshot; bool selected; };     // the middle of the button
extern int scoreboard_draw_snapshot;    // the drawn one
extern std::vector<scoreboardDrawnTab_t> scoreboard_draw_tabs;
extern scoreboardDrawnHeights_t scoreboard_draw_heights;
extern std::vector<scoreboardDrawnColumn_t> scoreboard_draw_columns;
extern std::vector<scoreboardDrawnHeading_t> scoreboard_draw_headingTexts;
extern std::vector<scoreboardDrawnValue_t> scoreboard_draw_values;
extern std::vector<scoreboardDrawnBackground_t> scoreboard_draw_backgrounds;
extern int scoreboard_draw_count;       // how many times it was drawn

// scoreboard_debug.cpp
void scoreboard_debug_cmdPrint();
#endif

#endif
