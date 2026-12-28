#ifndef PLAYERCOLOR_H
#define PLAYERCOLOR_H

// Player colors - the scripts can give every player his own color (GSC player setPlayerColor((r, g, b))), so teammates can tell each other apart:
// the name over the head, the arrow on the compass. Who has which one is only the decision of the mod.
//
// Every client gets the colors of his mates (gsc_teams.cpp says who they are) and his own one, SERVER_DATA_TEAM_COLORS in teams_format.h. So
// the colors of the enemies are never sent, and teammates that are too far to be in the snapshot have theirs too. A demo has them as the player
// that recorded it. The client side is in mss32/teamcolor.cpp.
//
// The systeminfo configstring can not be used: the engine limits it to 1024 characters and the IWD lists of a server fill it
// (sv_iwdNames, sv_iwds, sv_referencedIwd*), the keys after them are dropped ("Info string length exceeded").

void playercolor_set(int clientNum, const float* rgb);
bool playercolor_get(int clientNum, float* rgb);

void playercolor_serverFrame();
void playercolor_onClientDisconnect(int clientNum);
void playercolor_onScriptShutdown(bool complete);

#endif
