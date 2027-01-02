/*
 * Menu items drawn by CoD2x (ownerdraw). This module hooks the drawing of the ownerdraw items and the keys of the
 * menus and gives them to the module of the item:
 *
 * 401 ..: items of the menus of CoD2x
 *   ownerdraw 401   Announcements and events of CoD2x in the main menu       ownerdraw_announcements.cpp
 *   ownerdraw 402   Changes of the available update of CoD2x                 ownerdraw_release_notes.cpp
 *   ownerdraw 403   Release notes of the CoD2x versions                      ownerdraw_release_notes.cpp
 *   ownerdraw 404   Preview of the HUD settings in the options menu          ownerdraw_hud_preview.cpp
 *   ownerdraw 405   Preview of the console colors in the options menu        ownerdraw_console_preview.cpp
 *   ownerdraw 406   Information about the row under the cursor in the options ownerdraw_options_info.cpp
 *   ownerdraw 407   Preview of the teammates settings in the options menu    ownerdraw_teammates_preview.cpp
 *   ownerdraw 408   Preview of the player name in the options menu           ownerdraw_name_preview.cpp
 *   ownerdraw 409   Details of the selected demo in the menu Demos           demo_browser.cpp
 *   ownerdraw 410   Text of the popups of the menu Demos                     demo_browser.cpp
 *   ownerdraw 411   Preview and warning of the edited custom bind            custom_binds.cpp
 *   ownerdraw 412   Text of the popups of the custom binds                   custom_binds.cpp
 *   ownerdraw 413   What the selected line of the config is                  config_editor.cpp
 *   ownerdraw 414   Text of the popups of the config editor                  config_editor.cpp
 *   ownerdraw 415   Text of the question before another version is installed version_select.cpp
 *
 * 501 ..: universal items, also for the menus of mods (they take their content from the dvar of the item)
 *   ownerdraw 501   Markdown text, scrolled, with links                      ownerdraw_text_md.cpp
 *   ownerdraw 502   Picture from the web                                     ownerdraw_web_image.cpp
 *   ownerdraw 503   Color box of a cvar, opens the color picker              ownerdraw_color_picker.cpp
 *   ownerdraw 504   Color picker (of the popup menu cod2x_color_picker)      ownerdraw_color_picker.cpp
 *   ownerdraw 505   Reset button of a cvar (shown while it is not default)  ownerdraw_reset.cpp
 *   ownerdraw 506   Scoreboard defined by the scripts of the server          ownerdraw_scoreboard.cpp
 *
 * The menu item gives the position, size, padding of the text (textalignx / textaligny), text scale, color and
 * visibility.
 */

#include "ownerdraw.h"

#include <limits.h>
#include <stdlib.h>

#include "shared.h"
#include "config_editor.h"
#include "context_menu.h"
#include "custom_binds.h"
#include "demo_browser.h"
#include "drawing.h"
#include "editfield.h"
#include "ownerdraw_announcements.h"
#include "ownerdraw_color_picker.h"
#include "ownerdraw_console_preview.h"
#include "ownerdraw_hud_preview.h"
#include "ownerdraw_name_preview.h"
#include "ownerdraw_options_info.h"
#include "ownerdraw_release_notes.h"
#include "ownerdraw_reset.h"
#include "ownerdraw_scoreboard.h"
#include "ownerdraw_teammates_preview.h"
#include "ownerdraw_text_md.h"
#include "ownerdraw_web_image.h"
#include "version_select.h"
#include "../shared/cod2_dvars.h"


/** Number of the cvar, also when it is a text (not registered by cgame yet); def when it does not exist. */
float ownerdraw_getDvarFloat(const char* name, float def)
{
    dvar_t* dvar = Dvar_GetDvarByName(name);
    if (!dvar)
        return def;
    switch (dvar->type) {
        case DVAR_TYPE_BOOL:    return dvar->value.boolean ? 1.0f : 0.0f;
        case DVAR_TYPE_FLOAT:   return dvar->value.decimal;
        case DVAR_TYPE_INT:
        case DVAR_TYPE_ENUM:    return (float)dvar->value.integer;
        case DVAR_TYPE_STRING:  return dvar->value.string && dvar->value.string[0] ? (float)atof(dvar->value.string) : def;
        default:                return def;
    }
}

/** True for an item that draws its "text" itself, not the engine in front of it. */
static bool ownerdraw_drawsOwnText(int ownerDraw)
{
    return ownerDraw == UI_OWNERDRAW_COD2X_TEXT_MD || ownerDraw == UI_OWNERDRAW_COD2X_COLOR_BOX || ownerDraw == UI_OWNERDRAW_COD2X_RESET;
}

