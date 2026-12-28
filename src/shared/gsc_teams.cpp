/*
 * Teams defined by the scripts (CoD2x), the server side. The client has them in mss32/teams.cpp, the format of the data is in teams_format.h.
 *
 *   level.red = teamsAdd("red");
 *   level.red.heading = "Red team";                            // the fields: gsc_teams_readFields()
 *   level.red.color = (1, 0.2, 0.2);
 *   level.red.score = 3;
 *   teamsGet("spectator").heading = "Audience";                // the teams of the game are there without a definition
 *   self teamsSetTeam("red");                                  // undefined = back to the team he has in the game
 *
 * They say only how the players are divided for the scoreboard, the context menu and the player colors. The team in the game (self.sessionteam:
 * damage, compass, spawns, chat) is not changed. A player is in the team of his game team until the script moves him.
 *
 * Who is a mate of whom, group = teams with the same one are mates:
 *   a player is a mate of the viewer when it is the viewer himself, or when his team has the same group as the one of the viewer and the team of
 *   the viewer is not solo. Everybody else is an enemy. The viewers of a team with seesAll see the columns of everybody.
 *
 * The relations are never sent to the clients, only their results are.
 */

#include "gsc_teams.h"

#include <string.h>

#include <algorithm>
#include <vector>

#include "shared.h"
#include "cod2_dvars.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_server.h"
#include "data_format.h"
#include "gsc_player.h"
#include "gsc_struct.h"
#include "localization.h"
#include "server_data.h"
#include "teams_format.h"


#define GSC_TEAMS_SCORE_INTERVAL    1000        // ms between two texts when only a score has changed

struct gscTeam_t {
    std::string name;
    int gameTeam = -1;                  // team_t, -1 = defined by the script
    unsigned int id = 0;                // the structure of the script (gsc_struct.h), 0 = the script does not have it

    // Fields
    std::string heading, icon, color;   // "" = the one of the game
    bool hasScore = false;
    int score = 0;
    int order = 0;
    char showEmpty = 0;                 // teams_format.h
    std::string group;
    bool solo = false;
    bool seesAll = false;
};

/** The teams of the game as they are without any definition, in the order of teams_format.h. */
static std::vector<gscTeam_t> gsc_teams_makeDefault()
{
    std::vector<gscTeam_t> teams(4);
    teams[0].name = "allies";
    teams[0].gameTeam = TEAM_ALLIES;
    teams[1].name = "axis";
    teams[1].gameTeam = TEAM_AXIS;
    teams[2].name = "none";
    teams[2].gameTeam = TEAM_NONE;
    teams[3].name = "spectator";
    teams[3].gameTeam = TEAM_SPECTATOR;
    return teams;
}

static std::vector<gscTeam_t> gsc_teams_list = gsc_teams_makeDefault();
static std::string gsc_teams_players[MAX_CLIENTS];      // team set by the script, "" = by the team of the game
static int gsc_teams_changes = 0;                       // how many times the teams of the players or their relations have changed
static int gsc_teams_restartTime = 0;                   // server_data_isRestarting(), 0 = none, or the scripts have other teams now


/** Number of the team with the name (lowercase), -1 = there is none. */
int gsc_teams_find(const std::string& name)
{
    for (size_t i = 0; i < gsc_teams_list.size(); i++) {
        if (gsc_teams_list[i].name == name)
            return (int)i;
    }
    return -1;
}

