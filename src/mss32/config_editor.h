#ifndef CONFIG_EDITOR_H
#define CONFIG_EDITOR_H

struct itemDef_t;
struct menuDef_t;
struct ownerDraw_t;

#define FEEDER_CONFIG 52            // "feeder" of the list of the lines, the game uses 0 .. 24 (ui/menudef.h)

// The list: number of the rows, text of a column (drawn after the return, also sets the color of the row)
int config_editor_getRowCount();
const char* config_editor_itemText(itemDef_t* item, int column, int index);

// What the selected line is, text of the questions and messages
void config_editor_drawInfo(const ownerDraw_t& draw);
void config_editor_drawPopup(const ownerDraw_t& draw);

// Key of the open menu, true = used
bool config_editor_handleKey(menuDef_t* menu, int key, int down);

void config_editor_frame();
void config_editor_init();

#endif
