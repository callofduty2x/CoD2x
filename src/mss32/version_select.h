#ifndef VERSION_SELECT_H
#define VERSION_SELECT_H

#include <string>
#include <vector>

struct itemDef_t;
struct menuDef_t;
struct ownerDraw_t;

#define FEEDER_VERSIONS     53      // "feeder" of the list of versions, the game uses 0 .. 24 (ui/menudef.h)

// A version of CoD2x in the list
struct versionSelect_t {
    std::string version;        // "1.4.6.8"
    std::string date;           // day of the release, for the player
    std::string url;            // of its mss32.dll, empty = the installed version
};

// The versions the master server offers and the installed one, newest first
void version_select_setVersions(const std::vector<versionSelect_t>& versions);

// The list: number of the rows, text of a column (drawn after the return)
int version_select_getRowCount();
const char* version_select_itemText(itemDef_t* item, int column, int index);

// Item of the menu: text of the question
void version_select_drawPopup(const ownerDraw_t& draw);

// Key of the open menu, true = used
bool version_select_handleKey(menuDef_t* menu, int key, int down);

void version_select_frame();
void version_select_init();

#endif
