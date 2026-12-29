#include "wallbang.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "weapons.h"
#include "cod2_common.h"
#include "cod2_math.h"
#include "cod2_dvars.h"
#include "cod2_server.h"
#include "cod2_client.h"


// Bullet penetration through walls
static dvar_t* sv_wallbang;
static dvar_t* sv_wallbang_depth;
static dvar_t* sv_wallbang_damage;
static dvar_t* sv_wallbang_maxWalls;
static dvar_t* sv_wallbang_debug;
static dvar_t* sv_wallbang_surface[SURF_TYPECOUNT];

// Surface type names (as in bulletTrace()["surfacetype"]) and their default max wall thickness multiplier.
// Relative to wood, by the thickness of the material that stops a 7.62mm rifle bullet (US Army field manuals):
// timber ~40 in, packed earth ~30 in, clay ~18 in, dry sand ~15 in, gravel ~12 in, brick ~8 in, concrete ~6 in, steel ~0.5 in.
// 1 unit is about 1 inch, wood 1 = sv_wallbang_depth (24) units.
static const struct { const char* name; float depthScale; } wallbang_surfaces[SURF_TYPECOUNT] = {
    { "none",     10.0f },  // caulk, nodraw and textures without surface type - as if not there (weapon clip and sky are never penetrable)
    { "bark",     1.0f  },  // tree trunk, solid wood
    { "brick",    0.25f },
    { "carpet",   4.0f  },  // soft materials barely slow the bullet down
    { "cloth",    4.0f  },
    { "concrete", 0.15f },
    { "dirt",     0.6f  },
    { "flesh",    1.0f  },
    { "foliage",  4.0f  },
    { "glass",    2.0f  },  // glass contents are passed by the engine itself, this is for solid brushes with glass surface
    { "grass",    0.6f  },  // ground covered by grass, as dirt
    { "gravel",   0.3f  },
    { "ice",      0.5f  },
    { "metal",    0.1f  },  // steel would be ~0.02, only thin sheet metal (doors, fences, car body) is penetrable
    { "mud",      0.45f },  // wet clay
    { "paper",    4.0f  },
    { "plaster",  0.8f  },  // plastered walls of houses, plaster on stone or mud brick
    { "rock",     0.1f  },
    { "sand",     0.4f  },
    { "snow",     1.5f  },  // low density
    { "water",    0.5f  },  // bullet breaks up in about 1 m of water
    { "wood",     1.0f  },
    { "asphalt",  0.15f },  // as concrete
};

// Penetration state of the bullet being fired - reset when Bullet_Fire_Extended is called with recursion 0
static struct {
    int walls;          // number of penetrated walls
    float power;        // remaining penetration power, 1 = full, each wall uses thickness / max thickness
    vec3_t start;       // where the bullet was fired from, for damage range falloff behind a wall
} wallbang_bullet;

#define WALLBANG_MAX_SOLIDS     8   // max touching brushes / overlapping models one wall can be made of
#define WALLBANG_DEBUG_RANGE    256 // max thickness measured for walls that are too thick (debug only)
#define WALLBANG_DEBUG_DURATION 10000 // how long the debug lines are visible, in ms
#define WALLBANG_DEBUG_LINES    16   // max debug prints of one bullet (walls, hit players and the reason it stopped)
#define WALLBANG_DEBUG_LABELS   24   // max damage labels of one bullet (start, entry and exit of each wall, hit players, end)
#define WALLBANG_DEBUG_VISIBLE  128  // max damage labels visible at once (engine limit is 256 debug texts)

struct wallbangLabel_t {
    vec3_t origin;
    const float* color;
    char text[16];
    int endTime;    // svs_time when the label disappears
};

// Debug prints of the bullet being fired - printed together when the bullet is done, numbered when it went through more walls
static struct {
    int clientNum;
    bool wallHit;   // printed only when the bullet hit a wall, not for every hit of a player
    int count;
    char lines[WALLBANG_DEBUG_LINES][160];
    int labelCount;
    wallbangLabel_t labels[WALLBANG_DEBUG_LABELS]; // damage at the points of the bullet path, shown with the debug lines
} wallbang_debug;

