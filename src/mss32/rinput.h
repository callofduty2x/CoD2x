#ifndef RINPUT_H
#define RINPUT_H

#include <windows.h>

void rinput_onInput(LPARAM lParam);
void rinput_onMainWindowDestroy();
bool rinput_isEnabled();
void rinput_getLastOffset(long* x, long* y);
void rinput_mouseLoop();
void rinput_unload();
void rinput_init();
void rinput_patch();

#endif
