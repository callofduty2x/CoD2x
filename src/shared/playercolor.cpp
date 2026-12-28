/*
 * Player colors set by the scripts (playercolor.h): the server side.
 */

#include "playercolor.h"

#include <algorithm>
#include <string>

#include "shared.h"
#include "cod2_dvars.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_server.h"
#include "data_format.h"
#include "gsc_teams.h"
#include "server_data.h"


static struct { bool set; float rgb[3]; } playercolor_players[MAX_CLIENTS];


/** Sets the color of the player (0 .. 1), NULL = none. It stays until it is set again, he leaves or the map changes. */
void playercolor_set(int clientNum, const float* rgb)
{
    playercolor_players[clientNum].set = rgb != NULL;
    for (int i = 0; rgb && i < 3; i++)
        playercolor_players[clientNum].rgb[i] = std::min(std::max(0.0f, rgb[i]), 1.0f);         // nan = 0
}

/** False when the player has no color. */
bool playercolor_get(int clientNum, float* rgb)
{
    if (!playercolor_players[clientNum].set)
        return false;
    for (int i = 0; i < 3; i++)
        rgb[i] = playercolor_players[clientNum].rgb[i];
    return true;
}

/** Called after every game frame of the server, after gsc_teams_serverFrame. */
void playercolor_serverFrame()
{
    if (gsc_teams_isRestarting())
        return;

    for (int i = 0; i < sv_maxclients->value.integer; i++) {        // svs_clients has only this many
        const client_t* svClient = &svs_clients[i];
        const gclient_t* client = g_entities[i].client;
        std::string text;
        if (svClient->state == CS_ACTIVE && !svClient->bIsTestClient && client) {
            int viewer = gsc_teams_getViewed(i);
            for (int j = 0; j < sv_maxclients->value.integer; j++) {
                const auto& player = playercolor_players[j];
                if (player.set && gsc_teams_isMate(viewer, j))
                    text += va("%s%d.", text.empty() ? "" : ",", j) + data_format_makeColor(player.rgb);
            }
        }
        server_data_setForClient(i, SERVER_DATA_TEAM_COLORS, text);
    }
}

void playercolor_onClientDisconnect(int clientNum)
{
    playercolor_players[clientNum].set = false;
}

/** Called before the scripts are freed: complete = new map or restart, false = map_restart(true), the players keep their colors. */
void playercolor_onScriptShutdown(bool complete)
{
    for (auto& player : playercolor_players)
        player.set = player.set && !complete;
}