/**
 * Draws the "text" of the item (an "@REFERENCE" in the language of the game) from x, on the line textaligny under the top of the
 * item. A text wider than width is drawn smaller; centered: in the middle of the width.
 */
void ownerdraw_drawItemText(const ownerDraw_t& draw, float x, float width, bool centered, const float* color)
{
    const char* text = draw.item->text;
    if (text[0] == '@' && text[1])
        text = UI_SafeTranslateString(text + 1);

    float scale = draw.scale;
    fontHandle_t* font = UI_GetFontHandle(draw.item->textFont, scale);
    float textWidth = (float)UI_TextWidth(text, INT_MAX, font, scale);
    if (textWidth > width) {
        scale *= width / textWidth;
        font = UI_GetFontHandle(draw.item->textFont, scale);
        textWidth = width;
    }
    if (centered)
        x += (width - textWidth) / 2.0f;
    vec4_t textColor = { color[0], color[1], color[2], color[3] };
    UI_DrawText(text, INT_MAX, font, x, draw.y + draw.paddingY, (horizontalAlign_e)draw.horzAlign, (verticalAlign_e)draw.vertAlign, scale,
        textColor, (textStyle_e)draw.textStyle);
}


typedef void (__cdecl *UI_OwnerDraw_t)(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float textAlignX, float textAlignY,
    int32_t ownerDraw, int32_t ownerDrawFlags, int32_t align, float special, fontHandle_t* font, float scale, float* color, materialHandle_t* background, int32_t textStyle);

// 00533700    void UI_OwnerDraw(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float textAlignX, float textAlignY, int32_t ownerDraw, int32_t ownerDrawFlags, int32_t align, float special, void* font, float scale, float* color, void* background, int32_t textStyle)
void UI_OwnerDraw(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float textAlignX, float textAlignY,
    int32_t ownerDraw, int32_t ownerDrawFlags, int32_t align, float special, fontHandle_t* font, float scale, float* color, materialHandle_t* background, int32_t textStyle)
{
    // CoD2x: The drawn menu item is not an argument, the caller (Item_OwnerDraw_Paint) keeps it in edi
    itemDef_t* item;
    ASM( movr, item, "edi" );
    // CoD2x: End

    // CoD2x: Menu items of CoD2x. textalignx / textaligny of the menu item are the padding of the text.
    ownerDraw_t draw = { item, x, y, w, h, textAlignX, textAlignY, horzAlign, vertAlign, scale, color, textStyle };
    // With a text the engine gives the place behind the text
    if (item->text && ownerdraw_drawsOwnText(ownerDraw))
        draw.x = item->window.rect.x;
    switch (ownerDraw) {
        case UI_OWNERDRAW_COD2X_ANNOUNCEMENTS:  ownerdraw_announcements_draw(draw); return;
        case UI_OWNERDRAW_COD2X_UPDATE_CHANGES: ownerdraw_release_notes_drawChanges(draw); return;
        case UI_OWNERDRAW_COD2X_VERSIONS:       ownerdraw_release_notes_drawVersions(draw); return;
        case UI_OWNERDRAW_COD2X_HUD_PREVIEW:    ownerdraw_hud_preview_draw(draw); return;
        case UI_OWNERDRAW_COD2X_CONSOLE_PREVIEW: ownerdraw_console_preview_draw(draw); return;
        case UI_OWNERDRAW_COD2X_OPTIONS_INFO:   ownerdraw_options_info_draw(draw); return;
        case UI_OWNERDRAW_COD2X_TEAMMATES_PREVIEW: ownerdraw_teammates_preview_draw(draw); return;
        case UI_OWNERDRAW_COD2X_NAME_PREVIEW:   ownerdraw_name_preview_draw(draw); return;
        case UI_OWNERDRAW_COD2X_DEMO_DETAILS:   demo_browser_drawDetails(draw); return;
        case UI_OWNERDRAW_COD2X_DEMO_POPUP:     demo_browser_drawPopup(draw); return;
        case UI_OWNERDRAW_COD2X_BIND_INFO:      custom_binds_drawInfo(draw); return;
        case UI_OWNERDRAW_COD2X_BIND_POPUP:     custom_binds_drawPopup(draw); return;
        case UI_OWNERDRAW_COD2X_CONFIG_INFO:    config_editor_drawInfo(draw); return;
        case UI_OWNERDRAW_COD2X_CONFIG_POPUP:   config_editor_drawPopup(draw); return;
        case UI_OWNERDRAW_COD2X_VERSION_POPUP:  version_select_drawPopup(draw); return;
        case UI_OWNERDRAW_COD2X_TEXT_MD:        ownerdraw_text_md_itemDraw(draw); return;
        case UI_OWNERDRAW_COD2X_WEB_IMAGE:      ownerdraw_web_image_draw(draw); return;
        case UI_OWNERDRAW_COD2X_COLOR_BOX:      ownerdraw_color_picker_drawBox(draw); return;
        case UI_OWNERDRAW_COD2X_COLOR_PICKER:   ownerdraw_color_picker_drawPicker(draw); return;
        case UI_OWNERDRAW_COD2X_RESET:          ownerdraw_reset_draw(draw); return;
        case UI_OWNERDRAW_COD2X_SCOREBOARD:     ownerdraw_scoreboard_draw(draw); return;
    }
    // CoD2x: End

    // Call the original function (17 arguments on the stack, more than ASM_CALL takes)
    ((UI_OwnerDraw_t)0x00533700)(x, y, w, h, horzAlign, vertAlign, textAlignX, textAlignY, ownerDraw, ownerDrawFlags, align, special, font, scale, color, background, textStyle);
}


