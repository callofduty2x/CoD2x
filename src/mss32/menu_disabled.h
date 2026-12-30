#ifndef MENU_DISABLED_H
#define MENU_DISABLED_H

#include "../shared/cod2_menu.h"

bool menu_disabled_beginColor(itemDef_t* item, float* saved);
void menu_disabled_endColor(itemDef_t* item, const float* saved);

void menu_disabled_patch();

#endif
