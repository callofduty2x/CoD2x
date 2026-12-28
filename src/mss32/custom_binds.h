#ifndef CUSTOM_BINDS_H
#define CUSTOM_BINDS_H

struct itemDef_t;
struct menuDef_t;
struct ownerDraw_t;

#define FEEDER_CUSTOM_BINDS 51      // "feeder" of the list of the custom binds, the game uses 0 .. 24 (ui/menudef.h)

// The list: number of the rows, text of a column (drawn after the return)
int custom_binds_getRowCount();
const char* custom_binds_itemText(const itemDef_t* item, int column, int index);

// Items of the popups: preview and warning of the edited bind, text of the questions and messages
void custom_binds_drawInfo(const ownerDraw_t& draw);
void custom_binds_drawPopup(const ownerDraw_t& draw);

// Key of the open menu, true = used
bool custom_binds_handleKey(menuDef_t* menu, int key, int down);

void custom_binds_frame();
void custom_binds_init();

#endif