// Damage labels being shown - the engine removes debug texts every server frame, they are added again until endTime
static wallbangLabel_t wallbang_labels[WALLBANG_DEBUG_VISIBLE];
static int wallbang_labelsNext; // oldest label, overwritten by the next one

// Debug drawing colors
static const vec4_t wallbang_colPath    = { 1, 1, 1, 1 };       // bullet path before a wall
static const vec4_t wallbang_colEntry   = { 1, 0, 0, 1 };       // entry point
static const vec4_t wallbang_colReach   = { 1, 1, 0, 1 };       // trace (1) - how far the bullet can still go in the wall
static const vec4_t wallbang_colInside  = { 1, 0.5f, 0, 1 };    // path inside the wall, entry -> exit
static const vec4_t wallbang_colExit    = { 0, 1, 0, 1 };       // exit point
static const vec4_t wallbang_colStop    = { 1, 0, 1, 1 };       // where the penetration failed
static const vec4_t wallbang_colBehind  = { 0, 0.6f, 1, 1 };    // bullet path behind a wall



/**
 * Saves the result of the wall penetration for the shooter (sv_wallbang_debug 1), printed by wallbang_debugFlush.
 */
static void wallbang_debugPrint(const gentity_t* attacker, const char* format, ...)
{
    if (!sv_wallbang_debug->value.boolean || !attacker->client || wallbang_debug.count >= WALLBANG_DEBUG_LINES)
        return;

    va_list args;
    va_start(args, format);
    vsnprintf(wallbang_debug.lines[wallbang_debug.count], sizeof(wallbang_debug.lines[0]), format, args);
    va_end(args);

    wallbang_debug.clientNum = attacker->s.number;
    wallbang_debug.count++;
}

/**
 * Prints the saved results of the bullet to the shooter. Results of a bullet that went through more walls are numbered
 * and the following lines are indented under the first one:
 *   WB: 1. | plaster | 8.3 | ...
 *          2. | wood | 5.2 | ...
 */
static void wallbang_debugFlush()
{
    if (!wallbang_debug.wallHit)
        return;

    for (int i = 0; i < wallbang_debug.count; i++)
    {
        const char* text;
        if (wallbang_debug.count == 1)
            text = va("^3WB:^7 %s", wallbang_debug.lines[i]);
        else if (i == 0)
            text = va("^3WB:^7 1. | %s", wallbang_debug.lines[i]);
        else
            text = va("       %i. | %s", i + 1, wallbang_debug.lines[i]);

        SV_GameSendServerCommand(wallbang_debug.clientNum, SV_CMD_CAN_IGNORE, va("%c \"%s\"", 101, text));
    }
    wallbang_debug.count = 0;

    // Show the damage labels of the bullet
    for (int i = 0; i < wallbang_debug.labelCount; i++)
    {
        wallbang_labels[wallbang_labelsNext] = wallbang_debug.labels[i];
        wallbang_labels[wallbang_labelsNext].endTime = svs_time + WALLBANG_DEBUG_DURATION;
        wallbang_labelsNext = (wallbang_labelsNext + 1) % WALLBANG_DEBUG_VISIBLE;
    }
    wallbang_debug.labelCount = 0;
}


/**
 * Saves the damage label of a point of the bullet path (sv_wallbang_debug 1), shown by wallbang_debugFlush when the bullet hit a wall.
 * Only on the listen server, the labels are drawn by the local client.
 */
static void wallbang_debugLabel(const float* origin, const float* color, int damage)
{
#if COD2X_WIN32
    if (!sv_wallbang_debug->value.boolean || wallbang_debug.labelCount >= WALLBANG_DEBUG_LABELS)
        return;

    wallbangLabel_t* label = &wallbang_debug.labels[wallbang_debug.labelCount++];
    VectorCopy(origin, label->origin);
    label->origin[2] += 4; // above the debug point
    label->color = color;
    snprintf(label->text, sizeof(label->text), "%i", damage);
#endif
}

