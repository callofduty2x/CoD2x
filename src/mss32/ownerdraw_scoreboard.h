#ifndef OWNERDRAW_SCOREBOARD_H
#define OWNERDRAW_SCOREBOARD_H

#include "ownerdraw.h"

// Menu item with the scoreboard of the server (ownerdraw 506), see ownerdraw_scoreboard.cpp

void ownerdraw_scoreboard_draw(const ownerDraw_t& draw);
bool ownerdraw_scoreboard_handleKey(int key, int down);

#endif