/** Fields of the structure of a team into the team, what the script did not set is as in the game. */
static void gsc_teams_readFields(gscTeam_t* team)
{
    bool side = team->gameTeam == TEAM_ALLIES || team->gameTeam == TEAM_AXIS;
    team->heading = team->icon = team->color = "";
    team->hasScore = side;
    team->score = side ? level_teamScores[team->gameTeam] : 0;
    team->order = team->gameTeam == TEAM_NONE ? 1 : team->gameTeam == TEAM_SPECTATOR ? 2 : 0;
    team->showEmpty = side ? 'p' : 0;
    team->group = team->name;
    team->solo = team->gameTeam == TEAM_NONE;
    team->seesAll = team->gameTeam == TEAM_SPECTATOR;
    if (!team->id)
        return;

    for (const gscStructField_t& field : gsc_struct_getFields(team->id)) {
        double number = 0.0;
        bool isNumber = gsc_struct_getNumber(field.value, &number);
        int whole = (int)std::clamp(isNumber ? number : 0.0, -1e9, 1e9);
        std::string option = gsc_struct_getOption(field.value);
        bool ok = true;

        if (field.name == "heading") {
            team->heading = gsc_struct_getText(field.value);
        } else if (field.name == "icon") {
            team->icon = gsc_struct_getText(field.value);
        } else if (field.name == "color") {
            ok = gsc_struct_readColor(field.value, &team->color);
        } else if (field.name == "score") {
            ok = isNumber || (field.value.type == VAR_STRING && option.empty());        // "" = also allies and axis without a score
            if (ok) {
                team->hasScore = isNumber;
                team->score = whole;
            }
        } else if (field.name == "order") {
            ok = isNumber;
            if (ok)
                team->order = whole;
        } else if (field.name == "showempty") {
            team->showEmpty = gsc_struct_getBool(field.value) ? 's' : 0;
        } else if (field.name == "group") {
            ok = !option.empty();
            if (ok)
                team->group = option;
        } else if (field.name == "solo") {
            team->solo = gsc_struct_getBool(field.value);
        } else if (field.name == "seesall") {
            team->seesAll = gsc_struct_getBool(field.value);
        } else {
            gsc_struct_warn(va("teams: the team \"%.100s\" has an unknown field .%.100s", team->name.c_str(), field.name.c_str()));
        }
        if (!ok)
            gsc_struct_warn(va("teams: the team \"%.100s\" has a wrong value .%s = '%.100s'", team->name.c_str(), field.name.c_str(), option.c_str()));
    }
}


// ------------------------------------------------------------------------------------------------------------------------------ functions

/** teamsReset(): only the teams of the game without any changes, the players are in them. As after the start of the scripts. */
void gsc_teams_reset()
{
    for (const gscTeam_t& team : gsc_teams_list) {
        if (team.id)
            gsc_struct_release(team.id);
    }
    gsc_teams_list = gsc_teams_makeDefault();
    for (gscTeam_t& team : gsc_teams_list)
        gsc_teams_readFields(&team);
    for (std::string& team : gsc_teams_players)
        team.clear();
}

/**
 * teamsAdd(<name>): a new team, returns its structure. Fields (the ones of the teams of the game have other defaults):
 *   heading     string or &"KEY"
 *   icon        round icon in front of the heading, name of the material
 *   color       (r, g, b) of the heading and of the won rounds in the progress of the match, default white
 *   score       number behind the heading, undefined or "" = none (allies and axis: the one of the game until it is set)
 *   order       number, the lower ones are higher in the scoreboard: 0 (default), "none" 1, "spectator" 2. Teams with the same one are ordered
 *               by scoreboardSetTeamOrder.
 *   showEmpty   true = the heading is there also when nobody is in the team
 *   group       teams with the same group are mates of each other, default the name of the team
 *   solo        true = the players of the team are not mates of each other ("none")
 *   seesAll     true = they see all values of everybody ("spectator")
 */
void gsc_teams_add()
{
    gscTeam_t team;
    team.name = gsc_struct_getOption(gsc_struct_getParamValue(0));
    if (!gsc_struct_isName(team.name) || team.name == "draw") {         // "draw" is a result in the progress of the match
        Scr_ParamError(0, va("invalid name of a team '%.100s', use letters, digits and '_'", team.name.c_str()));
        return;
    }
    if (gsc_teams_find(team.name) >= 0) {
        Scr_ParamError(0, va("there already is a team '%.100s', use teamsGet()", team.name.c_str()));
        return;
    }
    if (gsc_teams_list.size() >= TEAMS_MAX) {
        Scr_Error(va("at most %d teams with the 4 ones of the game", TEAMS_MAX));
        return;
    }
    team.id = gsc_struct_create();
    gsc_teams_readFields(&team);
    gsc_teams_list.push_back(team);
}

/** Name of the team given as the parameter, "" = there is none (it is a script error then). */
std::string gsc_teams_getParam(unsigned int param)
{
    std::string name = gsc_struct_getOption(gsc_struct_getParamValue(param));
    if (gsc_teams_find(name) >= 0)
        return name;
    Scr_ParamError(param, va("unknown team '%.100s', use \"allies\", \"axis\", \"spectator\", \"none\" or a name from teamsAdd()", name.c_str()));
    return "";
}

/** teamsGet(<name>): structure of the team, also of "allies", "axis", "none" (players without a team) and "spectator". */
void gsc_teams_get()
{
    int team = gsc_teams_find(gsc_teams_getParam(0));
    if (team < 0)
        return;
    if (gsc_teams_list[team].id)
        gsc_struct_return(gsc_teams_list[team].id);
    else
        gsc_teams_list[team].id = gsc_struct_create();
}

