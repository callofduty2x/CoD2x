/*
 * Custom binds in the Options menu (Controls - Custom, ui_mp/cod2x_options_binds.menu of iw_CoD2x_02): keys with a chat
 * message or any console command, which the game has only in the console (bind) and in config_mp.cfg.
 *
 * List
 * Every bound key whose command has no row in the other sections of Controls (custom_binds_getRowText): one row a key. The
 * keys the menu can not change are left out: Escape and the two keys of the console. The rows are the list box with the
 * feeder FEEDER_CUSTOM_BINDS, its hooks are in demo_browser.cpp (count) and server_browser.cpp (texts).
 *
 * Binds
 * There is no own storage: the binds are the ones of the engine (playerKeys), which saves them into the config. The popup
 * edits them as a type and a text (custom_binds_text.cpp). Toggle and Set have two edit fields, the cvar and the value.
 *
 * The rows of the other sections (ITEM_TYPE_BIND) keep their keys in a table (menu_binds.cpp) and write all of it back when
 * one of them changes, so it is updated after each change here (Controls_GetConfig). They take a key without asking: when it
 * had a custom bind, a message shows which one was replaced.
 *
 * Commands
 * The buttons run "custom_binds <action>". A server can run commands on the client too, so they work only while the menu
 * is open, and the ones of a popup only while the popup is open.
 */

#include "custom_binds.h"
#include "custom_binds_internal.h"

#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>

#include "shared.h"
#include "cgame.h"
#include "drawing.h"
#include "menu_binds.h"
#include "menu_helper.h"
#include "menu_list.h"
#include "ownerdraw.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_menu.h"

#define BINDS_MENU_PREFIX       "options_controls_"     // names of the sections of Controls
#define BINDS_MENU              "options_controls_custom"
#define BINDS_MENU_EDIT         "cod2x_binds_edit"
#define BINDS_MENU_CONFIRM      "cod2x_binds_confirm"
#define BINDS_MENU_MESSAGE      "cod2x_binds_message"
#define BINDS_ITEM_KEY          "binds_key"             // the button with the key in the popup
#define BINDS_ITEM_TEXT         "binds_text"            // the edit fields of the popup
#define BINDS_ITEM_CVAR         "binds_cvar"
#define BINDS_ITEM_VALUE        "binds_value"

#define BINDS_EDIT_ROW_HEIGHT   24.0f   // from the first edit field of the popup to the second one
#define KEY_NONE                -1

enum bindColumn_e {
    BIND_COLUMN_KEY,
    BIND_COLUMN_TYPE,
    BIND_COLUMN_TEXT,
    BIND_COLUMN_COUNT
};

static dvar_t* ui_customBindKey;            // the key button: name of the key, or that it waits for one
static dvar_t* ui_customBindCapture;        // 1 while the key button waits for a key, it is lit then
static dvar_t* ui_customBindTitle;          // title of the popup: Add or Edit
static dvar_t* ui_customBindType;           // bindType_e, its button is lit
static dvar_t* ui_customBindText;           // the edit fields
static dvar_t* ui_customBindCvar;
static dvar_t* ui_customBindValue;

static std::vector<int> custom_binds_rows;  // the keys of the list
static int custom_binds_selectedKey = KEY_NONE;

// The popup Edit
static int custom_binds_editedKey = KEY_NONE;   // the key the bind had, KEY_NONE for a new bind
static int custom_binds_newKey = KEY_NONE;
static bool custom_binds_isCapturing = false;   // the next key is the new one
static int custom_binds_heldKey = KEY_NONE;     // the new key until it is released, its characters are not typed into the text
static const char* custom_binds_error = NULL;   // reference of what is wrong, shown until the bind is changed

// A row of the other sections got this key, which had this custom bind
static int custom_binds_takenKey = KEY_NONE;
static std::string custom_binds_takenBinding;

// Popups
static std::string custom_binds_popupText;
static std::string custom_binds_popupName;


// ======================================================================================================
// Binds
// ======================================================================================================

/** The command of the key, "" for none. */
static const char* custom_binds_getBinding(int key)
{
    const char* binding = key >= 0 && key < KEY_COUNT ? playerKeys[key].binding : NULL;
    return binding ? binding : "";
}

