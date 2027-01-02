/*
 * Lists of the menus (ITEM_TYPE_LISTBOX). A list box has no rows of its own, its "feeder" is the number of the list it shows.
 * The game asks for the number of the rows (UI_FeederCount) and for the text of every column (UI_FeederItemText).
 *
 * The lists of CoD2x are in the table menu_feeder_lists, the other ones are the lists of the game. A new list: a FEEDER_*
 * number in menu_feeder.h, a row in the table, and a list box with the number in the .menu file.
 *
 * The selected row is kept by the game in the item of the menu (cursorPos), the modules read it from there (menu_helper.cpp).
 */

#include "menu_feeder.h"

#include "shared.h"
#include "config_editor.h"
#include "custom_binds.h"
#include "demo_browser.h"
#include "filmtweak_maps.h"
#include "server_browser.h"
#include "text.h"
#include "version_select.h"
#include "../shared/cod2_menu.h"

// A list of CoD2x
struct menuFeeder_t {
    int feeder;
    int (*getRowCount)();
    // Text of a column, NULL for none. It is drawn after the return. list is the drawn list box: the width of the column,
    // the font, and the color of the row can be set in it.
    const char* (*itemText)(itemDef_t* list, int column, int index);
};

static const menuFeeder_t menu_feeder_lists[] = {
    { FEEDER_DEMOS,             demo_browser_getRowCount,       demo_browser_itemText },
    { FEEDER_CUSTOM_BINDS,      custom_binds_getRowCount,       custom_binds_itemText },
    { FEEDER_CONFIG,            config_editor_getRowCount,      config_editor_itemText },
    { FEEDER_VERSIONS,          version_select_getRowCount,     version_select_itemText },
    { FEEDER_FILMTWEAK_MAPS,    filmtweak_maps_getRowCount,     filmtweak_maps_itemText },
};

// The list box being drawn (Item_ListBox_Paint), else NULL
static itemDef_t* menu_feeder_listBox = NULL;


/** The list of CoD2x with the number, NULL for a list of the game. */
static const menuFeeder_t* menu_feeder_find(float feederID)
{
    for (const menuFeeder_t& list : menu_feeder_lists) {
        if (feederID == list.feeder)
            return &list;
    }
    return NULL;
}

// 00537470    int32_t UI_FeederCount(float feederID)
static int UI_FeederCount(float feederID)
{
    // CoD2x: the lists of CoD2x
    const menuFeeder_t* list = menu_feeder_find(feederID);
    if (list)
        return list->getRowCount();
    // CoD2x: End

    // Call the original function
    return call<int>(0x00537470, feederID);
}

// 00537600    char* UI_FeederItemText(int32_t column @ eax, int32_t index @ ecx, float feederID, void** handle)
static const char* UI_FeederItemText(eax<int> column, ecx<int> index, float feederID, void** handle)
{
    // CoD2x: the lists of CoD2x
    const menuFeeder_t* list = menu_feeder_find(feederID);
    if (list) {
        *handle = NULL;
        return list->itemText(menu_feeder_listBox, column, index);
    }
    // CoD2x: End

    // Call the original function
    const char* text = call<const char*>(0x00537600, column, index, feederID, handle);

    // CoD2x: the names and the players of the servers
    if (feederID == FEEDER_SERVERS && menu_feeder_listBox)
        return server_browser_itemText(menu_feeder_listBox, column, index, text);
    // CoD2x: End

    return text;
}

// 00540d40    void Item_ListBox_Paint(void* dc, void* item)
static void Item_ListBox_Paint(displayContextDef_t* dc, itemDef_t* item)
{
    // CoD2x: the order of the servers; UI_FeederItemText needs the width of the column and the font
    if (item->special == FEEDER_SERVERS)
        server_browser_listPaintBegin();
    menu_feeder_listBox = item;
    // CoD2x: End

    // Call the original function
    call(0x00540d40, dc, item);

    // CoD2x: end of the list, the row of the selected server
    menu_feeder_listBox = NULL;
    text_setLiteral(false); // a list can set it for its last drawn text
    if (item->special == FEEDER_SERVERS)
        server_browser_listPaintEnd(item);
    // CoD2x: End
}

/** Called before the entry point is called. Used to patch the memory. */
void menu_feeder_patch()
{
    // List box: drawing, scrolling, keys
    patch_call(0x0053c089, (unsigned int)UI_FeederCount);
    patch_call(0x0053c36a, (unsigned int)UI_FeederCount);
    patch_call(0x0053c9e3, (unsigned int)UI_FeederCount);
    patch_call(0x0053ce40, (unsigned int)UI_FeederCount);
    patch_call(0x00540d71, (unsigned int)UI_FeederCount);

    patch_call<UI_FeederItemText>(0x00541304);                  // Item_ListBox_Paint - a list with columns
    patch_call(0x0054200f, (unsigned int)Item_ListBox_Paint);   // Item_Paint (sub_541940)
}
