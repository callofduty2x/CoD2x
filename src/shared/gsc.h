#ifndef GSC_H
#define GSC_H

#include "server.h"

bool gsc_beforeMapChangeOrRestart(bool fromScript, bool bComplete, bool shutdown, sv_map_change_source_e source);
int gsc_getScriptId();
bool gsc_isCallbackValid(int scriptId);
void gsc_frame();
void gsc_init();
void gsc_patch();

#endif