/** Binds the key to the command, "" removes the bind. */
static void custom_binds_setBinding(int key, const char* binding)
{
    Key_SetBinding(key, binding);
    Controls_GetConfig();
}

/** True for a section of Controls. */
static bool custom_binds_isSection(const menuDef_t* menu)
{
    return menu->window.name && _strnicmp(menu->window.name, BINDS_MENU_PREFIX, strlen(BINDS_MENU_PREFIX)) == 0;
}

/** The text in front of the key of the command in the sections of Controls ("Forward"), NULL if it has no row there. */
static const char* custom_binds_getRowText(const char* command)
{
    displayContextDef_t* dc = ui_displayContext;
    for (int i = 0; dc && i < dc->menuCount; i++) {
        const menuDef_t* menu = menu_list_getMenu(dc, i);
        if (!menu || !custom_binds_isSection(menu))
            continue;
        for (int j = 1; j < menu->itemCount; j++) {
            const itemDef_t* item = menu->items[j];
            if (item->type != ITEM_TYPE_BIND || !item->dvar || _stricmp(item->dvar, command) != 0)
                continue;
            // OPTIONS_BIND: the label is the item before the key
            const char* text = menu->items[j - 1]->text;
            if (!text)
                return command;
            return text[0] == '@' ? UI_SafeTranslateString(text + 1) : text;
        }
    }
    return NULL;
}

/** True for a key that is not bound here: Escape opens the menu, the two others the console, whatever they are bound to. */
static bool custom_binds_isReservedKey(int key)
{
    return key == K_ESCAPE || key == '`' || key == '~';
}

/** True if the command of the key belongs into the list. */
static bool custom_binds_isCustom(int key)
{
    const char* binding = custom_binds_getBinding(key);
    return binding[0] && !custom_binds_isReservedKey(key) && !custom_binds_getRowText(binding);
}

/** Name of the key in the language of the game. */
static std::string custom_binds_getKeyText(int key)
{
    std::string name = Key_KeynumToString(key, 1);
    const char* translated = name.size() > 1 ? SEH_StringEd_GetString(name.c_str()) : NULL;
    return translated ? translated : name;
}


// ======================================================================================================
// Menu
// ======================================================================================================

static itemDef_t* custom_binds_getList()
{
    return menu_helper_getList(BINDS_MENU, FEEDER_CUSTOM_BINDS);
}

/** The keys that belong into the list. */
static std::vector<int> custom_binds_findKeys()
{
    std::vector<int> keys;
    for (int key = 0; key < KEY_COUNT; key++) {
        if (custom_binds_isCustom(key))
            keys.push_back(key);
    }
    return keys;
}

/** Makes the rows of the list, the selected key stays selected (or the one in its row). */
static void custom_binds_updateRows()
{
    std::vector<int> oldRows;
    oldRows.swap(custom_binds_rows);
    custom_binds_rows = custom_binds_findKeys();
    custom_binds_selectedKey = menu_helper_keepSelected(custom_binds_getList(), oldRows, custom_binds_rows, custom_binds_selectedKey);
}

int custom_binds_getRowCount()
{
    return (int)custom_binds_rows.size();
}

/** Name of the type in the language of the game. */
static const char* custom_binds_getTypeText(int type)
{
    const char* name = custom_binds_types[type].name;
    return custom_binds_types[type].isReference ? UI_SafeTranslateString(name) : name;
}

// Text of a column of the list, called by UI_FeederItemText
const char* custom_binds_itemText(const itemDef_t* item, int column, int index)
{
    static std::string text; // drawn after the return
    text_setLiteral(false);
    const listBoxDef_t* listBox = item ? (const listBoxDef_t*)item->listBoxData : NULL;
    if (!listBox || column < 0 || column >= BIND_COLUMN_COUNT || column >= listBox->numColumns || index < 0 || index >= (int)custom_binds_rows.size())
        return NULL;

    int key = custom_binds_rows[index];
    customBind_t bind = custom_binds_parse(custom_binds_getBinding(key));
    text = column == BIND_COLUMN_KEY ? custom_binds_getKeyText(key) :
        column == BIND_COLUMN_TYPE ? custom_binds_getTypeText(bind.type) : custom_binds_getText(bind);
    // A message in its colors, a command as it is written. Until the next text or the end of the list (server_browser.cpp)
    text_setLiteral(column == BIND_COLUMN_TEXT && (bind.type == BIND_TYPE_COMMAND || custom_binds_isCvarType(bind.type)));
    menu_helper_fitColumn(text, item, column);
    return text.c_str();
}

