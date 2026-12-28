/*
 * Teams defined by the scripts of the server (teamsAdd, ...): the client side. The server side is in shared/gsc_teams.cpp, the format of the data
 * in shared/teams_format.h.
 *
 * The client knows how the teams look and who is in them, for everything that draws the players in teams (scoreboard_draw.cpp). It does not know
 * what a team means and which ones are enemies. The heading, icon and color the script did not set are the ones of the game, only allies, axis,
 * spectator and none have them.
 */

#include "teams.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "client_data.h"
#include "language.h"
#include "teamcolor.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_player.h"
#include "../shared/cod2_server.h"
#include "../shared/data_format.h"
#include "../shared/teams_format.h"


static std::vector<teamsTeam_t> teams_list;
static int teams_players[MAX_CLIENTS];          // team of every client, -1 = not known


const std::vector<teamsTeam_t>& teams_getAll()
{
    return teams_list;
}

int teams_find(const std::vector<teamsTeam_t>& teams, const std::string& name)
{
    for (size_t i = 0; i < teams.size(); i++) {
        if (teams[i].name == name)
            return (int)i;
    }
    return -1;
}

int teams_getOfPlayer(int clientNum)
{
    return clientNum >= 0 && clientNum < MAX_CLIENTS ? teams_players[clientNum] : -1;
}

/** Translated heading, players = how many are in the team (the heading of "none" is their number). */
std::string teams_getHeading(const teamsTeam_t& team, int players)
{
    if (!team.heading.empty())
        return language_message_localizeText(team.heading, "team heading");
    if (team.name == "allies")
        return SEH_LocalizeTextMessage(Dvar_GetString("g_TeamName_Allies"), "scoreboard team name", 0);
    if (team.name == "axis")
        return SEH_LocalizeTextMessage(Dvar_GetString("g_TeamName_Axis"), "scoreboard team name", 0);
    if (team.name == "spectator")
        return SEH_LocalizeTextMessage("CGAME_SPECTATORS", "scoreboard team name", 0);
    if (team.name == "none")
        return SEH_LocalizeTextMessage(va(players == 1 ? "CGAME_SB_PLAYER\x15%i" : "CGAME_SB_PLAYERS\x15%i", players), "scoreboard banner text", 0);
    return team.name;
}

/** Name of the round icon, "" = none. The one of a nation: its flag is mpflag_american, the round icon hudicon_american. */
std::string teams_getIcon(const teamsTeam_t& team)
{
    if (!team.icon.empty() || (team.name != "allies" && team.name != "axis"))
        return team.icon;
    const char* flag = Dvar_GetString(team.name == "allies" ? "g_ScoresBanner_Allies" : "g_ScoresBanner_Axis");
    return strncmp(flag, "mpflag_", 7) == 0 ? std::string("hudicon_") + (flag + 7) : "";
}

/** Color of the script, else the one of the side: of the server or the own one of the player (teamcolor.cpp), as in the scoreboard of the game. */
void teams_getColor(const teamsTeam_t& team, float* rgb)
{
    int side = team.name == "allies" ? TEAM_ALLIES : team.name == "axis" ? TEAM_AXIS : TEAM_NONE;
    dvar_t* dvar = !team.hasColor ? teamcolor_getDvar(side) : team.gameColor ? teamcolor_getOwnDvar(side) : NULL;
    vec4_t color = { 1.0f, 1.0f, 1.0f, 1.0f };
    if (dvar)
        Dvar_StringToColor(dvar, &color);
    else if (team.hasColor)
        memcpy(color, team.color, sizeof(team.color));
    memcpy(rgb, color, 3 * sizeof(float));
}


static teamsTeam_t teams_parseTeam(const std::vector<std::string>& fields)
{
    teamsTeam_t team;
    team.name = data_format_getField(fields, 1);
    team.heading = data_format_getField(fields, 2);
    team.icon = data_format_getField(fields, 3);
    team.hasColor = data_format_parseColor(data_format_getField(fields, 4), team.color);
    std::string score = data_format_getField(fields, 5), showEmpty = data_format_getField(fields, 7);
    team.hasScore = !score.empty();
    team.score = atoi(score.c_str());
    team.order = atoi(data_format_getField(fields, 6).c_str());
    team.showEmpty = showEmpty.empty() ? 0 : showEmpty[0];
    team.gameColor = data_format_getField(fields, 8) == "g";
    return team;
}

/** The teams in a text of SERVER_DATA_TEAMS. */
std::vector<teamsTeam_t> teams_parseList(const std::string& text)
{
    std::vector<teamsTeam_t> teams;
    std::vector<std::string> records = data_format_split(text, '|');
    if (records[0] != "1")          // none, or a format of a newer server
        return teams;
    for (const std::string& record : records) {
        std::vector<std::string> fields = data_format_split(record, ',');
        if (fields[0] == "t" && teams.size() < TEAMS_MAX)
            teams.push_back(teams_parseTeam(fields));
    }
    return teams;
}

/** SERVER_DATA_TEAMS */
static void teams_parse(const std::string& text)
{
    teams_list = teams_parseList(text);
    for (int& team : teams_players)
        team = -1;

    for (const std::string& record : data_format_split(text, '|')) {
        std::vector<std::string> fields = data_format_split(record, ',');
        if (fields[0] != "p")
            continue;
        for (size_t j = 1; j < fields.size(); j++) {
            int clientNum, team;
            if (sscanf(fields[j].c_str(), "%d.%d", &clientNum, &team) == 2 && clientNum >= 0 && clientNum < MAX_CLIENTS
                && team >= 0 && team < (int)teams_list.size())
                teams_players[clientNum] = team;
        }
    }
}

#if DEBUG
/** Console command "teams" (debug builds): the teams, the players in them and the received player colors of the mates, for the tests. */
static void teams_cmdPrint()
{
    for (const teamsTeam_t& team : teams_list) {
        float color[3];
        teams_getColor(team, color);
        std::string icon = teams_getIcon(team);
        Com_Printf("team %s order %d score %s color %.2f %.2f %.2f icon %s heading %s\n", team.name.c_str(), team.order,
            team.hasScore ? va("%d", team.score) : "-", color[0], color[1], color[2], icon.empty() ? "-" : icon.c_str(), teams_getHeading(team, 0).c_str());
    }
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (teams_players[i] >= 0)
            Com_Printf("player %d team %s color %s\n", i, teams_list[teams_players[i]].name.c_str(), teamcolor_getPlayerText(i).c_str());
    }
}
#endif

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void teams_init()
{
    #if DEBUG
    Cmd_AddCommand("teams", teams_cmdPrint);
    #endif
}

/** Called every frame. */
void teams_frame()
{
    static int change = -1;         // also in the first frame
    if (client_data_isNew(SERVER_DATA_TEAMS, &change))
        teams_parse(client_data_get(SERVER_DATA_TEAMS));
}
