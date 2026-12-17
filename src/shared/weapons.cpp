#include "weapons.h"

#include "shared.h"
#include "cod2_common.h"
#include "cod2_cmd.h"
#include "cod2_math.h"
#include "cod2_entity.h"
#include "cod2_dvars.h"
#include "cod2_server.h"
#include "wallbang.h"
#include <math.h>
#include <stdio.h>


// Toggle for custom pellet distribution (true) vs original random spread (false)
dvar_t* g_shotgun_spread_fix;

#define MAX_BULLET_RECURSIONS   12



// ===========================================================================================
// Multi-Circle Pellet Distribution
// ===========================================================================================

/**
 * Unified hardcoded 8-pellet pattern function with selectable variant and rotation.
 * variant == 0: original pattern (5 outer + 3 inner)
 * variant == 1: alternate pattern (4-cardinal outer + 4-diagonal inner)
 */
static void weapons_pelletPosition8(int pelletIdx, float rotationAngle, int variant, float* outX, float* outY)
{
    static const float pattern0[8][2] = {
        {  0.000f,  -0.800f },
        {  0.000f,   0.000f },
        {  0.000f,   0.400f },
        {  0.000f,  -0.400f },
        { -0.400f,   0.000f },
        {  0.400f,   0.000f },
        { -0.600f,   0.600f },
        {  0.600f,   0.600f }
    };

    static const float pattern1[8][2] = {
        { -0.100f,   0.000f },
        {  0.100f,   0.000f },
        {  0.000f,   0.500f },
        {  0.000f,  -0.500f },
        { -0.800f,   0.600f },
        {  0.800f,   0.600f },
        { -0.800f,  -0.600f },
        {  0.800f,  -0.600f }
    };

    const float (*pattern)[2] = (variant == 0) ? pattern0 : pattern1;

    float baseX = pattern[pelletIdx][0];
    float baseY = pattern[pelletIdx][1];
    
    // Apply rotation
    float cosTheta = cosf(rotationAngle);
    float sinTheta = sinf(rotationAngle);

    *outX = baseX * cosTheta - baseY * sinTheta;
    *outY = baseX * sinTheta + baseY * cosTheta;
}


// ===========================================================================================
// Original game functions
// ===========================================================================================


static float randomf()
{
	return (float)(int)rand() / (float)RAND_MAX;
}
static inline void FastSinCos(const float value, float *pSin, float *pCos)
{
	*pSin = sin(value);
	*pCos = cos(value);
}
static void gunrandom( float *x, float *y )
{
	float sinT, cosT, r, theta;

	theta = randomf() * 360;
	r = randomf();

	FastSinCos(theta * RADINDEG, &sinT, &cosT);

	*x = r * cosT;
	*y = r * sinT;
}


/*
===============
Bullet_Endpos
===============
*/
void Bullet_Endpos( float spread, vec3_t end, const weaponParms *wp, float maxRange, int shotIndex )
{
	float right;
	float up;

	float aimOffset = tan( spread * RADINDEG ) * maxRange;

	gunrandom(&right, &up);

	right *= aimOffset;
	up    *= aimOffset;

	VectorMA(wp->muzzleTrace, maxRange, wp->forward, end);

	VectorMA(end, right, wp->right, end);
	VectorMA(end, up, wp->up, end);
}


/*
===============
Bullet_GetDamage
===============
*/
// 00527490    int32_t Bullet_GetDamage(struct weaponParms const* wp @ edx, float dist)
int Bullet_GetDamage( const weaponParms *wp, float dist )
{
	float lerpAmount;
	float range;

	if ( wp->weapDef->maxDamageRange > dist )
	{
		return wp->weapDef->damage;
	}

	if ( wp->weapDef->minDamageRange <= dist )
	{
		return wp->weapDef->minDamage;
	}

	range = wp->weapDef->minDamageRange - wp->weapDef->maxDamageRange;

	if ( range == 0 )
	{
		return wp->weapDef->damage;
	}

	lerpAmount = (dist - wp->weapDef->maxDamageRange) / range;

	// lerp() is inlined in the Windows build
	return (int)( (1.0f - lerpAmount) * wp->weapDef->damage + wp->weapDef->minDamage * lerpAmount );
}