/** Opens a popup over the open menu: a question (BINDS_MENU_CONFIRM) or a message about the bind of the key. */
static void custom_binds_showPopup(const char* menuName, const char* popup, const char* reference, int key, const std::string& binding)
{
    customBind_t bind = custom_binds_parse(binding);
    custom_binds_popupText = UI_SafeTranslateString(reference);
    custom_binds_popupName = custom_binds_getKeyText(key) + " - " + (custom_binds_isCvarType(bind.type) ? custom_binds_make(bind) : bind.text);
    menu_helper_runScript(menuName, (std::string("open ") + popup).c_str());
}

/** Shows the key on its button in the popup. */
static void custom_binds_updateKeyButton()
{
    Dvar_SetInt(ui_customBindCapture, custom_binds_isCapturing ? 1 : 0);
    std::string text = custom_binds_isCapturing ? UI_SafeTranslateString("COD2X_BINDS_PRESS_KEY") :
        custom_binds_newKey == KEY_NONE ? UI_SafeTranslateString("KEY_UNBOUND") : custom_binds_getKeyText(custom_binds_newKey);
    Dvar_SetString(ui_customBindKey, text.c_str());
}

/** The next pressed key is the new one of the bind. */
static void custom_binds_startCapture()
{
    menu_helper_endEdit();
    custom_binds_error = NULL;
    custom_binds_isCapturing = true;
    custom_binds_updateKeyButton();
}

static void custom_binds_endCapture()
{
    custom_binds_isCapturing = false;
    custom_binds_updateKeyButton();
}

/** Starts the editing of the field of the type; of Toggle and Set: of the cvar, or of the value when the cvar is written. */
static void custom_binds_editField()
{
    const char* name = !custom_binds_isCvarType(ui_customBindType->value.integer) ? BINDS_ITEM_TEXT :
        custom_binds_isCvarName(custom_binds_trim(ui_customBindCvar->value.string)) ? BINDS_ITEM_VALUE : BINDS_ITEM_CVAR;
    menu_helper_editField(BINDS_MENU_EDIT, name);
}

/** Tab and the arrows up and down: the other field of Toggle and Set. */
static void custom_binds_editNextField()
{
    if (!custom_binds_isCvarType(ui_customBindType->value.integer))
        return;
    bool isCvarEdited = g_editingField && g_editItem && g_editItem->window.name && strcmp(g_editItem->window.name, BINDS_ITEM_CVAR) == 0;
    menu_helper_editField(BINDS_MENU_EDIT, isCvarEdited ? BINDS_ITEM_VALUE : BINDS_ITEM_CVAR);
}

/** Opens the popup for the bind of the key, KEY_NONE = a new bind. */
static void custom_binds_openEdit(int key)
{
    customBind_t bind;
    if (key != KEY_NONE)
        bind = custom_binds_parse(custom_binds_getBinding(key));
    if (bind.text.size() > BINDS_TEXT_MAX) {
        custom_binds_showPopup(BINDS_MENU, BINDS_MENU_MESSAGE, "COD2X_BINDS_ERROR_LONG", key, custom_binds_getBinding(key));
        return;
    }
    custom_binds_editedKey = key;
    custom_binds_newKey = key;
    custom_binds_heldKey = KEY_NONE;
    custom_binds_error = NULL;
    Dvar_SetString(ui_customBindTitle, UI_SafeTranslateString(key == KEY_NONE ? "COD2X_BINDS_ADD" : "COD2X_BINDS_EDIT"));
    Dvar_SetInt(ui_customBindType, bind.type);
    bool isCvarType = custom_binds_isCvarType(bind.type);
    Dvar_SetString(ui_customBindText, isCvarType ? "" : bind.text.c_str());
    Dvar_SetString(ui_customBindCvar, bind.cvar.c_str());
    Dvar_SetString(ui_customBindValue, isCvarType ? bind.text.c_str() : "");
    menu_helper_runScript(BINDS_MENU, "open " BINDS_MENU_EDIT);

    if (key == KEY_NONE) {
        custom_binds_startCapture();
    } else {
        custom_binds_endCapture();
        custom_binds_editField();
    }
}

