#ifndef MENU_KEYWORD_H
#define MENU_KEYWORD_H

#include "../shared/cod2_menu.h"

// New keywords of menuDef in the menu files, see menu_keyword.cpp

#define MENU_KEYWORD_MAX            16

void menu_keyword_add(keywordHash_t* keyword);

void menu_keyword_patch();

#endif
