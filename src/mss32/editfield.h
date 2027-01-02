#ifndef EDITFIELD_H
#define EDITFIELD_H

#include "../shared/cod2_menu.h"

bool editfield_handleMenuKey(menuDef_t* menu, int key, int down);
void editfield_menuKeyHandled(int key, int down);
void editfield_patch();

#endif
