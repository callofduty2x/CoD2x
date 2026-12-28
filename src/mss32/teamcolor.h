#ifndef TEAMCOLOR_H
#define TEAMCOLOR_H

// Colors of the teams picked by the player and the player colors of a match, see teamcolor.cpp

#include "../shared/cod2_definitions.h"

struct dvar_s;

struct dvar_s* teamcolor_getOwnDvar(int team);
struct dvar_s* teamcolor_getDvar(int team);
bool teamcolor_getPlayerColor(int clientNum, vec4_t color);

void teamcolor_frame();
void teamcolor_init();
void teamcolor_patch();

#endif
