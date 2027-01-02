/*
 * The value next to a slider of the options (an ITEM_TYPE_DECIMALFIELD with the name options_slider_value) can be typed.
 *
 * A click or ENTER on it edits its number as a text, everything selected. The text is the same as the drawn one, also rounded
 * (0.89 of 0.888889). Enter, Tab, the up / down arrow or a click elsewhere sets the cvar (menu_dvar_setTypedValue) if the text
 * was changed, ESC leaves it as it was.
 *
 * Vanilla edits such a field too, but sets the cvar after every key ("0." on the way to "0.54" is refused or used) and does
 * not know the names of menu_dvar.cpp. So while it is edited, the item is an edit field (ITEM_TYPE_EDITFIELD) of the text cvar
 * ui_sliderValue: the selection, the clipboard and the context menu of editfield.cpp work with it like with any other one.
 *
 * The value is drawn with 2 decimals like in vanilla, with up to 4 if it has them exactly (0.545, not the one of a dragged
 * slider like 0.505208).
 */

#include "editfield_number.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>

#include "shared.h"
#include "menu_dvar.h"
#include "menu_helper.h"
#include "../shared/cod2_dvars.h"

#define EDITFIELD_NUMBER_ITEM       "options_slider_value"  // name of the items (OPTIONS_SLIDER_EX in cod2x_options.h)
#define EDITFIELD_NUMBER_MAX_CHARS  10

static const char editfield_number_dvar[] = "ui_sliderValue";   // the text while it is edited

// The edited value and what its item had before
static struct {
    itemDef_t* item;            // NULL = none
    const char* dvar;
    int32_t type;
    int32_t maxChars;
    int32_t maxPaintChars;
    std::string text;           // the text at the start
} editfield_number_edited;


/** True for the value of a slider that is not edited. */
bool editfield_number_isItem(const itemDef_t* item)
{
    return item->type == ITEM_TYPE_DECIMALFIELD && item->dvar && item->window.name && strcmp(item->window.name, EDITFIELD_NUMBER_ITEM) == 0;
}

/** True for the value of a slider that is edited now. */
bool editfield_number_isEdited(const itemDef_t* item)
{
    return item && item == editfield_number_edited.item;
}

/** The game started to edit the item: the value of a slider becomes an edit field with its number. False for other items. */
bool editfield_number_begin(itemDef_t* item)
{
    if (!editfield_number_isItem(item))
        return false;
    editFieldDef_t* editDef = Item_GetEditFieldDef(item);
    if (!editDef)
        return false;

    // The number as it is drawn: with 2 decimals by the game, or with more
    std::string number = editfield_number_getText(item);
    if (number.empty()) {
        char text[64];
        snprintf(text, sizeof(text), "%.2f", strtof(menu_dvar_getValueStringSafe(item->dvar), NULL));
        number = text;
    }
    Dvar_SetFromStringByName(editfield_number_dvar, number.c_str());
    editfield_number_edited.item = item;
    editfield_number_edited.dvar = item->dvar;
    editfield_number_edited.type = item->type;
    editfield_number_edited.maxChars = editDef->maxChars;
    editfield_number_edited.maxPaintChars = editDef->maxPaintChars;
    editfield_number_edited.text = Dvar_GetString(editfield_number_dvar);

    item->type = ITEM_TYPE_EDITFIELD;
    item->dvar = editfield_number_dvar;
    editDef->maxChars = EDITFIELD_NUMBER_MAX_CHARS;
    editDef->maxPaintChars = 0;
    return true;
}

/** The editing ends: the item is as before, with apply the typed number is set into its cvar. */
void editfield_number_end(bool apply)
{
    itemDef_t* item = editfield_number_edited.item;
    editfield_number_edited.item = NULL;

    // The menus were loaded again meanwhile: another item can be there
    if (!item || item->dvar != editfield_number_dvar)
        return;
    item->type = editfield_number_edited.type;
    item->dvar = editfield_number_edited.dvar;
    item->cursorPos = 0;
    editFieldDef_t* editDef = Item_GetEditFieldDef(item);
    if (editDef) {
        editDef->maxChars = editfield_number_edited.maxChars;
        editDef->maxPaintChars = editfield_number_edited.maxPaintChars;
        editDef->paintOffset = 0;
    }

    // Not changed: the cvar keeps all its decimals, the text is rounded
    std::string text = Dvar_GetString(editfield_number_dvar);
    if (!apply || text == editfield_number_edited.text)
        return;
    char* end;
    float value = strtof(text.c_str(), &end);
    if (end != text.c_str() && !*end)       // not "", "-" or "."
        menu_dvar_setTypedValue(item->dvar, value);
}

/** Ends the editing, with the typed number set, when the game does not edit the item any more. */
void editfield_number_checkEnd()
{
    if (editfield_number_edited.item && (!g_editingField || g_editItem != editfield_number_edited.item))
        editfield_number_end(true);
}

/**
 * A mouse button was pressed, before the game handles it: a click out of the edited value sets it first, it can be on the
 * slider or the reset button of the same cvar. The item under the cursor gets the focus back (the mouse does not change it
 * during the editing).
 */
void editfield_number_handleClick()
{
    itemDef_t* item = editfield_number_edited.item;
    if (!item || !g_editingField || g_editItem != item || menu_helper_isCursorOver(item))
        return;
    editfield_number_end(true);
    menu_helper_endEdit();
    Display_MouseMove(ui_displayContext, NULL, ui_displayContext->cursorx, ui_displayContext->cursory);
}

/** True if the text is a number or the start of one: "-12.5", "-" and ".", not "1-2" or "1.2.5". */
bool editfield_number_isValid(const std::string& text)
{
    size_t digits = text[0] == '-' ? 1 : 0;
    return text.find_first_not_of("0123456789.", digits) == std::string::npos && std::count(text.begin(), text.end(), '.') <= 1;
}

/**
 * The value with 3 or 4 decimals if it has them exactly, "" = drawn by the game with 2. A slider sets numbers with 6 digits,
 * so less decimals count for a bigger number (123.456 is the place of the thumb, not a typed number).
 */
std::string editfield_number_getText(const itemDef_t* item)
{
    float value = strtof(menu_dvar_getValueStringSafe(item->dvar), NULL);
    float size = fabsf(value);
    int maxDecimals = size < 10.0f ? 4 : size < 100.0f ? 3 : 2;
    for (int decimals = 2; decimals <= maxDecimals; decimals++) {
        char text[64];
        snprintf(text, sizeof(text), "%.*f", decimals, value);
        if (fabsf(strtof(text, NULL) - value) <= 1e-6f * std::max(1.0f, size))
            return decimals > 2 ? text : "";
    }
    return "";
}


/** Called only once on game start after common initialization. Used to initialize variables, cvars, etc. */
void editfield_number_init()
{
    Dvar_RegisterString(editfield_number_dvar, "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
}

/** Called before the DLL is unloaded (hot reload): the item of an edited value is put back. */
void editfield_number_unload()
{
    if (!editfield_number_edited.item)
        return;
    editfield_number_end(false);
    menu_helper_endEdit();
}
