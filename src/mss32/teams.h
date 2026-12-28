#ifndef TEAMS_H
#define TEAMS_H

// Teams defined by the scripts of the server, see teams.cpp

#include <string>
#include <vector>

struct teamsTeam_t {
    std::string name;
    std::string heading;            // not localized yet, "" = the one of the game
    std::string icon;               // "" = the one of the game
    bool hasColor = false;          // false = the one of the game
    float color[3] = {};
    bool hasScore = false;
    int score = 0;
    int order = 0;
    char showEmpty = 0;             // 0 / s / p, see teams_format.h
    bool gameColor = false;         // the color is the one of the game on another map
};

// A team is a number: its place in a list, -1 = none. The list is the one of now or of a saved scoreboard.
const std::vector<teamsTeam_t>& teams_getAll();
int teams_getOfPlayer(int clientNum);
int teams_find(const std::vector<teamsTeam_t>& teams, const std::string& name);
std::vector<teamsTeam_t> teams_parseList(const std::string& text);

std::string teams_getHeading(const teamsTeam_t& team, int players);
std::string teams_getIcon(const teamsTeam_t& team);
void teams_getColor(const teamsTeam_t& team, float* rgb);

void teams_init();
void teams_frame();

#endif
