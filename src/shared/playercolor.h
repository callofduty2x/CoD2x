#ifndef PLAYERCOLOR_H
#define PLAYERCOLOR_H

#include "cod2_entity.h"

// Player colors - in a match every player of a team has its own color, so teammates can tell each other apart (name over the head, arrow on the
// compass). The color is the position of the player in the team list of the match data (by the match_login UUID), so it's the same on every map
// of the match (see match_getPlayerColor).
//
// The server sends it in an entityState field of the player entity (ET_PLAYER) that the engine never uses for players: time2 (alias
// playerColor, 32 bits). BG_PlayerStateToEntityState does not write it and stock clients do not read it for players. Only players
// in the snapshot have it, the client remembers it for the compass arrows of far teammates (see teamcolor_frame). It's in demos too.
//
//   es.playerColor = 0                                   no color (no match, player not in the match data, stock or older server)
//   es.playerColor = PLAYERCOLOR_SIGNATURE << 24 | index color index 0 .. PLAYERCOLOR_MAX - 1
//
// The systeminfo configstring can not be used: the engine limits it to 1024 characters and the IWD lists of a server fill it
// (sv_iwdNames, sv_iwds, sv_referencedIwd*), the keys after them are dropped ("Info string length exceeded").
//
// Introduced in CoD2x protocol 7 (1.4.7.x), written by playerinfo_serverFrame. The client reads it only on servers with this protocol
// (g_cod2x >= PLAYERCOLOR_PROTOCOL) - its assets (compass_friendly_w in iw_CoD2x_02) are loaded on every server.

#define PLAYERCOLOR_PROTOCOL    7
#define PLAYERCOLOR_SIGNATURE  0xC1                // bits 24-31 of es.playerColor: signature 0xC + version 1
#define PLAYERCOLOR_NONE        -1
#define PLAYERCOLOR_MAX         32                  // MAX_TEAM_PLAYERS

/** Packs the color index of the player into its entity state, PLAYERCOLOR_NONE = no color. */
inline void playercolor_pack(entityState_t* es, int index) {
    if (index < 0 || index >= PLAYERCOLOR_MAX)
        es->playerColor = 0;
    else
        es->playerColor = (int)(((unsigned int)PLAYERCOLOR_SIGNATURE << 24) | (unsigned int)index);
}

/**
 * Color index of the player from its entity state, PLAYERCOLOR_NONE if it has none. In the killcam the engine adds the age of the snapshot
 * (ms) to a time2 that is not 0 (SV_BuildClientSnapshot), so the index is lost - the bits 8-23 tell it.
 */
inline int playercolor_unpack(const entityState_t* es) {
    unsigned int bits = (unsigned int)es->playerColor;
    if ((bits >> 8) != ((unsigned int)PLAYERCOLOR_SIGNATURE << 16))
        return PLAYERCOLOR_NONE;
    int index = (int)(bits & 0xff);
    return index < PLAYERCOLOR_MAX ? index : PLAYERCOLOR_NONE;
}

#endif
