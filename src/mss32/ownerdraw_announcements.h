#ifndef OWNERDRAW_ANNOUNCEMENTS_H
#define OWNERDRAW_ANNOUNCEMENTS_H

#include <vector>

#include "../shared/updater_https.h"
#include "ownerdraw.h"

// CoD2x panel of the main menu, see ownerdraw_announcements.cpp

void ownerdraw_announcements_setContent(const std::vector<UpdaterContentItem>& events, const std::vector<UpdaterContentItem>& announcements);

void ownerdraw_announcements_draw(const ownerDraw_t& draw);
bool ownerdraw_announcements_handleKey(menuDef_t* menu, int key, int down);

#endif
