#ifndef MENU_BINDS_H
#define MENU_BINDS_H

struct menuDef_t;

// Key rows of the menus (ITEM_TYPE_BIND) with any command, see menu_binds.cpp

// Updates the table of the keys bound to the commands of the options and of the texts ("[{+attack}]"), before
// CL_GetKeyBindingLocalizedString. A changed key row writes the whole table back into the binds, so it has to be updated
// after Key_SetBinding too.
void Controls_GetConfig();

void menu_binds_reset();
void menu_binds_addMenu(const menuDef_t* menu);
void menu_binds_update();

void menu_binds_patch();

#endif
