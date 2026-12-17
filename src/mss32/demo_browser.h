#ifndef DEMO_BROWSER_H
#define DEMO_BROWSER_H

struct itemDef_t;
struct menuDef_t;
struct ownerDraw_t;

#define FEEDER_DEMOS        50      // "feeder" of the list of demos, the game uses 0 .. 24 (ui/menudef.h)

// Text of a column of the list (drawn after the return)
const char* demo_browser_itemText(const itemDef_t* item, int column, int index);

// Items of the menus: details of the selected demo, text of the popup
void demo_browser_drawDetails(const ownerDraw_t& draw);
void demo_browser_drawPopup(const ownerDraw_t& draw);

// Key of the open menu, true = used
bool demo_browser_handleKey(menuDef_t* menu, int key, int down);

void demo_browser_frame();
void demo_browser_unload();
void demo_browser_init();
void demo_browser_patch();

#endif
