/*
 * Clicks on the buttons of the menu cod2x_footer (ui_mp/main.menu): the version and the language at the bottom edge of the
 * screen, under the main menu, which has the focus.
 *
 * Vanilla: a click goes to the focused menu. Only a click outside of its rect goes to the open menu with an item under the
 * cursor (0053e660, Menus_HandleOOBClick of Quake 3). The rect of the main menu is 640x480 in the middle of the screen: on a
 * wide screen the buttons are next to it, but on a 4:3 screen it covers them and they could not be clicked.
 *
 * CoD2x: a click on a button of the footer is always outside of the focused menu. The rest is done by the game.
 */

#include "menu_footer.h"

#include "shared.h"
#include "drawing.h"
#include "menu_helper.h"
#include "../shared/cod2_menu.h"

#define MENU_FOOTER_MENU "cod2x_footer"


/** True when the cursor is over a shown button of the footer. */
static bool menu_footer_isCursorOver()
{
    menuDef_t* footer = menu_helper_getOpenMenu(MENU_FOOTER_MENU);
    if (!footer)
        return false;

    float x, y;
    drawing_getMenuCursor(&x, &y);
    for (int i = 0; i < footer->itemCount; i++) {
        if (menu_helper_isMouseItem(footer->items[i], x, y))
            return true;
    }
    return false;
}

// 0053a460    int32_t Rect_ContainsPoint(struct rectDef_t* rect @ eax, float x, float y)
// Hooked in Menu_HandleKey (0x0053ea00): is the cursor inside of the focused menu. 0 = a click goes to the menu under the cursor.
static int Rect_ContainsPoint(const rectDef_t* rect, float x, float y)
{
    // CoD2x: The buttons of the footer are outside of every menu
    if (menu_footer_isCursorOver())
        return 0;
    // CoD2x: End

    // Call the original function
    ASM_CALL_RETURN(int, 0x0053a460, 2, EAX(rect), PUSH(x), PUSH(y));
}

static int Rect_ContainsPoint_Win32(float x, float y)
{
    const rectDef_t* rect;
    ASM( movr, rect, "eax" );

    return Rect_ContainsPoint(rect, x, y);
}


/** Called before the entry point is called. Used to patch the memory. */
void menu_footer_patch()
{
    patch_call(0x0053eb09, (unsigned int)Rect_ContainsPoint_Win32); // Menu_HandleKey
}
