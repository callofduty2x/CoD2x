#ifndef CGAME_H
#define CGAME_H

extern bool cgame_hideServerIp;
extern bool cgame_matchActive;

const char* CL_GetServerIPAddress();    // "" when the IP address is hidden

void cgame_init();
void cgame_frame();
void cgame_patch();

#endif