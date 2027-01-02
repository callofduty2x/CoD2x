#ifndef WINDOW_H
#define WINDOW_H

#include <windows.h>

void Mouse_SetMenuCursorPos(float x, float y);
void window_getMenuCursor(float* x, float* y);

void window_frame();
void window_rendered();
void window_unload();
void window_init();
void window_patch();

#endif