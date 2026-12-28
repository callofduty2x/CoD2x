/*
 * Key rows of the menus (ITEM_TYPE_BIND) with any command, in the Options menu and in the menus of the mods:
 *   type ITEM_TYPE_BIND
 *   dvar "openscriptmenu ingame mymenu"
 *
 * Vanilla: a row works only for a command of the fixed table g_bindings (005dcd60, 56 commands: "+forward", "vote yes", ...).
 * Each has the two keys bound to it, Controls_GetConfig reads them from the binds and a changed row writes all of them back.
 * The row of another command shows no key and can not be changed.
 *
 * CoD2x: the table is copied into a longer one, the code that uses it is changed to the copy. The commands of the rows of
 * every loaded menu are added behind the ones of the game (UI_AddMenuList, menu_list.cpp). They are removed when the menus
 * are loaded again (another mod); the binds themselves stay. The texts are copied, the memory of the menus is freed then.
 */

#include "menu_binds.h"

#include <string.h>
#include <string>

#include "shared.h"
#include "menu_list.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_menu.h"


#define MENU_BINDS_MAX              256     // commands added by the menus
#define MENU_BINDS_COMMAND_LENGTH   255     // longer ones are not found by the game

static bind_t menu_binds_table[G_BINDINGS_COUNT + MENU_BINDS_MAX];
static std::string menu_binds_commands[MENU_BINDS_MAX]; // the texts of the added commands
static int menu_binds_count = G_BINDINGS_COUNT;         // used entries of the table
static int menu_binds_patchedCount = 0;                 // the count the code uses now
static bool menu_binds_isFullPrinted = false;

// The addresses in the code: of a field of the first command (the start of a loop, or an index is added to it), or of the
// same field behind the last command (the end of a loop)
static const struct {
    unsigned int address;           // of the 4 bytes in the instruction
    unsigned int value;             // the address of the vanilla table there
} menu_binds_references[] = {
    // 00540350, 005403e0: the keys of the table are set as binds, or cleared
    { 0x00540354, 0x005dcd70 }, { 0x005403be, 0x005dd1d0 }, { 0x005403e1, 0x005dcd6c }, { 0x005403f4, 0x005dd1cc },
    // 00540400 - 005405f0: the keys of a command
    { 0x00540405, 0x005dcd60 }, { 0x00540428, 0x005dd1c0 }, { 0x00540451, 0x005dcd60 }, { 0x0054047d, 0x005dd1c0 },
    { 0x005404b0, 0x005dcd6c }, { 0x005404e4, 0x005dcd70 }, { 0x005405a5, 0x005dcd60 }, { 0x005405c8, 0x005dd1c0 },
    { 0x005405d9, 0x005dcd6c },
    // 005405f0    int32_t sub_5405f0(char* command, char* keyNames), used by CL_GetKeyBindingLocalizedString
    { 0x00540608, 0x005dcd60 }, { 0x0054062a, 0x005dd1c0 }, { 0x00540659, 0x005dcd6c }, { 0x0054067b, 0x005dcd70 },
    // The new key of a row (Quake 3 Item_Bind_HandleKey)
    { 0x00540c55, 0x005dcd70 }, { 0x00540c7e, 0x005dd1d0 }, { 0x00540ca4, 0x005dcd6c }, { 0x00540cba, 0x005dcd6c },
    { 0x00540cc0, 0x005dcd70 }, { 0x00540cdc, 0x005dcd6c }, { 0x00540ce8, 0x005dcd70 }, { 0x00540cf1, 0x005dcd70 },
    { 0x00540d03, 0x005dcd70 }, { 0x00540d13, 0x005dcd6c }, { 0x00540d19, 0x005dcd70 },
};


// Reads the first two keys bound to each command of the table. Called by the game often, also in every frame of some hints
// of the HUD.
// 00540310    void Controls_GetConfig()
void Controls_GetConfig()
{
    // CoD2x: the longer table. The original goes through all keys for each command and copies the bind of each key
    // (Controls_GetKeyAssignment in Quake 3, 00540260), too slow for it.
    for (int i = 0; i < menu_binds_count; i++) {
        menu_binds_table[i].bind1 = -1;
        menu_binds_table[i].bind2 = -1;
    }
    for (int key = 0; key < KEY_COUNT; key++) {
        const char* binding = playerKeys[key].binding;
        if (!binding || !binding[0])
            continue;
        for (int i = 0; i < menu_binds_count; i++) {
            bind_t& bind = menu_binds_table[i];
            if (_stricmp(bind.command, binding) != 0)
                continue;
            if (bind.bind1 == -1)
                bind.bind1 = key;
            else if (bind.bind2 == -1)
                bind.bind2 = key;
        }
    }
    // CoD2x: End
}

/** Removes the commands added by the menus. Called before the menus are loaded again. */
void menu_binds_reset()
{
    menu_binds_count = G_BINDINGS_COUNT;
    menu_binds_isFullPrinted = false;
}

/** Adds the commands of the key rows of the loaded menu that are not in the table yet. menu_binds_update has to follow. */
void menu_binds_addMenu(const menuDef_t* menu)
{
    for (int i = 0; i < menu->itemCount; i++) {
        const char* command = menu->items[i]->type == ITEM_TYPE_BIND ? menu->items[i]->dvar : NULL;
        // A line break would end the line of the bind in the config
        if (!command || !command[0] || strlen(command) > MENU_BINDS_COMMAND_LENGTH || strpbrk(command, "\r\n"))
            continue;

        bool isKnown = false;
        for (int j = 0; j < menu_binds_count && !isKnown; j++)
            isKnown = _stricmp(menu_binds_table[j].command, command) == 0;
        if (isKnown)
            continue;

        int index = menu_binds_count - G_BINDINGS_COUNT;
        if (index >= MENU_BINDS_MAX) {
            if (!menu_binds_isFullPrinted)
                Com_Printf("The menus have more than %d commands with a key, \"%s\" can not be changed\n", MENU_BINDS_MAX, command);
            menu_binds_isFullPrinted = true;
            return;
        }
        menu_binds_commands[index] = command;
        menu_binds_table[menu_binds_count++] = { menu_binds_commands[index].c_str(), -1, -1, -1, -1 };
    }
}

/** Changes the code of the game to the table with its count of commands now. */
static void menu_binds_patchReferences()
{
    const unsigned int start = (unsigned int)g_bindings;
    const unsigned int end = (unsigned int)(g_bindings + G_BINDINGS_COUNT);
    for (const auto& reference : menu_binds_references) {
        unsigned int value = reference.value >= end ?
            (unsigned int)(menu_binds_table + menu_binds_count) + (reference.value - end) :
            (unsigned int)menu_binds_table + (reference.value - start);
        patch_int32(reference.address, (int32_t)value);
    }
    menu_binds_patchedCount = menu_binds_count;
}

/** The menus were added: the game uses their commands too, with the keys they have now. */
void menu_binds_update()
{
    if (menu_binds_patchedCount != menu_binds_count)
        menu_binds_patchReferences();
    if (playerKeys)
        Controls_GetConfig();
}


/** Called before the entry point is called. Used to patch the memory. */
void menu_binds_patch()
{
    memcpy(menu_binds_table, g_bindings, G_BINDINGS_COUNT * sizeof(bind_t));

    // The menus loaded already (a hot reload)
    displayContextDef_t* dc = ui_displayContext;
    for (int i = 0; dc && i < dc->menuCount; i++)
        menu_binds_addMenu(menu_list_getMenu(dc, i));

    patch_jump(0x00540310, (unsigned int)Controls_GetConfig);
    menu_binds_update();
}
