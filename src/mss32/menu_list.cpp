/*
 * Menus of a display context: up to MENU_LIST_MAX loaded menus instead of 128.
 *
 * Vanilla: the loaded menus of a display context (the UI menus, ui_displayContext 0x01978028, and the HUD menus of cgame,
 * cgDC 0x014b5940) are in the array displayContextDef_t::menus[128] inside the context, followed by menuCount and the
 * stack of open menus. One more menu ends the game in Com_Error "UI_AddMenu: Maximum number of menus 128 exceeded." -
 * the menus of the game, of CoD2x and of a mod together reach it.
 *
 * CoD2x: the menus are in a longer list of CoD2x; menuCount stays where it is, menus[0] holds the address of the list
 * and menus[1..127] are not used:
 *   - the functions that index the array are replaced: UI_AddMenuList (adds the menus of a menu file) and
 *     Menus_FindByName; UI_AddMenu (00542f30, one menu) has no caller in 1.3
 *   - the loops over all menus take the address of the array once, after they checked menuCount > 0. Their instruction
 *     "lea 0x2c(dc), reg" (8d) is changed to "mov 0x2c(dc), reg" (8b) - one byte, the same length - so they read the
 *     address of the list from menus[0]; "add $0x2c, ecx" of 0053e630 becomes "mov 0x2c(ecx), ecx" the same way
 * The address is written into menus[0] with every added menu: cgame clears its context with memset when it starts
 * (0x004c0dfa), menuCount is 0 then and no loop reads menus[0].
 *
 * A list is allocated once for a context and never freed. It stays valid over a hot reload of mss32.dll (it is in the
 * heap of msvcrt.dll): the new instance takes it from menus[0]. MENU_LIST_MAX must not get smaller between two builds
 * that are hot reloaded. A hot reload from a build without this module finds the menus in the array: menu_list_patch
 * moves them into a list before it changes the loops.
 */

#include "menu_list.h"

#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "menu_binds.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_shared.h"


#define MENU_LIST_CONTEXTS  4   // display contexts with a list (the game has 2)

// The list of each context, also when menus[0] was cleared by a memset of the context
static struct {
    displayContextDef_t* dc;
    menuDef_t** menus;
} menu_list_contexts[MENU_LIST_CONTEXTS];


/** Remembers the list of the context. */
static void menu_list_remember(displayContextDef_t* dc, menuDef_t** menus)
{
    for (auto& context : menu_list_contexts) {
        if (context.dc == dc || !context.dc) {
            context.dc = dc;
            context.menus = menus;
            return;
        }
    }
}

/** The list of menus of the display context (MENU_LIST_MAX entries, the first menuCount are used), made with the first menu. */
static menuDef_t** menu_list_get(displayContextDef_t* dc)
{
    // menus[0] is NULL or a list, also one of the instance before a hot reload: only CoD2x adds menus
    menuDef_t** menus = (menuDef_t**)dc->menus[0];
    if (menus) {
        menu_list_remember(dc, menus);
        return menus;
    }

    for (auto& context : menu_list_contexts) {
        if (context.dc == dc)
            menus = context.menus;
    }
    if (!menus) {
        menus = (menuDef_t**)calloc(MENU_LIST_MAX, sizeof(menuDef_t*));
        if (!menus)
            Com_Error(ERR_FATAL, "Out of memory for the list of menus");
        menu_list_remember(dc, menus);
    }
    dc->menus[0] = (menuDef_t*)menus;
    return menus;
}

/** The loaded menu of the display context with the index 0 .. menuCount - 1 (dc->menus has only the address of the list). */
menuDef_t* menu_list_getMenu(displayContextDef_t* dc, int index)
{
    if (index < 0 || index >= dc->menuCount)
        return NULL;
    return menu_list_get(dc)[index];
}


// 00542f70    void UI_AddMenuList(void* dc @ esi, struct menuList_t* menuList @ ebx)
static void UI_AddMenuList(displayContextDef_t* dc, menuList_t* menuList)
{
    if (!menuList)
        return;

    // CoD2x: the menus are loaded again (UI_Init), the commands of the key rows of the old ones are not used any more
    if (dc == ui_displayContext && dc->menuCount == 0)
        menu_binds_reset();
    // CoD2x: End

    for (int i = 0; i < menuList->menuCount; i++) {
        menuDef_t* menu = menuList->menus[i];

        // CoD2x: more menus, in the list of CoD2x
        /*
        if (dc->menuCount >= 128)
            Com_Error(ERR_DROP, "UI_AddMenu: Maximum number of menus %d exceeded.", 128);
        dc->menus[dc->menuCount] = menu;
        */
        if (dc->menuCount >= MENU_LIST_MAX)
            Com_Error(ERR_DROP, "UI_AddMenu: Maximum number of menus %d exceeded.", MENU_LIST_MAX);
        menu_list_get(dc)[dc->menuCount] = menu;
        if (dc == ui_displayContext)
            menu_binds_addMenu(menu);
        // CoD2x: End

        dc->menuCount++;
    }

    // CoD2x: the key rows
    menu_binds_update();
    // CoD2x: End
}

