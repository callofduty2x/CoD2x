#ifndef GSC_SCOREBOARD_H
#define GSC_SCOREBOARD_H

#include "cod2_script.h"

// Definition (set by the scripts of every map / round)
void gsc_scoreboard_reset();
void gsc_scoreboard_addColumnText();
void gsc_scoreboard_addColumnIcon();
void gsc_scoreboard_addColumnNick();
void gsc_scoreboard_addColumnPing();
void gsc_scoreboard_addBackground();
void gsc_scoreboard_setSort();
void gsc_scoreboard_setTeamOrder();
void gsc_scoreboard_setWidth();
void gsc_scoreboard_setFontSize();
void gsc_scoreboard_setFooter();
void gsc_scoreboard_setContextMenu();

// Values of the players and rows made by the script
void gsc_scoreboard_playerSetColumnValue(scr_entref_t ref);
void gsc_scoreboard_playerSetBackground(scr_entref_t ref);
void gsc_scoreboard_addRow();
void gsc_scoreboard_setRowValue();
void gsc_scoreboard_setRowBackground();
void gsc_scoreboard_removeRow();

// Progress of the match (kept over map_restart(true))
void gsc_scoreboard_showProgress();
void gsc_scoreboard_addProgress();
void gsc_scoreboard_clearProgress();

// Saved scoreboards of the previous maps
void gsc_scoreboard_saveSnapshot();
void gsc_scoreboard_removeSnapshots();
void gsc_scoreboard_onServerShutdown();

void gsc_scoreboard_sendSoon();
void gsc_scoreboard_onClientDisconnect(int clientNum);
void gsc_scoreboard_onScriptShutdown(bool complete);
void gsc_scoreboard_serverFrame();

#endif
