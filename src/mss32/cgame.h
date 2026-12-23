#ifndef CGAME_H
#define CGAME_H

extern bool cgame_hideServerIp;
extern bool cgame_matchActive;

void cgame_init();
void cgame_frame();
void cgame_patch();

#endif