/** Sets the type of the bind in the popup. The click ended the editing of the text, it goes on. */
static void custom_binds_setType(int type)
{
    if (type < 0 || type >= BIND_TYPE_COUNT)
        return;
    custom_binds_error = NULL;
    Dvar_SetInt(ui_customBindType, type);
    custom_binds_editField();
}

/** Sets the bind of the popup and closes it, or shows what is wrong. */
static void custom_binds_applyEdit()
{
    if (custom_binds_newKey == KEY_NONE) { // the key button is lit and asks for it
        custom_binds_startCapture();
        return;
    }
    customBind_t bind;
    bind.type = ui_customBindType->value.integer;
    bind.text = custom_binds_trim(custom_binds_isCvarType(bind.type) ? ui_customBindValue->value.string : ui_customBindText->value.string);
    if (custom_binds_isCvarType(bind.type))
        bind.cvar = custom_binds_trim(ui_customBindCvar->value.string);
    custom_binds_error = custom_binds_findError(bind);
    if (custom_binds_error) {
        custom_binds_editField(); // a click on OK ended the editing of the text
        return;
    }

    menu_helper_endEdit();
    menu_helper_runScript(BINDS_MENU_EDIT, "close " BINDS_MENU_EDIT);

    if (custom_binds_editedKey != KEY_NONE && custom_binds_editedKey != custom_binds_newKey)
        custom_binds_setBinding(custom_binds_editedKey, "");
    custom_binds_setBinding(custom_binds_newKey, custom_binds_make(bind).c_str());
    custom_binds_selectedKey = custom_binds_newKey;
    custom_binds_updateRows();
}

/**
 * ownerdraw 411: under the first field of the popup. The first line is the preview of a message; Toggle and Set have their
 * second field there, their line with the value of the cvar is below it. Then what is wrong, or what the key is used for
 * now, or how the type works.
 */
void custom_binds_drawInfo(const ownerDraw_t& draw)
{
    static const float warningColor[4] = { 1.0f, 0.75f, 0.0f, 1.0f };
    static const float hintColor[4] = { 0.7f, 0.7f, 0.7f, 1.0f };
    float lineHeight = (float)UI_TextHeight(UI_GetFontHandle(draw.item->textFont, draw.scale), draw.scale) + 4.0f;
    float y = draw.y + lineHeight;

    int type = ui_customBindType->value.integer;
    if (custom_binds_isCvarType(type)) {
        y += BINDS_EDIT_ROW_HEIGHT;
        std::string cvar = custom_binds_trim(ui_customBindCvar->value.string);
        dvar_t* dvar = custom_binds_isCvarName(cvar) ? Dvar_GetDvarByName(cvar.c_str()) : NULL;
        if (dvar)
            menu_helper_drawText(draw, std::string(UI_SafeTranslateString("COD2X_BINDS_CURRENT_VALUE")) + " " + Dvar_ValueToString(dvar, dvar->value),
                draw.x, y, draw.w, draw.color, true, false);
        else if (!cvar.empty())
            menu_helper_drawText(draw, UI_SafeTranslateString("COD2X_BINDS_NO_CVAR"), draw.x, y, draw.w, warningColor, false, false);
    } else if (type != BIND_TYPE_COMMAND) {
        std::string text = ui_customBindText->value.string;
        menu_helper_drawText(draw, type == BIND_TYPE_ECHO ? cgame_getEchoText(text.c_str()) : text, draw.x, y, draw.w, draw.color, false, false);
    }
    y += lineHeight * 1.2f;

    if (custom_binds_error) {
        menu_helper_drawText(draw, UI_SafeTranslateString(custom_binds_error), draw.x, y, draw.w, warningColor, false, false);
        return;
    }
    const char* binding = custom_binds_getBinding(custom_binds_newKey);
    if (!binding[0] || custom_binds_newKey == custom_binds_editedKey) {
        if (const char* hint = custom_binds_types[type].hint)
            menu_helper_drawText(draw, UI_SafeTranslateString(hint), draw.x, y, draw.w, hintColor, false, false);
        return;
    }
    menu_helper_drawText(draw, UI_SafeTranslateString("COD2X_BINDS_KEY_USED"), draw.x, y, draw.w, warningColor, false, false);
    const char* rowText = custom_binds_getRowText(binding);
    menu_helper_drawText(draw, rowText ? rowText : binding, draw.x, y + lineHeight, draw.w, warningColor, !rowText, false);
}