/**
 * Damage of the bullet at the point of its path, as in Bullet_Fire_Extended (range falloff from where the bullet was fired,
 * lowered by the penetration power behind a wall), before the hit location multiplier.
 */
static int wallbang_damageAt(const weaponParms* wp, const float* point, float spread, int walls, float power)
{
    vec3_t dist;
    VectorSubtract(wallbang_bullet.start, point, dist);

    if (walls > 0)
        return Bullet_GetDamage(wp, VectorLength(dist)) * spread * sv_wallbang_damage->value.decimal * power;
    return Bullet_GetDamage(wp, VectorLength(dist)) * spread;
}


/**
 * Debug drawing of the penetration as cg_debugBullets (sv_wallbang_debug 1).
 * Only on the listen server, the lines are drawn by the local client (dedicated server has no renderer, it does nothing).
 * Lines are visible through walls.
 */
static void wallbang_debugLine(const float* start, const float* end, const float* color)
{
#if COD2X_WIN32
    if (!sv_wallbang_debug->value.boolean)
        return;

    // Duration is counted in server frames
    CL_AddDebugLine(start, end, color, WALLBANG_DEBUG_DURATION * Dvar_GetInt("sv_fps") / 1000, 0, 1);
#endif
}

static void wallbang_debugPoint(const float* point, const float* color)
{
    const float size = 3;
    for (int axis = 0; axis < 3; axis++)
    {
        vec3_t start, end;
        VectorCopy(point, start);
        VectorCopy(point, end);
        start[axis] -= size;
        end[axis] += size;
        wallbang_debugLine(start, end, color);
    }
}


/**
 * Real thickness of a solid that could not be penetrated, for the debug print only (sv_wallbang_debug 1).
 * Same traces as wallbang_penetrate, but with WALLBANG_DEBUG_RANGE instead of the distance the bullet can still go.
 * Returns -1 if the exit is not found in the range.
 */
static float wallbang_debugMeasureThickness(const float* entry, float cosAngle, const float* dir, int passEntityNum, int mask)
{
    if (!sv_wallbang_debug->value.boolean)
        return -1;

    trace_t solidTrace, exitTrace;
    vec3_t from, inside, next, delta;
    float thickness = 0;

    VectorCopy(entry, from);

    for (int solid = 0; solid < WALLBANG_MAX_SOLIDS && thickness < WALLBANG_DEBUG_RANGE; solid++)
    {
        VectorMA(from, 0.25f / fmaxf(cosAngle, 0.125f), dir, inside);
        VectorMA(inside, WALLBANG_DEBUG_RANGE - thickness, dir, next);

        SV_Trace(&solidTrace, inside, vec3_origin, vec3_origin, next, passEntityNum, mask, 0, NULL, 1);
        if (solidTrace.allsolid)
            return -1;
        Vec3Lerp(inside, next, solidTrace.fraction, next);

        SV_Trace(&exitTrace, next, vec3_origin, vec3_origin, from, passEntityNum, mask, 0, NULL, 1);
        if (exitTrace.fraction < 1.0f && !exitTrace.startsolid) {
            vec3_t exitPos;
            Vec3Lerp(next, from, exitTrace.fraction, exitPos);
            VectorSubtract(exitPos, from, delta);
            return thickness + VectorLength(delta);
        }
        if (solidTrace.fraction >= 1.0f)
            return -1;

        // The wall continues by the next surface
        VectorSubtract(next, from, delta);
        thickness += VectorLength(delta);
        VectorCopy(next, from);
        cosAngle = -DotProduct(dir, solidTrace.normal);
    }

    return -1;
}


/**
 * Prints the real thickness of a wall the bullet could not penetrate and the max thickness it could still go through.
 * thickness = walls passed before entry, maxLength = how far the bullet could go from entry.
 */
static void wallbang_debugPrintTooThick(gentity_t* attacker, const char* surfName, float thickness, float maxLength,
    const float* entry, float cosAngle, const float* dir, int passEntityNum, int mask)
{
    if (!sv_wallbang_debug->value.boolean)
        return;

    char real[32];
    float measured = wallbang_debugMeasureThickness(entry, cosAngle, dir, passEntityNum, mask);
    if (measured < 0)
        snprintf(real, sizeof(real), ">%i or no exit", WALLBANG_DEBUG_RANGE);
    else
        snprintf(real, sizeof(real), "%.1f", thickness + measured);

    wallbang_debugPrint(attacker, "%s | %s / %.1f | ^1too thick", surfName, real, thickness + maxLength);
}


