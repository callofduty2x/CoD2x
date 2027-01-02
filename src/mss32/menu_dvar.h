#ifndef MENU_DVAR_H
#define MENU_DVAR_H

// Sliders and value fields of the menus for cvars that are not one float number, see menu_dvar.cpp

struct dvar_s;

struct dvar_s* menu_dvar_getCvar(const char* name, int* index);
const char* menu_dvar_getValueStringSafe(const char* name);
void menu_dvar_setTypedValue(const char* name, float value);
void menu_dvar_patch();

#endif