// ownerdraw 412: text of the questions and messages with the bind under it
void custom_binds_drawPopup(const ownerDraw_t& draw)
{
    menu_helper_drawPopupText(draw, custom_binds_popupText, custom_binds_popupName);
}


// ======================================================================================================
// Keys
// ======================================================================================================

/** True if the cursor is over the button with the key in the popup. */
static bool custom_binds_isCursorOnKeyButton(const menuDef_t* menu)
{
    for (int i = 0; i < menu->itemCount; i++) {
        const char* name = menu->items[i]->window.name;
        if (name && strcmp(name, BINDS_ITEM_KEY) == 0)
            return menu_helper_isCursorOver(menu->items[i]);
    }
    return false;
}

/** Key of the popup Edit. */
static bool custom_binds_handleEditKey(const menuDef_t* menu, int key, int down)
{
    bool isChar = (key & K_CHAR_FLAG) != 0;

    // The new key is still held: its characters and repeats are not for the text
    if (custom_binds_heldKey != KEY_NONE) {
        if (isChar)
            return true;
        if (key == custom_binds_heldKey) {
            if (!down)
                custom_binds_heldKey = KEY_NONE;
            return true;
        }
        if (down)
            custom_binds_heldKey = KEY_NONE;
    }

    if (custom_binds_isCapturing) {
        if (!down)
            return false;
        if (isChar)
            return true;
        // The mouse button is the new key only on the key button, elsewhere it is a click (Cancel)
        if (key == K_MOUSE1 && !custom_binds_isCursorOnKeyButton(menu)) {
            custom_binds_endCapture();
            return false;
        }
        if (!custom_binds_isReservedKey(key) && key < KEY_COUNT) {
            custom_binds_newKey = key;
            custom_binds_heldKey = key;
        }
        custom_binds_endCapture();
        if (key == custom_binds_newKey)
            custom_binds_editField();
        return true;
    }

    if (!down)
        return false;
    if (key != K_ENTER && key != K_KP_ENTER)
        custom_binds_error = NULL;
    if (key == K_TAB || key == K_UPARROW || key == K_DOWNARROW) { // the game would go to a hidden field too
        custom_binds_editNextField();
        return true;
    }
    if (!menu_helper_handleEditKey(menu, key))
        return false;
    custom_binds_applyEdit();
    return true;
}

// Key of the open menu: the list gets the keys wherever the cursor is
bool custom_binds_handleKey(menuDef_t* menu, int key, int down)
{
    if (!menu || !menu->window.name)
        return false;
    const char* name = menu->window.name;
    if (_stricmp(name, BINDS_MENU_EDIT) == 0)
        return custom_binds_handleEditKey(menu, key, down);
    if (!down || (key & K_CHAR_FLAG))
        return false;

    // A row (also of a mod) gets a new key now, see custom_binds_frame. The game writes back the keys of all rows, so they are
    // read again: they could be changed in the console.
    if (g_waitingForKey) {
        Controls_GetConfig();
        if (custom_binds_isSection(menu) && custom_binds_isCustom(key)) {
            custom_binds_takenKey = key;
            custom_binds_takenBinding = custom_binds_getBinding(key);
        }
        return false;
    }

    if (menu_helper_handlePopupKey(menu, key, BINDS_MENU_CONFIRM, "custom_binds yes\n", BINDS_MENU_MESSAGE))
        return true;

    itemDef_t* list = _stricmp(name, BINDS_MENU) == 0 ? custom_binds_getList() : NULL;
    if (!list)
        return false;
    if (menu_helper_handleListKey(list, key, (int)custom_binds_rows.size()))
        return true;
    switch (key) {
        case K_DEL:
            Cbuf_AddText("custom_binds delete\n");
            return true;
        case K_ENTER:
        case K_KP_ENTER:
            if (menu_helper_isButtonFocused(menu))
                return false;
            Cbuf_AddText("custom_binds edit\n");
            return true;
    }
    return false;
}