/*
==============
Bullet_Fire_Extended
	A modified Bullet_Fire with more parameters.
	The original Bullet_Fire still passes through here and functions as it always has.

	uses for this include shooting through entities (windows, doors, other players, etc.) and reflecting bullets
==============
*/
// 005276f0    void Bullet_Fire_Extended(struct gentity_s* source, struct gentity_s* attacker, float* start, float const* end, float spread, int32_t recursion, struct weaponParms const* wp, struct gentity_s const* weaponEnt, int32_t gameTime)
void Bullet_Fire_Extended(gentity_t* source, gentity_t* attacker, float* start, const float* end, float spread,
    int recursion, const weaponParms* wp, const gentity_t* weaponEnt, int gameTime)
{
	int mod, event, damage;
	int dflags = 0;
	float dot;
	vec3_t hitPos, reflect, dist;
	gentity_t *traceEnt, *tent;
	trace_t tr;

	if ( recursion > MAX_BULLET_RECURSIONS )
	{
		Com_DPrintf("Bullet_Fire_Extended: Too many resursions, bullet aborted\n");
		return;
	}

	// CoD2x: New bullet, reset wall penetration
	if ( recursion == 0 )
	{
		wallbang_bulletReset(start);
	}
	// CoD2x: End

	if ( wp->weapDef->rifleBullet )
	{
		mod = MOD_RIFLE_BULLET;
		dflags = DAMAGE_PASSTHRU;
	}
	else
	{
		mod = MOD_PISTOL_BULLET;
	}

	if ( wp->weapDef->armorPiercing )
	{
		dflags |= DAMAGE_NO_ARMOR;
	}

	// CoD2x: Mark damage of bullet that penetrated a wall, so GSC can tell it apart (iDFlags & 64)
	if ( wallbang_isBehindWall() )
	{
		dflags |= DAMAGE_WALLBANG;
	}
	// CoD2x: End

	// G_LocationalTrace() is inlined in the Windows build
	if ( wp->weapDef->rifleBullet )
		SV_Trace(&tr, start, vec3_origin, vec3_origin, end, source->s.number, MASK_SHOT, 1, riflePriorityMap, 1);
	else
		SV_Trace(&tr, start, vec3_origin, vec3_origin, end, source->s.number, MASK_SHOT, 1, bulletPriorityMap, 1);

	Vec3Lerp(start, end, tr.fraction, hitPos);

	// CoD2x: Debug drawing of the bullet path behind a wall (sv_wallbang_debug)
	if ( wallbang_isBehindWall() )
	{
		wallbang_debugPathBehindWall(start, hitPos);
	}
	// CoD2x: End

	G_CheckHitTriggerDamage(attacker, start, hitPos, wp->weapDef->damage, mod);

	traceEnt = &g_entities[tr.entityNum];

	VectorSubtract(end, start, reflect);
	Vec3NormalizeTo(reflect, reflect);

	VectorMA(reflect, DotProduct(reflect, tr.normal) * -2.0f, tr.normal, reflect);

	// send bullet impact
	if ( !( tr.surfaceFlags & SURF_SKY ) && !traceEnt->client && tr.fraction < 1.0f )
	{
		if ( wp->weapDef->rifleBullet )
			event = EV_SHOTGUN_HIT;
		else
			event = EV_BULLET_HIT_LARGE;

		tent = G_TempEntity(hitPos, event);

		tent->s.eventParm  = DirToByte(tr.normal);
		tent->s.eventParm2 = DirToByte(reflect);

		if ( traceEnt->s.eType == ET_PLAYER_CORPSE )
			tent->s.surfType = SURF_TYPE_FLESH;
		else
			tent->s.surfType = SURF_TYPEINDEX( tr.surfaceFlags );

		tent->s.otherEntityNum = weaponEnt->s.number;
	}

	// glass, bullet continues 0.125 units behind the surface
	if ( tr.contents & CONTENTS_GLASS )
	{
		VectorSubtract(end, start, reflect);
		Vec3NormalizeTo(reflect, reflect);

		dot = DotProduct(tr.normal, reflect);

		if ( -dot >= 0.125f )
			VectorMA(hitPos, 0.25f / -dot, reflect, start);
		else
			VectorMA(hitPos, 0, reflect, start);

		Bullet_Fire_Extended(source, attacker, start, end, spread, recursion + 1, wp, weaponEnt, gameTime);
		return;
	}

	if ( !traceEnt->takedamage )
	{
		// CoD2x: Bullet penetration through walls
		wallbang_penetrate(source, attacker, start, end, hitPos, &tr, spread, recursion, wp, weaponEnt, gameTime);
		// CoD2x: End
		return;
	}

	if ( traceEnt == attacker )
	{
		return;
	}

	VectorSubtract( start, hitPos, dist );
	damage = Bullet_GetDamage( wp, VectorLength(dist) ) * spread;

	// CoD2x: Bullet that penetrated a wall - range falloff is measured from where it was fired (not from the wall exit)
	// and the damage falls linearly to zero as the penetration power is used
	if ( wallbang_isBehindWall() )
	{
		damage = wallbang_damage( wp, hitPos, spread );

		// G_Damage would raise it to 1 for entities
		if ( damage <= 0 )
		{
			return;
		}
	}
	// CoD2x: End

	// CoD2x: Debug print of the hit in the list of walls the bullet went through (sv_wallbang_debug)
	int health = traceEnt->health;
	// CoD2x: End

	G_Damage( traceEnt, attacker, attacker, wp->forward, hitPos, damage, dflags, mod, tr.partGroup, level_time - gameTime );

	// CoD2x: Debug label of the bullet damage at the hit and the print of the health the hit took
	// (after the hit location multiplier and the GSC damage callback)
	wallbang_debugHit(attacker, traceEnt, hitPos, damage, tr.partGroup, health);
	// CoD2x: End

	if ( !traceEnt->client )
	{
		return;
	}

	// rifle bullets pass through players
	if ( !( dflags & DAMAGE_PASSTHRU ) )
	{
		return;
	}

	if ( !Dvar_GetInt("scr_friendlyfire") && OnSameTeam(traceEnt, attacker) )
	{
		return;
	}

	// start new bullet at position this hit the player and continue to the end position (ignoring the player in next trace)
	Bullet_Fire_Extended( traceEnt, attacker, hitPos, end, spread * 0.5f, recursion + 1, wp, weaponEnt, gameTime );
}


