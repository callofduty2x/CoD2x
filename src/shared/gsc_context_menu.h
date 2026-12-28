#ifndef GSC_CONTEXT_MENU_H
#define GSC_CONTEXT_MENU_H

#include <string>

#include "cod2_script.h"

bool gsc_context_menu_isPath(const std::string& path);
void gsc_context_menu_reset();
void gsc_context_menu_addItem();
void gsc_context_menu_playerSetState(scr_entref_t ref);

int gsc_context_menu_getTag(int clientNum);
bool gsc_context_menu_isResponse(const char* response);
bool gsc_context_menu_checkResponse(char* response);

void gsc_context_menu_onClientDisconnect(int clientNum);
void gsc_context_menu_onScriptShutdown(bool complete);
void gsc_context_menu_serverFrame();

#endif
