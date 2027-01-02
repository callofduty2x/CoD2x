#ifndef MENU_HELPER_H
#define MENU_HELPER_H

#include <string>
#include <vector>

#include "ownerdraw.h"
#include "../shared/cod2_menu.h"

// Shared parts of the menus of CoD2x with a list and popups (demo_browser.cpp, custom_binds.cpp, config_editor.cpp), see
// menu_helper.cpp. menu_helper_fitColumn also for the list of the servers (server_browser.cpp), menu_helper_isMouseItem for
// the scoreboard (ownerdraw_scoreboard.cpp) and the buttons of the main menu (menu_footer.cpp).

menuDef_t* menu_helper_getOpenMenu(const char* name);
void menu_helper_runScript(const char* menuName, const char* script);
bool menu_helper_isButtonFocused(const menuDef_t* menu);
bool menu_helper_isCursorOver(const itemDef_t* item);
bool menu_helper_isMouseItem(itemDef_t* item, float x, float y);

itemDef_t* menu_helper_getList(const char* menuName, int feeder);
int menu_helper_getVisibleRows(const itemDef_t* list);
void menu_helper_selectRow(itemDef_t* list, int row, int rowCount);
void menu_helper_updateHoveredRow(itemDef_t* list, int rowCount);
void menu_helper_scrollTo(itemDef_t* list, int startPos, int rowCount);
int menu_helper_keepSelected(itemDef_t* list, const std::vector<int>& oldRows, const std::vector<int>& rows, int selected);
bool menu_helper_handleListKey(itemDef_t* list, int key, int rowCount);
void menu_helper_fitColumn(std::string& text, const itemDef_t* list, int column);

void menu_helper_editField(const char* menuName, const char* itemName = NULL);
void menu_helper_endEdit();

bool menu_helper_handleEditKey(const menuDef_t* menu, int key);
bool menu_helper_handlePopupKey(const menuDef_t* menu, int key, const char* confirmName, const char* confirmCommand, const char* messageName);

void menu_helper_drawText(const ownerDraw_t& draw, const std::string& text, float x, float y, float width, const float* color, bool isLiteral, bool centered);
void menu_helper_drawPopupText(const ownerDraw_t& draw, const std::string& text, const std::string& name);

#endif
