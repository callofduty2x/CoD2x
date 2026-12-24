#include "playerinfo.h"
#include "playercolor.h"
#include "match.h"

#include "shared.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_server.h"
#include "cod2_weapon.h"


/** Number of grenades of the offhand class the player has, the same rule as BG_GetFirstAvailableOffhand (owned weapon, clip + reserve). */
static int playerinfo_countOffhand(playerState_t* ps, int offhandClass) {
    int count = 0;
    for (int weapon = 1; weapon <= bg_numWeapons && weapon < (int)sizeof(ps->weapons) * 8; weapon++) {
        const weaponDef_t* def = bg_weaponDefs[weapon];
        if (!def || def->offhandClass != offhandClass)
            continue;
        if (!((unsigned int)ps->weapons[weapon >> 5] & (1u << (weapon & 0x1f))))
            continue;
        count += ps->ammoclip[def->clipIndex] + ps->ammo[def->ammoIndex];
    }
    return count;
}

/**
 * Writes the player info (health, weapons, grenades) into the entity state of every player, once per server frame after G_RunFrame (that already
 * copied the playerState into the entity state in ClientEndFrame). Always sent; players that are not playing get no info.
 * Introduced in CoD2x protocol 7.
 */
void playerinfo_serverFrame() {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        gentity_t* ent = &g_entities[i];
        if (!ent->client || !ent->r.inuse)
            continue;

        // Color in a match (see playercolor.h), also for dead players and spectators (a following spectator shows the followed player)
        ent->s.playerColor = playercolor_pack(ent->s.eType == ET_PLAYER ? match_getPlayerColor(i) : PLAYERCOLOR_NONE);

        gclient_t* client = (gclient_t*)ent->client;
        playerState_t* ps = &client->ps;

        // The player does not get his own entity: his color, or the one of the player he follows (ps->clientNum), is in his playerState
        ps->playerColor = playercolor_pack(match_getPlayerColor(ps->clientNum));

        if (ent->s.eType != ET_PLAYER || client->sessionState != SESS_STATE_PLAYING || ent->health <= 0) {
            playerinfo_clear(&ent->s);
            continue;
        }

        playerInfo_t info;
        info.health = ent->health;
        info.primaryWeapon = (unsigned char)ps->weaponslots[1];
        info.secondaryWeapon = (unsigned char)ps->weaponslots[2];
        info.fragGrenades = playerinfo_countOffhand(ps, PLAYERINFO_OFFHAND_FRAG);
        info.smokeGrenades = playerinfo_countOffhand(ps, PLAYERINFO_OFFHAND_SMOKE);
        playerinfo_pack(&ent->s, &info);
    }
}
