#ifndef PLAYERCOLOR_H
#define PLAYERCOLOR_H

// Player colors - in a match every player of a team has its own color, so teammates can tell each other apart (name over the head, arrow on the
// compass). The color is the position of the player in the team list of the match data (by the match_login UUID), so it's the same on every map
// of the match (see match_getPlayerColor).
//
// The server sends it in an entityState field of the player entity (ET_PLAYER) that the engine never uses for players: time2 (alias
// playerColor, 32 bits). BG_PlayerStateToEntityState does not write it and stock clients do not read it for players. Only players
// in the snapshot have it, the client remembers it for the compass arrows of far teammates (see teamcolor_frame). It's in demos too.
//
// The entity of the player himself (or of the followed player) is not in his snapshot, so his color is also in the playerState:
// ps.playerColor, the color of ps.clientNum. It is the second half of weaponslots, which the engine sends (as its own 32 bits) but never uses.
//
//   playerColor = 0                                      no color (no match, player not in the match data, stock or older server)
//   playerColor = PLAYERCOLOR_SIGNATURE << 24 | index    color index 0 .. PLAYERCOLOR_MAX - 1
//
// The systeminfo configstring can not be used: the engine limits it to 1024 characters and the IWD lists of a server fill it
// (sv_iwdNames, sv_iwds, sv_referencedIwd*), the keys after them are dropped ("Info string length exceeded").
//
// Introduced in CoD2x protocol 7 (1.4.7.x), written by playerinfo_serverFrame. The client reads it only on servers with this protocol
// (g_cod2x >= PLAYERCOLOR_PROTOCOL) - its assets (compass_friendly_w in iw_CoD2x_02) are loaded on every server.

#define PLAYERCOLOR_PROTOCOL    7
#define PLAYERCOLOR_SIGNATURE  0xC1                // bits 24-31 of playerColor: signature 0xC + version 1
#define PLAYERCOLOR_NONE        -1
#define PLAYERCOLOR_MAX         32                  // MAX_TEAM_PLAYERS

/** The value of playerColor for the color index, PLAYERCOLOR_NONE = no color. */
inline int playercolor_pack(int index) {
    if (index < 0 || index >= PLAYERCOLOR_MAX)
        return 0;
    return (int)(((unsigned int)PLAYERCOLOR_SIGNATURE << 24) | (unsigned int)index);
}

/**
 * Color index of the value of playerColor, PLAYERCOLOR_NONE if it has none. In the killcam the engine adds the age of the snapshot
 * (ms) to a time2 of an entity that is not 0 (SV_BuildClientSnapshot), so the index is lost - the bits 8-23 tell it.
 */
inline int playercolor_unpack(int playerColor) {
    unsigned int bits = (unsigned int)playerColor;
    if ((bits >> 8) != ((unsigned int)PLAYERCOLOR_SIGNATURE << 16))
        return PLAYERCOLOR_NONE;
    int index = (int)(bits & 0xff);
    return index < PLAYERCOLOR_MAX ? index : PLAYERCOLOR_NONE;
}

#endif