/** teamsRemove(<name>): only a team from teamsAdd(). Its players are in the teams of the game again, the rows of the scoreboard in "none". */
void gsc_teams_remove()
{
    int team = gsc_teams_find(gsc_teams_getParam(0));
    if (team < 0)
        return;
    if (gsc_teams_list[team].gameTeam >= 0) {
        Scr_ParamError(0, va("'%.100s' is a team of the game, it can not be removed", gsc_teams_list[team].name.c_str()));
        return;
    }
    for (std::string& name : gsc_teams_players) {
        if (name != gsc_teams_list[team].name)
            continue;
        gsc_struct_warn(va("teams: the team \"%.100s\" was removed, its players are in the teams of the game", name.c_str()));
        name.clear();
    }
    gsc_struct_release(gsc_teams_list[team].id);
    gsc_teams_list.erase(gsc_teams_list.begin() + team);
}

/** player teamsSetTeam(<name>): until it is set again, he leaves or the scripts start again. undefined = by his team in the game. */
void gsc_teams_playerSetTeam(scr_entref_t ref)
{
    if (!gsc_player_check(ref))
        return;
    if (gsc_struct_getParamValue(0).type == VAR_UNDEFINED) {
        gsc_teams_players[ref.entnum].clear();
        return;
    }
    std::string team = gsc_teams_getParam(0);
    if (!team.empty())
        gsc_teams_players[ref.entnum] = team;
}


// ------------------------------------------------------------------------------------------------------------------------------ relations

/** Team of the player: the one the script moved him to, else the one of his team in the game. */
int gsc_teams_getOfPlayer(int clientNum)
{
    int team = gsc_teams_players[clientNum].empty() ? -1 : gsc_teams_find(gsc_teams_players[clientNum]);
    if (team >= 0)
        return team;
    const gclient_t* client = g_entities[clientNum].client;
    int gameTeam = client ? client->team : TEAM_NONE;
    for (size_t i = 0; i < gsc_teams_list.size(); i++) {
        if (gsc_teams_list[i].gameTeam == gameTeam)
            return (int)i;
    }
    return gsc_teams_find("none");
}

/** True when the players of the team are mates of a viewer from viewerTeam. The viewer himself is always his own mate, also in a solo team. */
bool gsc_teams_isMateTeam(int viewerTeam, int team)
{
    return !gsc_teams_list[viewerTeam].solo && gsc_teams_list[viewerTeam].group == gsc_teams_list[team].group;
}

/** True when the player is a mate of the viewer (both are client numbers). */
bool gsc_teams_isMate(int viewer, int clientNum)
{
    return viewer == clientNum || gsc_teams_isMateTeam(gsc_teams_getOfPlayer(viewer), gsc_teams_getOfPlayer(clientNum));
}

bool gsc_teams_isSolo(int team)
{
    return gsc_teams_list[team].solo;
}

bool gsc_teams_seesAll(int team)
{
    return gsc_teams_list[team].seesAll;
}

/**
 * The player whose mates matter for the client: himself. For one who sees everything (a spectator) it is the player he follows, the others have
 * only their own mates, no matter whom they follow.
 */
int gsc_teams_getViewed(int clientNum)
{
    const gclient_t* client = g_entities[clientNum].client;
    int followed = client ? client->ps.clientNum : clientNum;
    if (followed == clientNum || followed < 0 || followed >= sv_maxclients->value.integer || !g_entities[followed].client)
        return clientNum;
    return gsc_teams_seesAll(gsc_teams_getOfPlayer(clientNum)) ? followed : clientNum;
}


// ------------------------------------------------------------------------------------------------------------------------------ data

/** It is another number after the team of a player or the relations have changed: what the players may see has to be made again. */
int gsc_teams_getChanges()
{
    return gsc_teams_changes;
}

/** True while the clients keep the teams from before map_restart(true), see server_data_isRestarting(). */
bool gsc_teams_isRestarting()
{
    return server_data_isRestarting(gsc_teams_restartTime);
}

const std::string& gsc_teams_getName(int team)
{
    return gsc_teams_list[team].name;
}

