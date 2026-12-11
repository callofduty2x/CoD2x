#ifndef TEAMCOLOR_H
#define TEAMCOLOR_H

// Colors of the teams picked by the player, see teamcolor.cpp

struct dvar_s;

struct dvar_s* teamcolor_getDvar(int team);

void teamcolor_init();
void teamcolor_patch();

#endif
