#ifndef CGAME_H
#define CGAME_H

#include <string>

// The text of the command echo with the values of the cvars in place of $(name)
std::string cgame_getEchoText(const char* text);

extern bool cgame_hideServerIp;
extern bool cgame_matchActive;

const char* CL_GetServerIPAddress();    // "" when the IP address is hidden

void cgame_init();
void cgame_frame();
void cgame_patch();

#endif