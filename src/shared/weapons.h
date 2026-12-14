#ifndef WEAPONS_H
#define WEAPONS_H

#include "cod2_entity.h"
#include "cod2_weapon.h"

int Bullet_GetDamage(const weaponParms* wp, float dist);
void Bullet_Fire_Extended(gentity_t* source, gentity_t* attacker, float* start, const float* end, float spread,
    int recursion, const weaponParms* wp, const gentity_t* weaponEnt, int gameTime);

void weapons_unload();
void weapons_init();
void weapons_patch();

#endif