/*
===============
G_BulletFireSpread
===============
*/
void G_BulletFireSpread(gentity_t* weaponEnt, gentity_t* attacker, weaponParms* wp, int gameTime, float spread)
{
    vec3_t start;
    int shotCount;

	VectorCopy(wp->muzzleTrace, start);

    shotCount = wp->weapDef->shotCount;
    float minDamageRange = wp->weapDef->minDamageRange;
    
    // CoD2x start
    // Check if custom pellet spread is enabled and weapon is a shotgun (8 pellets)
    if (g_shotgun_spread_fix->value.boolean && shotCount == 8)
    {
        // Compute aim offset radius once (converts angular spread to world distance)
        float aimOffset = tanf(spread * RADINDEG) * minDamageRange;

        // Generate random rotation angle once per shot group (0 to 2π)
        float rotationAngle = (shotCount == 8) ? (randomf() * 2.0f * M_PI) : 0.0f;

        // Randomly choose between 2 patterns
        int patternVariant = (randomf() < 0.5f) ? 0 : 1;

        // Fire each pellet with calculated position from chosen pattern
        for (int i = 0; i < shotCount; i++)
        {
            vec3_t end;
            float pelletX, pelletY;

            weapons_pelletPosition8(i, rotationAngle, patternVariant, &pelletX, &pelletY);

            // Transform 2D pattern coords to 3D world space using weapon orientation
            // Formula: end = muzzleTrace + forward*range + right*x*radius + up*y*radius
            VectorMA(wp->muzzleTrace, minDamageRange, wp->forward, end);
            VectorMA(end, pelletX * aimOffset, wp->right, end);
            VectorMA(end, pelletY * aimOffset, wp->up, end);

            // Fire bullet to calculated endpoint
            wallbang_bulletFire(weaponEnt, attacker, start, end, 1.0f, 0, wp, weaponEnt, gameTime);
        }
    }
    // CoD2x end
    else
    {
        // Random spread using game's default gunrandom() function
        for (int i = 0; i < shotCount; i++)
        {
            vec3_t end;
            
            // Use original bullet spread calculation
            Bullet_Endpos(spread, end, wp, minDamageRange, i);
            
            // Fire bullet
            wallbang_bulletFire(weaponEnt, attacker, start, end, 1.0f, 0, wp, weaponEnt, gameTime);
        }
    }
}


// 00527af0    weaponDef* G_BulletFireSpread(weaponParms* wp @ eax, gentity_t* weaponEnt, gentity_t* attacker, int gameTime, float spread)
#if COD2X_WIN32
void __cdecl G_BulletFireSpread_Win32(gentity_t* weaponEnt, gentity_t* attacker, int gameTime, float spread)
{
    weaponParms* wp;
    ASM(movr, wp, "eax");
    
    G_BulletFireSpread(weaponEnt, attacker, wp, gameTime, spread);
}
#endif





/** Called once when hot-reloading is activated. */
void weapons_unload()
{

}


/**
 * Initialize weapons module on game start.
 */
void weapons_init()
{
	g_shotgun_spread_fix = Dvar_RegisterBool("g_shotgun_spread_fix", true, (enum dvarFlags_e)(DVAR_CHEAT | DVAR_CHANGEABLE_RESET));
}


/**
 * Apply memory patches to hook weapon spread functions.
 */
void weapons_patch()
{
    // Hook G_BulletFireSpread to replace shotgun spread calculation
    patch_call(ADDR(0x00527baf, 0x081204d0), (unsigned int)WL(G_BulletFireSpread_Win32, G_BulletFireSpread));
}
