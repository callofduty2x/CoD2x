/*
 * Shared parts of the menus of CoD2x with a list and popups: the menu Demos (demo_browser.cpp), the custom binds
 * (custom_binds.cpp) and the config (config_editor.cpp) of the Options.
 */

#include "menu_helper.h"

#include <limits.h>
#include <string.h>
#include <algorithm>

#include "shared.h"
#include "charset.h"
#include "drawing.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"

#define MENU_WHEEL_ROWS     3       // rows scrolled by a step of the mouse wheel
#define MENU_TEXT_MAX       512     // characters of a text that is cut to a width


/** The open menu with the name, NULL if it is not open. */
menuDef_t* menu_helper_getOpenMenu(const char* name)
{
    displayContextDef_t* dc = ui_displayContext;
    if (!dc)
        return NULL;
    for (int i = 0; i < dc->openMenuCount && i < 16; i++) {
        menuDef_t* menu = dc->menuStack[i];
        if (menu && menu->window.name && _stricmp(menu->window.name, name) == 0)
            return menu;
    }
    return NULL;
}

/** Runs the script commands ("open ...") in the open menu. */
void menu_helper_runScript(const char* menuName, const char* script)
{
    menuDef_t* menu = menu_helper_getOpenMenu(menuName);
    if (menu && menu->itemCount > 0)
        Item_RunScript(ui_displayContext, menu->items[0], script);
}

/** A button under the cursor: Enter runs its action. */
bool menu_helper_isButtonFocused(const menuDef_t* menu)
{
    for (int i = 0; i < menu->itemCount; i++) {
        const itemDef_t* item = menu->items[i];
        if (item->type == ITEM_TYPE_BUTTON && (item->window.flags & (WINDOW_HASFOCUS | WINDOW_VISIBLE)) == (WINDOW_HASFOCUS | WINDOW_VISIBLE))
            return true;
    }
    return false;
}

/** True if the cursor of the menus is over the item. */
bool menu_helper_isCursorOver(const itemDef_t* item)
{
    const rectDef_t& rect = item->window.rect;
    float x = (float)ui_displayContext->cursorx;
    float y = (float)ui_displayContext->cursory;
    return x >= rect.x && x <= rect.x + rect.w && y >= rect.y && y <= rect.y + rect.h;
}

/** True when the item of an open menu is shown, reacts to the mouse and is at the point (real screen pixels, with its aligns). */
bool menu_helper_isMouseItem(itemDef_t* item, float x, float y)
{
    if (!(item->window.flags & WINDOW_VISIBLE) || (item->window.staticFlags & WINDOW_DECORATION))
        return false;
    if ((item->dvarFlags & (CVAR_SHOW | CVAR_HIDE)) && !Item_EnableShowViaCvar(item, CVAR_SHOW))
        return false;
    if ((item->dvarFlags & (CVAR_ENABLE | CVAR_DISABLE)) && !Item_EnableShowViaCvar(item, CVAR_ENABLE))
        return false;
    const rectDef_t& rect = item->window.rect;
    return drawing_screenRect(rect.x, rect.y, rect.w, rect.h, rect.horzAlign, rect.vertAlign).contains(x, y);
}

/** The list box with the feeder in the open menu, NULL if the menu is not open. */
itemDef_t* menu_helper_getList(const char* menuName, int feeder)
{
    menuDef_t* menu = menu_helper_getOpenMenu(menuName);
    for (int i = 0; menu && i < menu->itemCount; i++) {
        if (menu->items[i]->special == (float)feeder && menu->items[i]->listBoxData)
            return menu->items[i];
    }
    return NULL;
}

/** How many rows fit into the list. */
int menu_helper_getVisibleRows(const itemDef_t* list)
{
    const listBoxDef_t* listBox = (const listBoxDef_t*)list->listBoxData;
    return listBox->elementHeight > 0.0f ? (int)(list->window.rect.h / listBox->elementHeight) : 1;
}

/** Selects the row in the list; the list is scrolled to it. */
void menu_helper_selectRow(itemDef_t* list, int row, int rowCount)
{
    listBoxDef_t* listBox = (listBoxDef_t*)list->listBoxData;
    int visible = menu_helper_getVisibleRows(list);
    list->cursorPos = row;
    listBox->cursorPos = row;
    if (row < listBox->startPos)
        listBox->startPos = row;
    else if (row >= listBox->startPos + visible)
        listBox->startPos = row - visible + 1;
    listBox->startPos = std::max(std::min(listBox->startPos, rowCount - visible), 0);
}

