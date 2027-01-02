#ifndef UPDATER_H
#define UPDATER_H

#include "shared.h"

void updater_install(const char* url, const char* version, bool verify = true);
void updater_restartGame();

void updater_renderer();
void updater_frame();
void updater_unload();
void updater_init();
void updater_patch();

#endif // UPDATER_H