/**
 * Bullet penetration through walls (sv_wallbang).
 * Called when the bullet trace stopped on a surface of the world or of an entity that does not take damage.
 * Finds the exit point of the wall, uses the penetration power of the bullet by the wall thickness, spawns the impact
 * effect on the exit side and continues the bullet behind the wall with lower damage.
 *
 *            entry      exit
 *   start ---->|  wall  |<-------- next     (2) reverse trace finds the exit side
 *              |inside----------->|next     (1) trace from inside the wall to the next surface
 *
 * (1) A trace that starts inside a brush does not hit that brush (only startsolid is set), and triangles of static models
 *     and terrain / curved patches are hit only from their front side, so the trace started just behind the entry surface
 *     passes out of the wall and stops on the next surface, limited to the distance the bullet can still go.
 *     If it ends inside the same brush (allsolid), the wall is too thick.
 * (2) The reverse trace from that point back to the entry point hits the exit side of the wall.
 *     If it does not, the wall continues by another touching brush (another material) - repeat from the next surface.
 *     Open surfaces without a back side (terrain hit from above) have no exit, the bullet stops.
 */
void wallbang_penetrate(gentity_t* source, gentity_t* attacker, const float* start, const float* end, const float* hitPos,
    const trace_t* tr, float spread, int recursion, const weaponParms* wp, const gentity_t* weaponEnt, int gameTime)
{
    if (!sv_wallbang->value.boolean || !wp->weapDef->rifleBullet)
        return;

    // Nothing hit, the sky or a dead body
    if (tr->fraction >= 1.0f || (tr->surfaceFlags & SURF_SKY) || g_entities[tr->entityNum].s.eType == ET_PLAYER_CORPSE) {
        // Last point of a bullet behind a wall
        if (wallbang_bullet.walls > 0)
            wallbang_debugLabel(hitPos, wallbang_colBehind, wallbang_damageAt(wp, hitPos, spread, wallbang_bullet.walls, wallbang_bullet.power));
        return;
    }

    wallbang_debug.wallHit = true;
    wallbang_debugLabel(hitPos, wallbang_colEntry, wallbang_damageAt(wp, hitPos, spread, wallbang_bullet.walls, wallbang_bullet.power));

    if (wallbang_bullet.walls >= sv_wallbang_maxWalls->value.integer) {
        wallbang_debugPrint(attacker, "^9max walls (%i) reached", wallbang_bullet.walls);
        wallbang_debugPoint(hitPos, wallbang_colStop);
        return;
    }

    vec3_t dir;
    VectorSubtract(end, start, dir);
    Vec3NormalizeTo(dir, dir);

    const int mask = MASK_SHOT & ~CONTENTS_BODY; // world and brush entities only
    const float baseDepth = sv_wallbang_depth->value.decimal;

    trace_t solidTrace;     // (1)
    trace_t exitTrace;      // (2)
    vec3_t entry;           // where the bullet entered the current solid
    vec3_t inside;
    vec3_t next;
    vec3_t exitPos;
    float cosAngle = -DotProduct(dir, tr->normal);
    int surfType = SURF_TYPEINDEX(tr->surfaceFlags);
    float power = wallbang_bullet.power;
    float thickness = 0;
    const trace_t* face = tr; // trace of the surface where the bullet entered the current solid
    char surfName[64]; // materials of the wall for debug, "plaster+brick"

    // The flags have 5 bits for the surface type, a map can have one the game does not know: not penetrable
    if (surfType >= SURF_TYPECOUNT)
        return;

    VectorCopy(hitPos, entry);
    Q_strncpyz(surfName, wallbang_surfaces[surfType].name, sizeof(surfName));

    // Path behind a wall is drawn by Bullet_Fire_Extended
    if (wallbang_bullet.walls == 0)
        wallbang_debugLine(start, hitPos, wallbang_colPath);
    wallbang_debugPoint(hitPos, wallbang_colEntry);

    // Grazing hit, the bullet would travel too long in the wall (same limit as glass pass-through)
    if (cosAngle < 0.125f) {
        wallbang_debugPrint(attacker, "%s | ^1grazing angle", surfName);
        wallbang_debugPoint(entry, wallbang_colStop);
        return;
    }

    for (int solid = 0; ; solid++)
    {
        if (solid == WALLBANG_MAX_SOLIDS) {
            wallbang_debugPrint(attacker, "%s | %.1f | ^1too many solids", surfName, thickness);
            return;
        }

        float depth = baseDepth * sv_wallbang_surface[surfType]->value.decimal; // max thickness of this material

        // Weapon clip is placed by the mapper to stop bullets, sky can touch the back of the wall
        if (depth <= 0 || (face->contents & CONTENTS_CLIPSHOT) || (face->surfaceFlags & SURF_SKY)) {
            wallbang_debugPrint(attacker, "%s | ^1not penetrable^7 | contents 0x%x flags 0x%x", surfName, face->contents, face->surfaceFlags);
            wallbang_debugPoint(entry, wallbang_colStop);
            return;
        }

        // Trace end is 0.125 units in front of the surface, step 0.125 units behind it (as glass pass-through)
        // Faces between touching brushes can be hit at any angle, the step is limited
        VectorMA(entry, 0.25f / fmaxf(cosAngle, 0.125f), dir, inside);

        // How far the bullet can still go in this material, but not past the end of the bullet
        vec3_t toEnd;
        VectorSubtract(end, inside, toEnd);
        float maxLength = fminf(power * depth, DotProduct(toEnd, dir));
        if (maxLength <= 0) {
            wallbang_debugPrint(attacker, "%s | ^1bullet range reached", surfName);
            wallbang_debugPoint(entry, wallbang_colStop);
            return;
        }
        VectorMA(inside, maxLength, dir, next);

        // (1)
        SV_Trace(&solidTrace, inside, vec3_origin, vec3_origin, next, source->s.number, mask, 0, NULL, 1);

        if (solidTrace.allsolid) {
            wallbang_debugPrintTooThick(attacker, surfName, thickness, maxLength, entry, cosAngle, dir, source->s.number, mask);
            wallbang_debugLine(inside, next, wallbang_colReach);
            wallbang_debugPoint(next, wallbang_colStop);
            return;
        }

        Vec3Lerp(inside, next, solidTrace.fraction, next);
        wallbang_debugLine(inside, next, wallbang_colReach);

        // (2)
        SV_Trace(&exitTrace, next, vec3_origin, vec3_origin, entry, source->s.number, mask, 0, NULL, 1);

        bool exitFound = exitTrace.fraction < 1.0f && !exitTrace.startsolid;
        if (exitFound) {
            Vec3Lerp(next, entry, exitTrace.fraction, exitPos);
        } else if (solidTrace.fraction >= 1.0f) {
            // Exit is farther than the bullet can go - static models, terrain and curved patches are only surfaces,
            // a trace inside them is not detected as allsolid
            wallbang_debugPrintTooThick(attacker, surfName, thickness, maxLength, entry, cosAngle, dir, source->s.number, mask);
            wallbang_debugPoint(next, wallbang_colStop);
            return;
        }
        // else no exit side - the next surface is inside the wall: a touching brush, an overlapping model (sandbags in a pile),
        // the wall continues by it. A gap after a surface without back side is counted as wall too, it is limited by maxLength.

        vec3_t delta;
        VectorSubtract(exitFound ? exitPos : next, entry, delta);
        float length = VectorLength(delta);

        wallbang_debugLine(entry, exitFound ? exitPos : next, wallbang_colInside);

        power -= length / depth;
        thickness += length;

        if (power <= 0) {
            wallbang_debugPrint(attacker, "%s | %.1f | ^1too thick", surfName, thickness);
            wallbang_debugPoint(exitFound ? exitPos : next, wallbang_colStop);
            return;
        }

        if (exitFound)
            break;

        // Face between touching brushes is hidden - mostly caulk without surface type, then the material does not change
        VectorCopy(next, entry);
        face = &solidTrace;
        int nextSurfType = SURF_TYPEINDEX(solidTrace.surfaceFlags);
        if (nextSurfType != SURF_TYPE_NONE && nextSurfType < SURF_TYPECOUNT && nextSurfType != surfType) {
            surfType = nextSurfType;
            Q_strncpyz(surfName + strlen(surfName), va("+%s", wallbang_surfaces[surfType].name), sizeof(surfName) - strlen(surfName));
        }
        cosAngle = -DotProduct(dir, solidTrace.normal);
    }

    wallbang_debugPrint(attacker, "%s | %.1f | power %.2f | damage x%.2f", surfName, thickness, power,
        sv_wallbang_damage->value.decimal * power);
    wallbang_debugPoint(exitPos, wallbang_colExit);
    wallbang_debugLabel(exitPos, wallbang_colExit, wallbang_damageAt(wp, exitPos, spread, wallbang_bullet.walls + 1, power));

    // Bullet impact on the exit side of the wall (only rifle bullets get here)
    gentity_t* tent = G_TempEntity(exitPos, EV_SHOTGUN_HIT);
    tent->s.eventParm = DirToByte(exitTrace.normal);
    tent->s.eventParm2 = DirToByte(dir);
    tent->s.surfType = SURF_TYPEINDEX(exitTrace.surfaceFlags);
    tent->s.otherEntityNum = weaponEnt->s.number;

    wallbang_bullet.walls++;
    wallbang_bullet.power = power;

    Bullet_Fire_Extended(source, attacker, exitPos, end, spread, recursion + 1, wp, weaponEnt, gameTime);
}