/** Record of the team without the players (teams_format.h). */
static std::string gsc_teams_makeRecord(const gscTeam_t& team, bool withScore)
{
    std::string record = "|t," + team.name + "," + data_format_escape(team.heading) + "," + data_format_escape(team.icon) + "," + team.color + ",";
    if (withScore && team.hasScore)
        record += va("%d", team.score);
    record += va(",%d,", team.order);
    if (team.showEmpty)
        record += team.showEmpty;
    return record;
}

/** Name of a side of the game: the key of a translation or a text of the mod. */
static std::string gsc_teams_getGameHeading(const char* name)
{
    bool key = strchr(name, '_') && strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == strlen(name);
    return key ? std::string(1, LOCALIZATION_MARKER_LOCALIZED) + name : name;
}

/**
 * The teams as they are now, for a snapshot of the scoreboard. The names, flags and colors of allies and axis are of the nations of this map, so
 * they are a part of it.
 */
std::string gsc_teams_makeSnapshot()
{
    std::string text = "1";
    for (gscTeam_t team : gsc_teams_list) {
        gsc_teams_readFields(&team);
        bool gameColor = false;
        if (team.gameTeam == TEAM_ALLIES || team.gameTeam == TEAM_AXIS) {
            bool allies = team.gameTeam == TEAM_ALLIES;
            if (team.heading.empty())
                team.heading = gsc_teams_getGameHeading(Dvar_GetString(allies ? "g_TeamName_Allies" : "g_TeamName_Axis"));
            const char* flag = Dvar_GetString(allies ? "g_ScoresBanner_Allies" : "g_ScoresBanner_Axis");
            if (team.icon.empty() && strncmp(flag, "mpflag_", 7) == 0)
                team.icon = std::string("hudicon_") + (flag + 7);
            // Not Dvar_GetString: for a color it returns the bytes of the color as a pointer
            const dvar_t* color = Dvar_GetDvarByName(allies ? "g_TeamColor_Allies" : "g_TeamColor_Axis");
            if (team.color.empty() && color && color->type == DVAR_TYPE_COLOR) {
                const float rgb[3] = { (float)color->value.color[0] / 255.0f, (float)color->value.color[1] / 255.0f, (float)color->value.color[2] / 255.0f };
                team.color = data_format_makeColor(rgb);
                gameColor = true;
            }
        }
        text += gsc_teams_makeRecord(team, true) + (gameColor ? ",g" : "");
    }
    return text;
}

/** Called after every game frame of the server, before the modules that use the teams. */
void gsc_teams_serverFrame()
{
    static std::string lastDef, lastRelations, lastWithoutScores;
    static int lastTime = 0;

    std::string text = "1", withoutScores, relations, players;
    for (gscTeam_t& team : gsc_teams_list) {
        gsc_teams_readFields(&team);
        text += gsc_teams_makeRecord(team, true);
        withoutScores += gsc_teams_makeRecord(team, false);
        relations += team.name + "," + data_format_escape(team.group) + va(",%d,%d|", team.solo, team.seesAll);
    }

    // The scripts have other teams than before the restart: do not wait
    if (withoutScores + relations != lastDef)
        gsc_teams_restartTime = 0;
    lastDef = withoutScores + relations;
    if (gsc_teams_isRestarting())
        return;

    for (int i = 0; i < sv_maxclients->value.integer; i++) {        // svs_clients has only this many
        const gclient_t* client = g_entities[i].client;
        if (svs_clients[i].state >= CS_CONNECTED && client && client->connected != 0)
            players += va("%s,%d.%d", players.empty() ? "|p" : "", i, gsc_teams_getOfPlayer(i));
    }
    text += players;
    withoutScores += players;
    relations += players;

    if (relations != lastRelations)
        gsc_teams_changes++;
    lastRelations = relations;

    int elapsed = svs_time - lastTime;
    if (withoutScores == lastWithoutScores && elapsed >= 0 && elapsed < GSC_TEAMS_SCORE_INTERVAL)
        return;
    lastWithoutScores = withoutScores;
    lastTime = svs_time;
    if (!server_data_set(SERVER_DATA_TEAMS, text))
        gsc_struct_warn("teams: the definition is too long to be sent, the players keep the last one");
}

void gsc_teams_onClientDisconnect(int clientNum)
{
    gsc_teams_players[clientNum].clear();
}

/** Called before the scripts are freed: complete = new map or restart, false = map_restart(true) that keeps the persistent variables. */
void gsc_teams_onScriptShutdown(bool complete)
{
    gsc_teams_reset();
    gsc_teams_restartTime = complete ? 0 : svs_time;
}
