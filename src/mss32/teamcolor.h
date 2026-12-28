#ifndef TEAMCOLOR_H
#define TEAMCOLOR_H

// Colors of the teams picked by the player and the player colors set by the scripts of the server, see teamcolor.cpp

#include <string>

#include "../shared/cod2_definitions.h"

struct dvar_s;

struct dvar_s* teamcolor_getOwnDvar(int team);
struct dvar_s* teamcolor_getDvar(int team);
bool teamcolor_getPlayerColor(int clientNum, vec4_t color);
#if DEBUG
std::string teamcolor_getPlayerText(int clientNum);
#endif

void teamcolor_frame();
void teamcolor_init();
void teamcolor_patch();

#endif
