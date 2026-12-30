/*
 * Disabled menu items look disabled.
 *
 * The engine draws the text of an item disabled by its enableDvar / disableDvar in the disableColor of the menu
 * (Item_TextColor, 0053f1e0), but the bar of a slider and the value of a text field in the color of an enabled item: a
 * disabled slider of the options had a grey label and a white bar and number. Both are drawn in the disableColor here.
 * The slider is hooked here, the text field in editfield.cpp (it has the hook of its paint).
 */

#include "menu_disabled.h"

#include <string.h>

#include "shared.h"

/**
 * For the paint of a disabled item: puts the disableColor of the menu into the color of the item (the color is saved to
 * 'saved', put it back with menu_disabled_endColor). Returns false and does nothing when the item is not disabled.
 */
bool menu_disabled_beginColor(itemDef_t* item, float* saved)
{
    if (!item->parent || !(item->dvarFlags & (CVAR_ENABLE | CVAR_DISABLE)) || Item_EnableShowViaCvar(item, CVAR_ENABLE))
        return false;
    memcpy(saved, item->window.foreColor, sizeof(item->window.foreColor));
    memcpy(item->window.foreColor, item->parent->disableColor, sizeof(item->window.foreColor));
    return true;
}

/** The color of the item back, after menu_disabled_beginColor returned true. */
void menu_disabled_endColor(itemDef_t* item, const float* saved)
{
    memcpy(item->window.foreColor, saved, sizeof(item->window.foreColor));
}

// 005407e0    void Item_Slider_Paint(void* dc @ eax, struct itemDef_t* item)
// Hooked in Item_Paint: the label, the bar and the thumb of a slider. Named after Quake 3.
static void Item_Slider_Paint(void* dc, itemDef_t* item)
{
    // CoD2x: a disabled slider is drawn in the disableColor like its label
    float saved[4];
    bool disabled = menu_disabled_beginColor(item, saved);
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x005407e0, 1, EAX(dc), PUSH(item));

    // CoD2x: the color of the item back
    if (disabled)
        menu_disabled_endColor(item, saved);
    // CoD2x: End
}

static void Item_Slider_Paint_Win32(itemDef_t* item)
{
    void* dc;
    ASM( movr, dc, "eax" );

    Item_Slider_Paint(dc, item);
}

/** Called before the entry point is called. Used to patch the memory. */
void menu_disabled_patch()
{
    patch_call(0x00542070, (unsigned int)Item_Slider_Paint_Win32); // Item_Paint (sub_541940)
}