/**
 * Tells the list which row is under the cursor. The cursorPos of the list box is not the selected row (that is the one of
 * the item): the engine sets it when the mouse moves, and a click selects it. It has to be set also when the rows move
 * under a standing cursor, else a click selects the row that was there before.
 */
void menu_helper_updateHoveredRow(itemDef_t* list, int rowCount)
{
    listBoxDef_t* listBox = (listBoxDef_t*)list->listBoxData;
    if (!menu_helper_isCursorOver(list) || listBox->elementHeight <= 0.0f)
        return;
    int row = listBox->startPos + (int)(((float)ui_displayContext->cursory - list->window.rect.y) / listBox->elementHeight);
    if (row < rowCount)
        listBox->cursorPos = row;
}

/** Scrolls the list so the row is the first shown one, the selected row stays. */
void menu_helper_scrollTo(itemDef_t* list, int startPos, int rowCount)
{
    listBoxDef_t* listBox = (listBoxDef_t*)list->listBoxData;
    listBox->startPos = std::max(std::min(startPos, rowCount - menu_helper_getVisibleRows(list)), 0);
    menu_helper_updateHoveredRow(list, rowCount);
}

/**
 * The rows of the list were made again, each is a value (a key, an index): the selected value stays selected, or the one in
 * its row is. list: NULL if the menu is not open. Returns the selected value, -1 without rows.
 */
int menu_helper_keepSelected(itemDef_t* list, const std::vector<int>& oldRows, const std::vector<int>& rows, int selected)
{
    int count = (int)rows.size();
    int row = (int)(std::find(rows.begin(), rows.end(), selected) - rows.begin());
    if (row == count) {
        size_t oldRow = std::find(oldRows.begin(), oldRows.end(), selected) - oldRows.begin();
        row = oldRow < oldRows.size() ? std::max(std::min((int)oldRow, count - 1), 0) : 0;
    }
    if (list) {
        menu_helper_selectRow(list, row, count);
        menu_helper_updateHoveredRow(list, count);
    }
    return row < count ? rows[row] : -1;
}

/**
 * The keys that move in a list, wherever the cursor is, true = used. The wheel scrolls the rows and the selected one stays
 * selected (the engine moves the selection with the wheel).
 */
bool menu_helper_handleListKey(itemDef_t* list, int key, int rowCount)
{
    listBoxDef_t* listBox = (listBoxDef_t*)list->listBoxData;
    switch (key) {
        case K_UPARROW:
        case K_DOWNARROW:
        case K_PGUP:
        case K_PGDN:
        case K_HOME:
        case K_END:
            if (rowCount > 0) {
                listBox->cursorPos = list->cursorPos; // a page is counted from it: from the selected row
                Item_ListBox_HandleKey(list, ui_displayContext, key, 1);
                menu_helper_updateHoveredRow(list, rowCount);
            }
            return true;
        case K_MWHEELUP:
        case K_MWHEELDOWN:
            menu_helper_scrollTo(list, listBox->startPos + (key == K_MWHEELUP ? -MENU_WHEEL_ROWS : MENU_WHEEL_ROWS), rowCount);
            return true;
    }
    return false;
}

/** Cuts the text to the width (units of the menu), a text that is longer ends with "...". */
static void menu_helper_fitText(std::string& text, float width, fontHandle_t* font, float scale)
{
    if (UI_TextWidth(text.c_str(), 0, font, scale) <= width)
        return;

    // Places where the text can be cut: behind a character, not inside of a text code or a UTF-8 character
    int cuts[MENU_TEXT_MAX];
    int count = 0;
    for (const char* p = text.c_str(); *p && count < MENU_TEXT_MAX; ) {
        int codeLen = shared_getTextCodeLength(p);
        if (codeLen) {
            p += codeLen;
            continue;
        }
        p += charset_isUtf8() ? charset_getUtf8Length(p) : 1;
        if (p[-1] != ' ') // no space before the "..."
            cuts[count++] = (int)(p - text.c_str());
    }

    // The longest one that fits
    int low = 0, high = count;
    while (low < high) {
        int mid = (low + high) / 2;
        if (UI_TextWidth((text.substr(0, cuts[mid]) + "...").c_str(), 0, font, scale) <= width)
            low = mid + 1;
        else
            high = mid;
    }
    text = text.substr(0, low > 0 ? cuts[low - 1] : 0) + "...";
}

/** Cuts the text to the width of the column of the list. */
void menu_helper_fitColumn(std::string& text, const itemDef_t* list, int column)
{
    const listBoxDef_t* listBox = (const listBoxDef_t*)list->listBoxData;
    // The text starts 5 units behind the left side of the column (Item_ListBox_Paint)
    menu_helper_fitText(text, (float)listBox->columnInfo[column].width - 5.0f, UI_GetFontHandle(list->textFont, list->textScale), list->textScale);
}

