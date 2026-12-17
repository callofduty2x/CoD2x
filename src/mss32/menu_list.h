#ifndef MENU_LIST_H
#define MENU_LIST_H

#include "../shared/cod2_menu.h"

// Menus of a display context: up to MENU_LIST_MAX instead of 128, see menu_list.cpp

#define MENU_LIST_MAX   512

menuDef_t* menu_list_getMenu(displayContextDef_t* dc, int index);

void menu_list_patch();

#endif
