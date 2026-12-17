#ifndef WALLBANG_H
#define WALLBANG_H

#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_weapon.h"

void wallbang_bulletFire(gentity_t* source, gentity_t* attacker, float* start, const float* end, float spread,
    int recursion, const weaponParms* wp, const gentity_t* weaponEnt, int gameTime);
void wallbang_bulletReset(const float* start);
bool wallbang_isBehindWall();
int wallbang_damage(const weaponParms* wp, const float* hitPos, float spread);
void wallbang_penetrate(gentity_t* source, gentity_t* attacker, const float* start, const float* end, const float* hitPos,
    const trace_t* tr, float spread, int recursion, const weaponParms* wp, const gentity_t* weaponEnt, int gameTime);
void wallbang_debugPathBehindWall(const float* start, const float* hitPos);
void wallbang_debugHit(gentity_t* attacker, const gentity_t* traceEnt, const float* hitPos, int damage, int partGroup, int healthBefore);
void wallbang_init();
void wallbang_patch();

#endif
