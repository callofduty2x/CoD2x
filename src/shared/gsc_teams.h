#ifndef GSC_TEAMS_H
#define GSC_TEAMS_H

#include <string>

#include "cod2_script.h"

// Definition (set by the scripts of every map / round)
void gsc_teams_reset();
void gsc_teams_add();
void gsc_teams_get();
void gsc_teams_remove();
void gsc_teams_playerSetTeam(scr_entref_t ref);

// A team is a number that is valid only in this frame, the modules keep the names
int gsc_teams_find(const std::string& name);
std::string gsc_teams_getParam(unsigned int param);
int gsc_teams_getOfPlayer(int clientNum);
const std::string& gsc_teams_getName(int team);
std::string gsc_teams_makeSnapshot();

// Relations
bool gsc_teams_isMateTeam(int viewerTeam, int team);
bool gsc_teams_isMate(int viewer, int clientNum);
bool gsc_teams_isSolo(int team);
bool gsc_teams_seesAll(int team);
int gsc_teams_getViewed(int clientNum);

int gsc_teams_getChanges();
bool gsc_teams_isRestarting();
void gsc_teams_onClientDisconnect(int clientNum);
void gsc_teams_onScriptShutdown(bool complete);
void gsc_teams_serverFrame();

#endif
