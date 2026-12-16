#ifndef PLAYER_NAME_H
#define PLAYER_NAME_H

#include "shared.h"

#if COD2X_WIN32
void player_name_clean(const char* name, char* out, int outSize, bool cod2xRules);
#endif
void player_name_patch();

#endif