// 0053fa50    void Item_Text_Paint(struct itemDef_t* item @ eax, void* dc)
// Hooked in Item_OwnerDraw_Paint: draws the "text" of an ownerdraw item, the ownerdraw is then drawn behind it.
void Item_Text_Paint(itemDef_t* item, void* dc)
{
    // CoD2x: The text is drawn by the ownerdraw (the markdown, the text of a color box or a reset button)
    if (ownerdraw_drawsOwnText(item->window.ownerDraw))
        return;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0053fa50, 1, EAX(item), PUSH(dc));
}

void Item_Text_Paint_Win32(void* dc)
{
    itemDef_t* item;
    ASM( movr, item, "eax" );

    Item_Text_Paint(item, dc);
}


// 0053ea00    void* Menu_HandleKey(void* dc, void* menu, int32_t key, int32_t down)
// Hooked in UI_KeyEvent (0x00538380): key of the focused UI menu, pressed (down) or released. The names are from
// Quake 3, the functions are not named in the Windows build.
void* Menu_HandleKey(void* dc, menuDef_t* menu, int32_t key, int32_t down)
{
    // CoD2x: An open context menu is over all menus
    if (context_menu_handleKey(key, down))
        return NULL;
    // CoD2x: End

    // CoD2x: The right button over an edit field opens its context menu (cut, copy, paste, ...)
    if (editfield_handleMenuKey(menu, key, down))
        return NULL;
    // CoD2x: End

    // CoD2x: Mouse and scroll keys over the CoD2x texts (links, scrolling), the color pickers and the reset buttons (their
    // click before the row under them). The game gives the mouse wheel only to a list box. Every module gets the key (a
    // released mouse button lets go of a held scrollbar).
    bool used = ownerdraw_announcements_handleKey(menu, key, down);
    used |= ownerdraw_text_md_itemHandleKey(menu, key, down);
    used |= ownerdraw_release_notes_handleKey(menu, key, down);
    used |= ownerdraw_color_picker_handleKey(menu, key, down);
    used |= ownerdraw_reset_handleKey(menu, key, down);
    used |= ownerdraw_scoreboard_handleKey(key, down);
    used |= demo_browser_handleKey(menu, key, down);
    used |= custom_binds_handleKey(menu, key, down);
    used |= config_editor_handleKey(menu, key, down);
    used |= version_select_handleKey(menu, key, down);
    if (used)
        return NULL;
    // CoD2x: End

    // Call the original function
    void* result;
    ASM_CALL(RETURN(result), 0x0053ea00, 4, PUSH(dc), PUSH(menu), PUSH(key), PUSH(down));

    // CoD2x: Edit fields: insert mode, a click puts the cursor at the clicked place
    editfield_menuKeyHandled(key, down);
    // CoD2x: End

    return result;
}



/** Called before the entry point is called. Used to patch the memory. */
void ownerdraw_patch() {
    // Item_OwnerDraw_Paint: item with a text / with an empty text / without a text
    patch_call(0x0054184b, (unsigned int)UI_OwnerDraw);
    patch_call(0x005418ac, (unsigned int)UI_OwnerDraw);
    patch_call(0x00541928, (unsigned int)UI_OwnerDraw);
    patch_call(0x005417bc, (unsigned int)Item_Text_Paint_Win32);

    // UI_KeyEvent
    patch_call(0x0053841a, (unsigned int)Menu_HandleKey);
}
