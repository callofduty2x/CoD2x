#ifndef GAME_H
#define GAME_H

#include "shared.h"
#include "cod2_dvars.h"

// Protocol of the server: 0 = vanilla 1.3 (or CoD2x older than 1.4.5.1), N = CoD2x 1.4.N.x (see game.cpp)
extern dvar_t* g_cod2x;

void game_init();
void game_patch();

#endif