/** New bullet (Bullet_Fire_Extended with recursion 0), resets the wall penetration. */
void wallbang_bulletReset(const float* start)
{
    wallbang_bullet.walls = 0;
    wallbang_bullet.power = 1.0f;
    VectorCopy(start, wallbang_bullet.start);
}

/** True if the bullet being fired penetrated a wall. */
bool wallbang_isBehindWall()
{
    return wallbang_bullet.walls > 0;
}

/**
 * Damage of the bullet that penetrated a wall - range falloff is measured from where it was fired (not from the wall exit)
 * and the damage falls linearly to zero as the penetration power is used.
 */
int wallbang_damage(const weaponParms* wp, const float* hitPos, float spread)
{
    return wallbang_damageAt(wp, hitPos, spread, wallbang_bullet.walls, wallbang_bullet.power);
}

/** Debug drawing of the bullet path behind a wall (sv_wallbang_debug). */
void wallbang_debugPathBehindWall(const float* start, const float* hitPos)
{
    wallbang_debugLine(start, hitPos, wallbang_colBehind);
}

/**
 * Debug label of the bullet damage at the hit and the print of the health the hit took (sv_wallbang_debug),
 * called after G_Damage (after the hit location multiplier and the GSC damage callback).
 */
void wallbang_debugHit(gentity_t* attacker, const gentity_t* traceEnt, const float* hitPos, int damage, int partGroup, int healthBefore)
{
    wallbang_debugLabel(hitPos, wallbang_colPath, damage);
    if (traceEnt->client)
        wallbang_debugPrint(attacker, "^2hit^7 %s | %s | %i damage", svs_clients[traceEnt->s.number].name, g_HitLocNames[partGroup % HITLOC_NUM], healthBefore - traceEnt->health);
}


