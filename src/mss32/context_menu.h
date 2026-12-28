#ifndef CONTEXT_MENU_H
#define CONTEXT_MENU_H

// Context menus defined by the scripts of the server, see context_menu.cpp

#include <string>

#include "../shared/cod2_menu.h"

// What opened the menu knows the clicked target (a player), the menu does not
struct contextMenuOwner_t {
    bool (*isAlive)(int target);                                                // false = the menu closes (the player left, the scoreboard is closed)
    bool (*isFor)(int target, char who);                                        // is an item with "who" (t = team, e = enemy, s = spectator) for the target
    bool (*getValue)(int target, const std::string& name, std::string* value);  // {name} in a text, translated; false = unknown name
};

bool context_menu_open(const contextMenuOwner_t* owner, const std::string& menu, int target, const std::string& responseTarget, itemDef_t* item, float x, float y);
void context_menu_close();
int context_menu_getTarget(const contextMenuOwner_t* owner);
bool context_menu_hasMouse();

void context_menu_draw();
bool context_menu_handleKey(int key, int down);

void context_menu_init();
void context_menu_frame();

#endif
