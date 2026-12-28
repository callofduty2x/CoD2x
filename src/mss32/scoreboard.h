#ifndef SCOREBOARD_H
#define SCOREBOARD_H

// Scoreboard defined by the scripts of the server, see scoreboard.cpp. The format of the data is in ../shared/scoreboard_format.h.

#include <string>
#include <vector>

#include "drawing.h"
#include "markdown.h"
#include "../shared/scoreboard_format.h"

// A drawn row of a player
struct scoreboardHit_t {
    screenRect_t rect;              // real screen pixels
    int clientNum;
};

// A drawn button of a map
struct scoreboardTab_t {
    screenRect_t rect;
    int snapshot;                   // id of the saved scoreboard, 0 = the one of now
};

// Where the scoreboard is drawn. The scoreboard over the game has the title, the objective and the server, the one in a menu only the table.
struct scoreboardView_t {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;   // of the content (without the frame), units of the 640x480 screen
    int horzAlign = 0, vertAlign = 0;
    float alpha = 1.0f;
    scoreboardTarget_e target = SCOREBOARD_TARGET_TAB;
    bool isMenu() const { return target == SCOREBOARD_TARGET_MENU; }

    int scroll = 0;                 // first shown item (a heading of a team or a row), corrected by the drawing
    bool overflow = false;          // out: there are more items under the last one
    bool scrollbar = false;         // out: not all items fit

    // Mouse of a menu
    bool hasCursor = false;
    float cursorX = 0.0f, cursorY = 0.0f;
    int marked = -1;                // client number of the player with the open context menu, -1 = none
    std::vector<scoreboardHit_t> hits;
    markdownInput_t links;          // of the text under the players

    // Saved scoreboards of the previous maps, only in a menu
    int snapshot = 0;               // id of the wanted one, 0 = the scoreboard of now
    int shownSnapshot = 0;          // out: the drawn one, the last one until the data of the wanted one are here
    std::vector<scoreboardTab_t> tabs;
};

bool scoreboard_isActive();
void scoreboard_draw(scoreboardView_t* view);
char scoreboard_getRelation(int clientNum);
int scoreboard_getTag(int clientNum);
bool scoreboard_getValue(int clientNum, const std::string& column, std::string* value);
const std::string& scoreboard_getContextMenu();

void scoreboard_init();
void scoreboard_frame();
void scoreboard_patch();

#endif