/**
 * Fires a new bullet (recursion 0) and prints the wall penetration debug of all walls it went through.
 * Same arguments as Bullet_Fire_Extended, replaces its call in Bullet_Fire.
 */
void wallbang_bulletFire(gentity_t* source, gentity_t* attacker, float* start, const float* end, float spread,
    int recursion, const weaponParms* wp, const gentity_t* weaponEnt, int gameTime)
{
	wallbang_debug.count = 0;
	wallbang_debug.labelCount = 0;
	wallbang_debug.wallHit = false;

	// Damage at the start, the label is a bit in front of the shooter so it can be read
	vec3_t dir, labelPos;
	VectorSubtract(end, start, dir);
	Vec3NormalizeTo(dir, dir);
	VectorMA(start, 32, dir, labelPos);
	wallbang_debugLabel(labelPos, wallbang_colPath, Bullet_GetDamage(wp, 0) * spread);

	Bullet_Fire_Extended(source, attacker, start, end, spread, recursion, wp, weaponEnt, gameTime);

	wallbang_debugFlush();
}


#if COD2X_WIN32
/**
 * Adds the damage labels again until they expire - the engine removes debug texts every server frame (sv_wallbang_debug 1).
 */
static void wallbang_debugLabelsFrame()
{
	for (int i = 0; i < WALLBANG_DEBUG_VISIBLE; i++)
	{
		wallbangLabel_t* label = &wallbang_labels[i];
		int timeLeft = label->endTime - svs_time;
		if (timeLeft <= 0 || timeLeft > WALLBANG_DEBUG_DURATION) // expired, or svs_time was reset by a new map
			continue;
		CL_AddDebugString(label->origin, label->color, 0.25f, label->text, 1);
	}
}

