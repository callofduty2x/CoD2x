#ifndef OWNERDRAW_COLOR_PICKER_H
#define OWNERDRAW_COLOR_PICKER_H

#include "ownerdraw.h"

// Color box of a cvar (ownerdraw 503) and the color picker it opens (ownerdraw 504), see ownerdraw_color_picker.cpp

void ownerdraw_color_picker_drawBox(const ownerDraw_t& draw);
void ownerdraw_color_picker_drawPicker(const ownerDraw_t& draw);
bool ownerdraw_color_picker_handleKey(menuDef_t* menu, int key, int down);

void ownerdraw_color_picker_init();

#endif
