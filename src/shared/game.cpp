#include "game.h"

#include "shared.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_entity.h"
#include "../shared/cod2_player.h"
#include "../shared/cod2_shared.h"
#include "../shared/cod2_weapon.h"

dvar_t* g_cod2x = NULL;

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void game_init() {

    // Register shared cvar between client and server
    // Server cannot change this value
    // Client can change this value to apply differened fixes according to connected server version
    g_cod2x = Dvar_RegisterInt("g_cod2x", 0, 0, APP_VERSION_PROTOCOL, (dvarFlags_e)(DEBUG_RELEASE(DVAR_NOFLAG, DVAR_NOWRITE) | DVAR_SYSTEMINFO));

    // Force server to use the new protocol version
    if (COD2X_LINUX || dedicated->value.integer > 0) {
        g_cod2x->limits.integer.min = APP_VERSION_PROTOCOL;
        g_cod2x->limits.integer.max = APP_VERSION_PROTOCOL;
        Dvar_SetInt(g_cod2x, APP_VERSION_PROTOCOL);
        g_cod2x->modified = false;
    }
}

/**
 * Fills the grenades of the class (weaponDef offhandClass) of the player: the ones he has, or every loaded one when he has none
 * (a thrown grenade is not in his weapons any more) - like "give ammo", which fills every loaded weapon.
 */
static void game_giveGrenades(gentity_t* ent, int offhandClass)
{
    const playerState_t* ps = &((const gclient_t*)ent->client)->ps;
    const int weaponLimit = (int)sizeof(ps->weapons) * 8;
    int loaded[weaponLimit], held[weaponLimit];
    int loadedCount = 0, heldCount = 0;
    for (int weapon = 1; weapon <= bg_numWeapons && weapon < weaponLimit; weapon++) {
        const weaponDef_t* def = bg_weaponDefs[weapon];
        if (!def || def->offhandClass != offhandClass)
            continue;
        loaded[loadedCount++] = weapon;
        if ((unsigned int)ps->weapons[weapon >> 5] & (1u << (weapon & 31)))
            held[heldCount++] = weapon;
    }

    const int* given = heldCount ? held : loaded;
    int givenCount = heldCount ? heldCount : loadedCount;
    for (int i = 0; i < givenCount; i++)
        Add_Ammo(ent, given[i], 998, 1); // more than any limit of a weapon file
}

// The cheat command "give": all, health <n>, weapons, ammo, ammo <n> (only the weapon in the hands), allammo <n>, <item>
// 00501970    void Cmd_Give_f(struct gentity_s* ent @ edi)
static void Cmd_Give_f(gentity_t* ent)
{
    // CoD2x: give frag, give smoke - only the grenades (the keys of Options - Controls - Interact)
    const char* name = Cmd_Argv(1);
    int offhandClass = Q_stricmp(name, "frag") == 0 ? OFFHAND_CLASS_FRAG : Q_stricmp(name, "smoke") == 0 ? OFFHAND_CLASS_SMOKE : 0;
    if (offhandClass) {
        if (CheatsOk(ent))
            game_giveGrenades(ent, offhandClass);
        return;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, ADDR(0x00501970, 0x080fe588), WL(0, 1), WL(EDI, PUSH)(ent));
}

#if COD2X_WIN32
static void Cmd_Give_f_Win32()
{
    gentity_t* ent;
    ASM( movr, ent, "edi" );

    Cmd_Give_f(ent);
}
#endif

/** Called before the entry point is called. Used to patch the memory. */
void game_patch()
{
    patch_call(ADDR(0x00503c2c, 0x08100fab), (unsigned int)WL(Cmd_Give_f_Win32, Cmd_Give_f)); // ClientCommand
}