// 004123f0    void CL_FlushDebugData(int32_t fromServer)
static void CL_FlushDebugData(int fromServer)
{
	// Call the original function
	ASM_CALL(RETURN_VOID, 0x004123f0, 1, PUSH(fromServer));

	// CoD2x: Wallbang damage labels stay visible longer than one server frame
	wallbang_debugLabelsFrame();
	// CoD2x: End
}
#endif


/** Called only once on game start after common inicialization. Registers the dvars. */
void wallbang_init()
{
	// Bullet penetration through walls - only rifle bullets (MOD_RIFLE_BULLET weapons)
	sv_wallbang = Dvar_RegisterBool("sv_wallbang", false, DVAR_CHANGEABLE_RESET);
	sv_wallbang_depth = Dvar_RegisterFloat("sv_wallbang_depth", 24, 0, 256, DVAR_CHANGEABLE_RESET);   // max wall thickness in units for surfaces with multiplier 1
	sv_wallbang_damage = Dvar_RegisterFloat("sv_wallbang_damage", 0.6f, 0, 1, DVAR_CHANGEABLE_RESET); // damage multiplier behind a paper-thin wall, falls linearly to 0 at max thickness
	sv_wallbang_maxWalls = Dvar_RegisterInt("sv_wallbang_maxWalls", 2, 1, 8, DVAR_CHANGEABLE_RESET);   // max walls one bullet can penetrate
	sv_wallbang_debug = Dvar_RegisterBool("sv_wallbang_debug", false, DVAR_CHANGEABLE_RESET);          // print penetration results to the shooter

	// Max wall thickness multiplier for each surface type: sv_wallbang_surface_wood, sv_wallbang_surface_brick, ...
	static char surfaceDvarNames[SURF_TYPECOUNT][40];
	for (int i = 0; i < SURF_TYPECOUNT; i++) {
		snprintf(surfaceDvarNames[i], sizeof(surfaceDvarNames[i]), "sv_wallbang_surface_%s", wallbang_surfaces[i].name);
		sv_wallbang_surface[i] = Dvar_RegisterFloat(surfaceDvarNames[i], wallbang_surfaces[i].depthScale, 0, 10, DVAR_CHANGEABLE_RESET);
	}
}


/** Called before the entry point is called. Hooks the bullet firing. */
void wallbang_patch()
{
    // Hook Bullet_Fire_Extended to add bullet penetration through walls (sv_wallbang)
    // Its other callers are the original G_BulletFireSpread (replaced in weapons_patch) and itself (recursion)
    patch_call(ADDR(0x00527be9, 0x0812053d), (unsigned int)wallbang_bulletFire); // Bullet_Fire

#if COD2X_WIN32
    // Hook CL_FlushDebugData to keep the wallbang damage labels visible (sv_wallbang_debug)
    patch_call(0x0045c87c, (unsigned int)CL_FlushDebugData); // SV_Frame
#endif
}