// ======================================================================================================
// Module
// ======================================================================================================

/** custom_binds <action>: the buttons of the menu. */
static void custom_binds_command()
{
    std::string action = Cmd_Argv(1);

    if (!menu_helper_getOpenMenu(BINDS_MENU)) {
        Com_Printf("custom_binds: used by the menu Options - Controls - Custom\n");
        return;
    }
    bool isEditOpen = menu_helper_getOpenMenu(BINDS_MENU_EDIT) != NULL;
    if (action == "add") {
        custom_binds_openEdit(KEY_NONE);
    } else if (action == "edit") {
        if (custom_binds_selectedKey != KEY_NONE)
            custom_binds_openEdit(custom_binds_selectedKey);
    } else if (action == "capture") {
        if (isEditOpen)
            custom_binds_startCapture();
    } else if (action == "type") {
        if (isEditOpen)
            custom_binds_setType(atoi(Cmd_Argv(2)));
    } else if (action == "ok") {
        if (isEditOpen)
            custom_binds_applyEdit();
    } else if (action == "delete") {
        int key = custom_binds_selectedKey;
        if (key != KEY_NONE)
            custom_binds_showPopup(BINDS_MENU, BINDS_MENU_CONFIRM, "COD2X_BINDS_CONFIRM_DELETE", key, custom_binds_getBinding(key));
    } else if (action == "yes") {
        if (!menu_helper_getOpenMenu(BINDS_MENU_CONFIRM))
            return;
        menu_helper_runScript(BINDS_MENU_CONFIRM, "close " BINDS_MENU_CONFIRM);
        if (custom_binds_selectedKey != KEY_NONE)
            custom_binds_setBinding(custom_binds_selectedKey, "");
        custom_binds_updateRows();
    }
}

/** Called every frame on frame start. */
void custom_binds_frame()
{
    // A row of the other sections got a key with a custom bind
    if (custom_binds_takenKey != KEY_NONE && !g_waitingForKey) {
        int key = custom_binds_takenKey;
        custom_binds_takenKey = KEY_NONE;
        menuDef_t* menu = ui_displayContext ? Menu_GetFocused(ui_displayContext) : NULL;
        if (menu && menu->window.name && custom_binds_takenBinding != custom_binds_getBinding(key))
            custom_binds_showPopup(menu->window.name, BINDS_MENU_MESSAGE, "COD2X_BINDS_REPLACED", key, custom_binds_takenBinding);
    }

    // The binds can be changed also in the console: the rows are checked in every frame the list is open. The list is changed
    // only with them, it keeps its scrolling and the row under the mouse.
    static itemDef_t* lastList = NULL;
    itemDef_t* list = custom_binds_getList();
    // Another row was selected by the mouse or a key
    if (list && list == lastList && list->cursorPos >= 0 && list->cursorPos < (int)custom_binds_rows.size())
        custom_binds_selectedKey = custom_binds_rows[list->cursorPos];
    if (list && (list != lastList || custom_binds_rows != custom_binds_findKeys()))
        custom_binds_updateRows();
    lastList = list;
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void custom_binds_init()
{
    ui_customBindKey = Dvar_RegisterString("ui_customBindKey", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_customBindCapture = Dvar_RegisterInt("ui_customBindCapture", 0, 0, 1, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_customBindTitle = Dvar_RegisterString("ui_customBindTitle", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_customBindType = Dvar_RegisterInt("ui_customBindType", BIND_TYPE_CHAT, 0, BIND_TYPE_COUNT - 1, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_customBindText = Dvar_RegisterString("ui_customBindText", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_customBindCvar = Dvar_RegisterString("ui_customBindCvar", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_customBindValue = Dvar_RegisterString("ui_customBindValue", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    Cmd_AddCommand("custom_binds", custom_binds_command);
}
