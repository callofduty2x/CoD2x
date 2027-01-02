#ifndef DEMO_BROWSER_H
#define DEMO_BROWSER_H

struct itemDef_t;
struct menuDef_t;
struct ownerDraw_t;

// The list: number of the rows, text of a column (drawn after the return)
int demo_browser_getRowCount();
const char* demo_browser_itemText(itemDef_t* item, int column, int index);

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
