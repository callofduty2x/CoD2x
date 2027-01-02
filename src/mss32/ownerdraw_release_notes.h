#ifndef OWNERDRAW_RELEASE_NOTES_H
#define OWNERDRAW_RELEASE_NOTES_H

#include <string>
#include <vector>

#include "ownerdraw.h"

// Release notes of the CoD2x versions for the menus, see ownerdraw_release_notes.cpp

void ownerdraw_release_notes_setChangeList(const std::vector<std::string>& lines);

std::string ownerdraw_release_notes_getTestUrl();   // debug builds: cl_versionsUrl, empty otherwise

void ownerdraw_release_notes_drawChanges(const ownerDraw_t& draw);
void ownerdraw_release_notes_drawVersions(const ownerDraw_t& draw);
bool ownerdraw_release_notes_handleKey(menuDef_t* menu, int key, int down);

void ownerdraw_release_notes_frame();
void ownerdraw_release_notes_init();

#endif