/** Starts the editing of the edit field of the open menu (itemName: of the one with the name), the cursor is at the end of its text. */
void menu_helper_editField(const char* menuName, const char* itemName)
{
    menuDef_t* menu = menu_helper_getOpenMenu(menuName);
    for (int i = 0; menu && i < menu->itemCount; i++) {
        const char* name = menu->items[i]->window.name;
        if (menu->items[i]->type == ITEM_TYPE_EDITFIELD && (!itemName || (name && strcmp(name, itemName) == 0))) {
            g_editItem = menu->items[i];
            g_editItem->cursorPos = (int)strlen(Dvar_GetString(g_editItem->dvar)); // a key before the first drawing
            g_editingField = 1;
            return;
        }
    }
}

/** Ends the editing of the edit field, its text stays. */
void menu_helper_endEdit()
{
    g_editingField = 0;
    g_editItem = NULL;
}

/** Pressed key of a popup with an edit field, true = Enter: the text is to be used. On a button Enter runs its action. */
bool menu_helper_handleEditKey(const menuDef_t* menu, int key)
{
    if (key == K_ESCAPE) // the game would only end the editing
        g_editingField = 0;
    return (key == K_ENTER || key == K_KP_ENTER) && (g_editingField || !menu_helper_isButtonFocused(menu));
}

/**
 * Pressed key of the popups with a question or a message, true = used: Enter runs the command of the question or closes the
 * message, wherever the cursor is. On a button it runs its action.
 */
bool menu_helper_handlePopupKey(const menuDef_t* menu, int key, const char* confirmName, const char* confirmCommand, const char* messageName)
{
    bool isConfirm = _stricmp(menu->window.name, confirmName) == 0;
    if (!isConfirm && _stricmp(menu->window.name, messageName) != 0)
        return false;
    if ((key != K_ENTER && key != K_KP_ENTER) || menu_helper_isButtonFocused(menu))
        return false;
    if (isConfirm)
        Cbuf_AddText(confirmCommand);
    else
        menu_helper_runScript(messageName, (std::string("close ") + messageName).c_str());
    return true;
}

/** Draws the text from x, y (its baseline), cut to the width. isLiteral: "^1" in the text (a file name) are its letters. */
void menu_helper_drawText(const ownerDraw_t& draw, const std::string& text, float x, float y, float width, const float* color, bool isLiteral, bool centered)
{
    fontHandle_t* font = UI_GetFontHandle(draw.item->textFont, draw.scale);
    std::string fitted = text;
    text_setLiteral(isLiteral);
    menu_helper_fitText(fitted, width, font, draw.scale);
    if (centered)
        x += (width - (float)UI_TextWidth(fitted.c_str(), INT_MAX, font, draw.scale)) / 2.0f;
    vec4_t textColor = { color[0], color[1], color[2], color[3] };
    UI_DrawText(fitted.c_str(), INT_MAX, font, x, y, (horizontalAlign_e)draw.horzAlign, (verticalAlign_e)draw.vertAlign, draw.scale, textColor,
        (textStyle_e)draw.textStyle);
    text_setLiteral(false);
}

/** Draws the text of a popup, broken into lines, with the name (of a file, a key) under it. */
void menu_helper_drawPopupText(const ownerDraw_t& draw, const std::string& text, const std::string& name)
{
    fontHandle_t* font = UI_GetFontHandle(draw.item->textFont, draw.scale);
    float lineHeight = (float)UI_TextHeight(font, draw.scale) + 4.0f;
    float y = draw.y + lineHeight;

    std::string line;
    for (size_t pos = 0; pos < text.size(); ) {
        size_t end = std::min(text.find(' ', pos), text.size());
        std::string word = text.substr(pos, end - pos);
        if (!line.empty() && UI_TextWidth((line + " " + word).c_str(), INT_MAX, font, draw.scale) > draw.w) {
            menu_helper_drawText(draw, line, draw.x, y, draw.w, draw.color, false, true);
            y += lineHeight;
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
        pos = end + 1;
    }
    menu_helper_drawText(draw, line, draw.x, y, draw.w, draw.color, false, true);

    static const float nameColor[4] = { 0.98f, 0.827f, 0.58f, 1.0f }; // GLOBAL_FOCUSED_COLOR
    menu_helper_drawText(draw, name, draw.x, y + lineHeight * 1.3f, draw.w, nameColor, true, true);
}