static void UI_AddMenuList_Win32()
{
    displayContextDef_t* dc;
    menuList_t* menuList;
    ASM( movr, dc, "esi" );
    ASM( movr, menuList, "ebx" );

    UI_AddMenuList(dc, menuList);
}

// 00546350    MenuList* UI_LoadMenus(char* menuFile, int32_t imageTrack)
// Hooked in SV_SpawnServer: the menus of a match ("ui_mp/ingame.txt"), loaded once with the first map for the client
// of a listen server.
static menuList_t* UI_LoadMenus(const char* menuFile, int32_t imageTrack)
{
    // CoD2x: a dedicated server has no client and no renderer, it does not load menus.
    // A client changed to a dedicated server ("set dedicated 1" in the console or Start New Server, then a map) crashed
    // here: CL_Shutdown unloaded the renderer (gfx_funcs is zeroed) and the keywords of the menu parser, which are set
    // up by the UI of the client, call it ("background" -> Material_RegisterHandle, NULL) - in the original game too,
    // with a ui_mp/wm_quickmessage.menu of a mod that has such a keyword (zPAM).
    // A server started with +set dedicated never sets the keywords up: every menu failed with "unknown menu keyword"
    // and the list was empty.
    if (dedicated->value.integer != 0)
        return NULL;
    // CoD2x: End

    // Call the original function
    menuList_t* ret;
    ASM_CALL(RETURN(ret), 0x00546350, 2, PUSH(menuFile), PUSH(imageTrack));
    return ret;
}

// 0053ac30    struct menuDef_t* Menus_FindByName(void* dc, char* name)
static menuDef_t* Menus_FindByName(displayContextDef_t* dc, const char* name)
{
    // CoD2x: the menus are in the list of CoD2x
    menuDef_t** menus = dc->menuCount > 0 ? menu_list_get(dc) : NULL;
    // CoD2x: End

    for (int i = 0; i < dc->menuCount; i++) {
        if (Q_stricmp(name, menus[i]->window.name) == 0)
            return menus[i];
    }
    return NULL;
}


/**
 * Moves the loaded menus of the context from its array into a list. For a hot reload from a build without this module,
 * at the start of the game the contexts have no menus yet.
 */
static void menu_list_moveFromArray(displayContextDef_t* dc)
{
    int count = dc->menuCount;
    if (count <= 0 || count > 128)
        return;

    menuDef_t* loaded[128];
    memcpy(loaded, dc->menus, sizeof(menuDef_t*) * count);
    dc->menus[0] = NULL;
    menuDef_t** menus = menu_list_get(dc);
    memcpy(menus, loaded, sizeof(menuDef_t*) * count);
}


/** Called before the entry point is called. Used to patch the memory. */
void menu_list_patch()
{
    // The loops still read the array (the game starts, or a hot reload from a build without this module)
    if (*(uint8_t*)0x0054277b == 0x8d) {
        menu_list_moveFromArray(ui_displayContext);
        menu_list_moveFromArray(cg_displayContext);
    }

    // The functions that index the array, for all their callers (Menus_FindByName has 60)
    patch_jump(0x00542f70, (unsigned int)UI_AddMenuList_Win32);
    patch_jump(0x0053ac30, (unsigned int)Menus_FindByName);

    patch_call(0x00458db9, (unsigned int)UI_LoadMenus);     // in SV_SpawnServer: "ui_mp/ingame.txt"

    // The loops over all menus: "lea 0x2c(dc), reg" -> "mov 0x2c(dc), reg", the address of the list from menus[0]
    patch_byte(0x0040cb3c, 0x8b);   // 8d 68 2c   lea 0x2c(%eax),%ebp   client (after CL_Disconnect): calls 0053acd0 for every UI menu
    patch_byte(0x005325dc, 0x8b);   // 8d 5e 2c   lea 0x2c(%esi),%ebx   005325c0: calls 0053acd0 for every UI menu
    patch_byte(0x00538161, 0x8b);   // 8d 5e 2c   lea 0x2c(%esi),%ebx   UI_Init: calls 0053acd0 for every UI menu
    patch_byte(0x00539a4c, 0x8b);   // 8d 5e 2c   lea 0x2c(%esi),%ebx   UI_CloseAll: calls 0053acd0 for every UI menu
    patch_byte(0x0053add1, 0x8b);   // 8d 5e 2c   lea 0x2c(%esi),%ebx   0053adc0 (dc @ eax): calls 0053acd0 for every menu
    patch_byte(0x0053e76d, 0x8b);   // 8d 45 2c   lea 0x2c(%ebp),%eax   counts the menus with the flags 0x4004 (inlined 0053e630)
    patch_byte(0x0054277b, 0x8b);   // 8d 55 2c   lea 0x2c(%ebp),%edx   Menu_PaintAll: draws the visible menus that are not open

    // 0053e630 (dc @ ecx), counts the menus with the flags 0x4004: "add $0x2c, ecx" (83 c1 2c) -> "mov 0x2c(ecx), ecx" (8b 49 2c)
    uint8_t mov[3] = { 0x8b, 0x49, 0x2c };
    patch_copy(0x0053e63c, mov, sizeof(mov));
}
