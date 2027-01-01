#ifndef EDITFIELD_NUMBER_H
#define EDITFIELD_NUMBER_H

#include <string>

#include "../shared/cod2_menu.h"

bool editfield_number_isItem(const itemDef_t* item);
bool editfield_number_isEdited(const itemDef_t* item);
bool editfield_number_begin(itemDef_t* item);
void editfield_number_end(bool apply);
void editfield_number_checkEnd();
void editfield_number_handleClick();
bool editfield_number_isValid(const std::string& text);
std::string editfield_number_getText(const itemDef_t* item);
void editfield_number_init();
void editfield_number_unload();

#endif
