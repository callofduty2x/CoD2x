/*
 * Edit fields with whole UTF-8 characters.
 *
 * The edit fields of the engine (console, chat: field_t) and of the menus (Item_TextField_HandleKey) work with bytes:
 * backspace, delete and the arrows would split a UTF-8 character (the rest of it is then drawn as characters of the
 * code page). With the UTF-8 texts they work with whole characters, and a character is typed only if it fits whole.
 * Paste reads the Unicode text of the clipboard.
 *
 * Edit fields of the menus:
 *   - a selection like in a text box of Windows - vanilla had none: Shift + arrows / Home / End, the mouse dragged with the
 *     left button held (out of the field the text scrolls), Shift + click, a double click (the word), Ctrl+A (all); a typed
 *     character, Backspace, Delete and a paste replace the selected part
 *   - the clipboard - vanilla had none: cut (Ctrl+X, Shift+Delete), copy (Ctrl+C, Ctrl+Insert: the selected part, the
 *     whole value if nothing is selected), paste (Ctrl+V, Shift+Insert)
 *   - the right button opens a context menu (context_menu.cpp) with cut, copy, paste, delete and select all
 *   - always in insert mode (cursor "|"): vanilla switched to overstrike mode (cursor "_", the typed characters overwrite
 *     the text) at every click on the field, Insert does not switch it any more
 *   - a click puts the cursor at the clicked place, the keyboard (ENTER) at the end of the text - vanilla put it at the start
 *   - the keys of the numeric keypad with digits are ignored with NumLock or Alt held (an Alt code), they only type
 *   - held left / right arrow and Delete repeat like in the console - vanilla passed their repeats only to the console
 *   - the value is drawn as it is typed, its codes as characters ("^1Name" - the field edits the codes, not their look)
 *   - maxPaintChars -1 (vanilla: a count of characters, whatever their width is): as much of the value as fits into the
 *     field, with "..." on the side where the rest of it is ("...go go go everybody...")
 *   - the value next to a slider can be typed (editfield_number.cpp)
 */

#include "editfield.h"

#include <windows.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>

#include "shared.h"
#include "charset.h"
#include "context_menu.h"
#include "text.h"
#include "drawing.h"
#include "editfield_number.h"
#include "language.h"
#include "menu_disabled.h"
#include "menu_helper.h"
#include "ownerdraw.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_menu.h"

// Start of the UTF-8 character pos is in (pos itself if it is not inside one)
static int editfield_getCharStart(const char* text, int pos)
{
    for (int start = pos - 1; start >= 0 && start >= pos - 3; start--) {
        uint8_t b = (uint8_t)text[start];
        if (b < 0x80 || b >= 0xC0) // not a continuation byte: the lead byte (or ASCII)
            return charset_getUtf8Length(text + start) > pos - start ? start : pos;
    }
    return pos;
}

// Byte count of the character before pos (0 at the start)
static int editfield_getCharLengthBefore(const char* text, int pos)
{
    return pos > 0 ? pos - editfield_getCharStart(text, pos - 1) : 0;
}

// Byte count of the character at pos (0 at the end)
static int editfield_getCharLengthAt(const char* text, int pos)
{
    return text[pos] ? charset_getUtf8Length(text + pos) : 0;
}

// The cursor moved by an arrow into a character: to its start (left) or behind it (right)
static int editfield_snapCursor(const char* text, int cursor, bool right)
{
    int start = editfield_getCharStart(text, cursor);
    if (start == cursor || !right)
        return start;
    return start + charset_getUtf8Length(text + start);
}

// Bytes of a typed character the field had no room for: its continuation bytes are dropped too
static int editfield_dropBytes = 0;

// True if the typed byte ch is dropped: a character is typed only whole - its lead byte only if all its bytes fit
// (len bytes are in the text, maxLen at most), its continuation bytes only if its lead byte was typed
static bool editfield_dropTypedByte(int ch, int len, int maxLen)
{
    if (ch < 0x80 || ch > 0xFF) {
        editfield_dropBytes = 0;
        return false;
    }
    if (ch < 0xC0) { // continuation byte
        if (editfield_dropBytes > 0) {
            editfield_dropBytes--;
            return true;
        }
        return false;
    }
    int charLen = ch >= 0xF0 ? 4 : ch >= 0xE0 ? 3 : 2;
    editfield_dropBytes = len + charLen > maxLen ? charLen - 1 : 0;
    return editfield_dropBytes > 0;
}

// The first drawn byte at the start of a character
static void editfield_snapFieldScroll(field_t* edit)
{
    edit->scroll = editfield_getCharStart(edit->buffer, edit->scroll);
}

// True if the typed byte starts a character (ASCII or a lead byte, not a continuation byte)
static bool editfield_isCharStart(int ch)
{
    return ch < 0x80 || ch >= 0xC0;
}

// A typed byte ch (0x20 - 0xFF) for the text with the cursor: -1 if it is dropped (editfield_dropTypedByte), else the
// count of bytes of the character at the cursor it replaces - in overstrike mode the first byte of a character replaces
// the whole character at the cursor (the field then inserts its bytes)
static int editfield_typeByte(const char* text, int cursor, int ch, int maxLen)
{
    int len = (int)strlen(text);
    int replaced = key_overstrikeMode && editfield_isCharStart(ch) ? editfield_getCharLengthAt(text, cursor) : 0;
    return editfield_dropTypedByte(ch, len - replaced, maxLen) ? -1 : replaced;
}

// Called for the typed characters of the console and the chat (CL_CharEvent), 8 = backspace, 0x16 = ctrl-v (paste).
// 0040a1b0    void Field_CharEvent(void* edit @ eax, int32_t ch @ ebx)
static void Field_CharEvent(eax<field_t*> edit, ebx<int> ch)
{
    // CoD2x: UTF-8 texts - backspace deletes the whole character, a character is typed only whole and in overstrike
    // mode replaces the whole character at the cursor (its bytes are inserted)
    int count = 1;
    bool insert = false;
    if (charset_isUtf8()) {
        if (ch == 8)
            count = editfield_getCharLengthBefore(edit->buffer, edit->cursor);
        else if (ch >= 0x20 && ch <= 0xFF) {
            int replaced = editfield_typeByte(edit->buffer, edit->cursor, ch, FIELD_MAX_LEN);
            if (replaced < 0)
                return;
            if (replaced)
                memmove(edit->buffer + edit->cursor, edit->buffer + edit->cursor + replaced, strlen(edit->buffer + edit->cursor + replaced) + 1);
            insert = true;
        }
    }
    int overstrike = key_overstrikeMode;
    if (insert)
        key_overstrikeMode = 0;
    // CoD2x: End

    // Call the original function
    for (int i = 0; i < count; i++)
        call(0x0040a1b0, edit, ch);

    // CoD2x: UTF-8 texts
    key_overstrikeMode = overstrike;
    if (charset_isUtf8())
        editfield_snapFieldScroll(edit);
    // CoD2x: End
}

// Keys of the console and the chat field: arrows, delete, home, end, insert, paste (shift-insert)
// 00409ff0    void Field_KeyDownEvent(void* edit @ eax, int32_t key @ ebx)
static void Field_KeyDownEvent(eax<field_t*> edit, ebx<int> key)
{
    // CoD2x: UTF-8 texts - delete deletes the whole character
    int count = 1;
    if (charset_isUtf8() && key == K_DEL)
        count = editfield_getCharLengthAt(edit->buffer, edit->cursor);
    // CoD2x: End

    // Call the original function
    for (int i = 0; i < count; i++)
        call(0x00409ff0, edit, key);

    // CoD2x: UTF-8 texts - the arrows move over whole characters
    if (charset_isUtf8()) {
        if (key == K_LEFTARROW || key == K_RIGHTARROW)
            edit->cursor = editfield_snapCursor(edit->buffer, edit->cursor, key == K_RIGHTARROW);
        editfield_snapFieldScroll(edit);
    }
    // CoD2x: End
}

/**
 * Opens the clipboard. Another program holds it for a moment after its content changes (the clipboard history of
 * Windows, clipboard managers), so it is tried for up to 100 ms.
 */
static bool editfield_openClipboard(HWND owner)
{
    for (int i = 0; i < 10; i++) {
        if (OpenClipboard(owner))
            return true;
        Sleep(10);
    }
    return false;
}

/**
 * The first line of the Unicode text of the clipboard as the bytes the keyboard would type (UTF-8, else the nearest
 * characters of the code page of the texts), without control characters.
 */
static std::string editfield_readClipboard()
{
    std::string typed;
    if (!editfield_openClipboard(NULL))
        return typed;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* text = data ? (const wchar_t*)GlobalLock(data) : NULL;
    if (text) {
        for (const wchar_t* p = text; *p && *p != L'\n' && *p != L'\r' && *p != L'\b'; p++) {
            uint32_t c = *p;
            if (c < 0x20)
                continue; // control characters: 0x16 would paste again, 0x03 clears the field of the console
            if (c >= 0xD800 && c <= 0xDBFF && p[1] >= 0xDC00 && p[1] <= 0xDFFF) { // surrogate pair
                c = 0x10000 + ((c - 0xD800) << 10) + (p[1] - 0xDC00);
                p++;
            }
            char bytes[8];
            int len = charset_convertTypedUnicode(c, bytes, sizeof(bytes));
            if (len > 0)
                typed.append(bytes, len);
        }
        GlobalUnlock(data);
    }
    CloseClipboard();
    return typed;
}

/**
 * Puts a text of the game on the clipboard as Unicode text: its UTF-8 characters, a byte that is not UTF-8 (and every
 * byte of the languages without UTF-8 texts) as a character of the code page of the texts.
 */
static void editfield_writeClipboard(const char* text)
{
    std::wstring wide;
    if (charset_isUtf8()) {
        for (const char* p = text; *p; ) {
            int len = charset_getUtf8Length(p);
            wchar_t chars[4];
            int count = MultiByteToWideChar(len > 1 ? CP_UTF8 : language_getTextCodePage(), 0, p, len, chars, 4);
            wide.append(chars, count > 0 ? count : 0);
            p += len;
        }
    } else {
        int count = MultiByteToWideChar(language_getTextCodePage(), 0, text, -1, NULL, 0);
        if (count > 1) {
            wide.resize(count);
            MultiByteToWideChar(language_getTextCodePage(), 0, text, -1, &wide[0], count);
            wide.resize(count - 1);
        }
    }

    // The window of the game owns the clipboard: SetClipboardData fails for a clipboard emptied without an owner
    if (!editfield_openClipboard(win_hwnd))
        return;
    EmptyClipboard();
    size_t size = (wide.size() + 1) * sizeof(wchar_t);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, size);
    void* buffer = data ? GlobalLock(data) : NULL;
    if (buffer) {
        memcpy(buffer, wide.c_str(), size);
        GlobalUnlock(data);
        if (!SetClipboardData(CF_UNICODETEXT, data))
            GlobalFree(data);
    } else if (data) {
        GlobalFree(data);
    }
    CloseClipboard();
}

// The first line of the text of the clipboard, typed into the field. Reimplemented: the original reads the ANSI text
// (Windows replaces the characters its code page does not have by look-alikes or '?') and passes its bytes signed, so
// Field_CharEvent drops every byte above 0x7F. CoD2x reads the Unicode text and types it like the keyboard (UTF-8, else
// the nearest characters of the code page of the texts).
// 00409fa0    void Field_Paste(void* edit)
static void Field_Paste(field_t* edit)
{
    for (char byte : editfield_readClipboard())
        Field_CharEvent(edit, (uint8_t)byte);
}

// Bytes of the character at pos / before pos, at least 1 (whole UTF-8 characters with the UTF-8 texts)
static int editfield_getStepAt(const char* text, int pos)
{
    int length = charset_isUtf8() ? editfield_getCharLengthAt(text, pos) : 1;
    return length > 0 ? length : 1;
}
static int editfield_getStepBefore(const char* text, int pos)
{
    int length = charset_isUtf8() ? editfield_getCharLengthBefore(text, pos) : 1;
    return length > 0 ? length : 1;
}

/**
 * The text of the edit field: its cvar can be a number too ("sv_maxclients" in the menu of a new server). Dvar_GetString
 * returns the number of such a cvar as a pointer.
 */
static std::string editfield_getValue(const itemDef_t* item)
{
    return Dvar_GetValue_String_Safe(item->dvar);
}

/** The cursor of the field in its value of len bytes: at the end when it is out of the value. */
static int editfield_getCursor(const itemDef_t* item, int len)
{
    return item->cursorPos >= 0 && item->cursorPos <= len ? item->cursorPos : len;
}

/** The drawn part of the value (maxPaintChars bytes from paintOffset) is moved so it shows the cursor. */
static void editfield_showCursor(itemDef_t* item, editFieldDef_t* editDef, const char* value)
{
    int len = (int)strlen(value);
    int cursor = editfield_getCursor(item, len);
    int offset = editDef->paintOffset >= 0 && editDef->paintOffset <= len ? editDef->paintOffset : 0;
    if (cursor < offset)
        offset = cursor;
    while (editDef->maxPaintChars > 0 && cursor - offset > editDef->maxPaintChars)
        offset += editfield_getStepAt(value, offset);
    editDef->paintOffset = offset;
}

/** An arrow in the edit field of a menu: the cursor one character to the left / right, the drawn part follows it. */
static void editfield_moveCursor(itemDef_t* item, editFieldDef_t* editDef, const char* value, bool right)
{
    int len = (int)strlen(value);
    int cursor = editfield_getCursor(item, len);
    if (right && cursor < len)
        cursor += editfield_getStepAt(value, cursor);
    else if (!right && cursor > 0)
        cursor -= editfield_getStepBefore(value, cursor);
    if (cursor > len)
        cursor = len;
    item->cursorPos = cursor;
    editfield_showCursor(item, editDef, value);
}

// The edit field the editing of which was started (editfield_beginEdit), NULL when no field is edited
static itemDef_t* editfield_editItem = NULL;

// The selection of the edited field is between editfield_selAnchor and the cursor (either can be the first one)
static int editfield_selAnchor = -1;        // byte index, -1 = nothing is selected
static bool editfield_isDragging = false;   // the left button is held since a click into the field: the cursor follows the mouse
static int editfield_lastCursor = 0;        // the cursor of the edited field in the last frame (a click moves it)
static int editfield_clickTime = 0;         // the last click into the field, for a double click
static int editfield_clickPos = -1;

// The characters Windows types for Ctrl + a letter
#define EDITFIELD_CTRL_A    0x01    // select all
#define EDITFIELD_CTRL_C    0x03    // copy
#define EDITFIELD_CTRL_V    0x16    // paste
#define EDITFIELD_CTRL_X    0x18    // cut

#define EDITFIELD_DOUBLE_CLICK_TIME 400     // ms
#define EDITFIELD_DRAG_SCROLL_TIME  40      // ms per character the text scrolls while the mouse is dragged out of the field

/** The selected part of the value of the edited field (bytes start .. end), false if nothing is selected. */
static bool editfield_getSelection(const itemDef_t* item, const char* value, int* start, int* end)
{
    if (editfield_selAnchor < 0 || !g_editingField || g_editItem != item)
        return false;
    int len = (int)strlen(value);
    int cursor = editfield_getCursor(item, len);
    int anchor = std::min(editfield_selAnchor, len);
    *start = std::min(anchor, cursor);
    *end = std::max(anchor, cursor);
    return *start < *end;
}

/** True if the cvar of the field is one number: it can not be empty, the game makes a 0 of an empty text. */
static bool editfield_isNumberCvar(const itemDef_t* item)
{
    const dvar_t* dvar = Dvar_GetDvarByName(item->dvar);
    return dvar && (dvar->type == DVAR_TYPE_INT || dvar->type == DVAR_TYPE_FLOAT);
}

/**
 * Types the text over the part start .. end of the value of a number cvar at once - with the part deleted first, "5" typed
 * over the whole "123" would be "50". The text ends at the first character that is not of a number or does not fit.
 */
static void editfield_replaceNumber(itemDef_t* item, int start, int end, const std::string& typed)
{
    std::string value = editfield_getValue(item);
    editFieldDef_t* editDef = Item_GetEditFieldDef(item);
    std::string part = typed.substr(0, typed.find_first_not_of("0123456789.-"));
    if (editDef && editDef->maxChars > 0)
        part = part.substr(0, std::max(0, editDef->maxChars - ((int)value.size() - (end - start))));
    if (part.empty())
        return;
    value.replace(start, end - start, part);
    Dvar_SetFromStringByName(item->dvar, value.c_str());

    // The cvar can have another text: "007" is 7, a number out of its limits is not set
    std::string text = editfield_getValue(item);
    editfield_selAnchor = -1;
    item->cursorPos = text == value ? start + (int)part.size() : (int)text.size();
    if (editDef)
        editfield_showCursor(item, editDef, text.c_str());
}

/** The whole number was deleted: what the cvar has now (0) is selected, so the next digit replaces it. */
static void editfield_selectDeletedNumber(itemDef_t* item)
{
    editfield_selAnchor = 0;
    item->cursorPos = (int)editfield_getValue(item).size();
}

/** Deletes the selected part of the value, the cursor is at its place. False if nothing was selected. */
static bool editfield_deleteSelection(itemDef_t* item)
{
    std::string value = editfield_getValue(item);
    int start, end;
    bool selected = editfield_getSelection(item, value.c_str(), &start, &end);
    editfield_selAnchor = -1;
    if (!selected)
        return false;
    value.erase(start, end - start);
    Dvar_SetFromStringByName(item->dvar, value.c_str());
    item->cursorPos = start;
    if (value.empty() && editfield_isNumberCvar(item))
        editfield_selectDeletedNumber(item);
    editFieldDef_t* editDef = Item_GetEditFieldDef(item);
    if (editDef)
        editfield_showCursor(item, editDef, editfield_getValue(item).c_str());
    return true;
}

/** Selects the word (or the spaces) at the place of the text. */
static void editfield_selectWord(itemDef_t* item, const char* value, int pos)
{
    int len = (int)strlen(value);
    if (len == 0)
        return;
    pos = std::max(0, std::min(pos, len));
    bool space = value[pos < len ? pos : pos - 1] == ' ';
    int start = pos, end = pos;
    while (start > 0 && (value[start - 1] == ' ') == space)
        start--;
    while (end < len && (value[end] == ' ') == space)
        end++;
    editfield_selAnchor = start;
    item->cursorPos = end;
}

// Keys and characters (key | K_CHAR_FLAG) of the edit field of a menu that is edited (the value of its dvar).
// Returns 0 when the editing ends.
// 0053d590    int32_t Item_TextField_HandleKey(struct mouse_movement_data* dc, struct itemDef_t* item, int32_t key)
static int Item_TextField_HandleKey(displayContextDef_t* dc, itemDef_t* item, int key)
{
    // CoD2x: the edit fields of the menus are always in insert mode (Insert does not switch to overstrike)
    key_overstrikeMode = 0;
    // CoD2x: End

    // CoD2x: a key of the numeric keypad with a digit does not move the cursor or delete while it types: with NumLock the
    // digit comes as a character, with Alt held it is a part of an Alt code (Alt + 9 4 = "^") - vanilla moved the cursor by 4 and 6
    if (key >= K_KP_HOME && key <= K_KP_DEL && key != K_KP_ENTER && ((GetKeyState(VK_NUMLOCK) & 1) || (GetKeyState(VK_MENU) & 0x8000)))
        return 1;
    // CoD2x: End

    // CoD2x: the value of a slider - Enter, Tab and the up / down arrow set it, ESC does not; only a number can be typed
    if (editfield_number_isEdited(item)) {
        if (key == K_ESCAPE || key == K_ENTER || key == K_KP_ENTER || key == K_TAB || key == K_UPARROW || key == K_DOWNARROW) {
            editfield_number_end(key != K_ESCAPE);
            return 0;
        }
        if (key == (K_CHAR_FLAG | ','))     // the decimal separator of the numeric keypad in many languages
            key = K_CHAR_FLAG | '.';
        if ((key & K_CHAR_FLAG) && (key & ~K_CHAR_FLAG) >= 0x20) {
            // The text with the character typed over the selected part
            std::string text = editfield_getValue(item);
            int start = editfield_getCursor(item, (int)text.size()), end = start;
            editfield_getSelection(item, text.c_str(), &start, &end);
            text.replace(start, end - start, 1, (char)(key & ~K_CHAR_FLAG));
            if (!editfield_number_isValid(text))
                return 1;
        }
    }
    // CoD2x: End

    // CoD2x: the selection and the clipboard, like in a text box of Windows - vanilla had only paste, in the console and the chat.
    // The state of Shift and Ctrl is the one of the keys of the game (also the keys of the tests).
    if (item->dvar) {
        const bool shift = playerKeys[K_SHIFT].down, ctrl = playerKeys[K_CTRL].down;
        const bool isChar = (key & K_CHAR_FLAG) != 0;
        const int ch = isChar ? (key & ~K_CHAR_FLAG) : 0;
        const bool isInsert = key == K_INS || key == K_KP_INS, isDelete = key == K_DEL || key == K_KP_DEL;
        const bool isLeft = key == K_LEFTARROW || key == K_KP_LEFTARROW, isRight = key == K_RIGHTARROW || key == K_KP_RIGHTARROW;
        const bool isHome = key == K_HOME || key == K_KP_HOME, isEnd = key == K_END || key == K_KP_END;
        const std::string text = editfield_getValue(item);
        const int len = (int)text.size();
        const int cursor = editfield_getCursor(item, len);
        int selStart = 0, selEnd = 0;
        const bool selected = editfield_getSelection(item, text.c_str(), &selStart, &selEnd);

        // Ctrl+A: everything is selected
        if (ch == EDITFIELD_CTRL_A) {
            editfield_selAnchor = 0;
            item->cursorPos = len;
            return 1;
        }
        // Ctrl+C, Ctrl+Insert: the selected part on the clipboard, the whole value if nothing is selected
        if (ch == EDITFIELD_CTRL_C || (isInsert && ctrl)) {
            editfield_writeClipboard(selected ? text.substr(selStart, selEnd - selStart).c_str() : text.c_str());
            return 1;
        }
        // Ctrl+X, Shift+Delete: the selected part is cut
        if (ch == EDITFIELD_CTRL_X || (isDelete && shift)) {
            if (selected) {
                editfield_writeClipboard(text.substr(selStart, selEnd - selStart).c_str());
                editfield_deleteSelection(item);
            }
            return 1;
        }
        // Ctrl+V, Shift+Insert: the first line of the text of the clipboard is typed over the selected part - every character
        // goes through the field like a typed one (a numeric field takes only digits) and the paste ends at the first one the
        // field does not take (it is full)
        if (ch == EDITFIELD_CTRL_V || (isInsert && shift)) {
            std::string typed = editfield_readClipboard();
            if (typed.empty())
                return 1;
            if (editfield_isNumberCvar(item)) {
                editfield_replaceNumber(item, selected ? selStart : cursor, selected ? selEnd : cursor, typed);
                return 1;
            }
            editfield_deleteSelection(item);
            for (size_t pos = 0; pos < typed.size(); ) {
                size_t charLen = charset_isUtf8() ? charset_getUtf8Length(typed.c_str() + pos) : 1;
                size_t before = editfield_getValue(item).size();
                for (size_t i = 0; i < charLen && pos + i < typed.size(); i++)
                    Item_TextField_HandleKey(dc, item, K_CHAR_FLAG | (uint8_t)typed[pos + i]);
                if (editfield_getValue(item).size() == before)
                    break;
                pos += charLen;
            }
            return 1;
        }
        // Backspace and Delete delete the selected part, a typed character replaces it
        if (isDelete || ch == 8) {
            if (editfield_deleteSelection(item))
                return 1;
        } else if (ch >= 0x20) {
            if (selected && editfield_isNumberCvar(item)) {
                editfield_replaceNumber(item, selStart, selEnd, std::string(1, (char)ch));
                return 1;
            }
            editfield_deleteSelection(item);
        }
        // The arrows, Home and End: with Shift the selection follows the cursor, without it the selection ends - the left
        // arrow puts the cursor at its start, the right one at its end
        if (isLeft || isRight || isHome || isEnd) {
            if (shift) {
                if (editfield_selAnchor < 0)
                    editfield_selAnchor = cursor;
            } else {
                editfield_selAnchor = -1;
                if (selected && (isLeft || isRight)) {
                    item->cursorPos = isLeft ? selStart : selEnd;
                    editFieldDef_t* selDef = Item_GetEditFieldDef(item);
                    if (selDef)
                        editfield_showCursor(item, selDef, text.c_str());
                    return 1;
                }
            }
        }
    }
    // CoD2x: End

    // CoD2x: the arrows move the cursor by one character - vanilla jumped over a color code ("^1") at once, the codes are
    // shown as characters now
    if (key == K_LEFTARROW || key == K_RIGHTARROW || key == K_KP_LEFTARROW || key == K_KP_RIGHTARROW) {
        editFieldDef_t* arrowDef = Item_GetEditFieldDef(item);
        if (arrowDef && item->dvar) {
            editfield_moveCursor(item, arrowDef, editfield_getValue(item).c_str(), key == K_RIGHTARROW || key == K_KP_RIGHTARROW);
            return 1;
        }
    }
    // CoD2x: End

    // CoD2x: UTF-8 texts - backspace and delete delete the whole character, a character is typed only whole and in
    // overstrike mode replaces the whole character at the cursor (its bytes are inserted)
    editFieldDef_t* editDef = charset_isUtf8() ? Item_GetEditFieldDef(item) : NULL;
    bool isUtf8Text = editDef && item->dvar;
    int count = 1;
    if (isUtf8Text) {
        std::string text = editfield_getValue(item);
        const char* value = text.c_str();
        int cursor = editfield_getCursor(item, (int)text.size());
        int ch = key & ~K_CHAR_FLAG;
        if (key == (K_CHAR_FLAG | 8))
            count = editfield_getCharLengthBefore(value, cursor);
        else if (key == K_DEL || key == K_KP_DEL)
            count = editfield_getCharLengthAt(value, cursor);
        else if ((key & K_CHAR_FLAG) && ch >= 0x20 && ch <= 0xFF) {
            int maxChars = editDef->maxChars;
            int replaced = editfield_typeByte(value, cursor, ch, maxChars > 0 && maxChars < FIELD_MAX_LEN ? maxChars : FIELD_MAX_LEN);
            if (replaced < 0)
                return 1;
            int del = K_DEL;
            for (int i = 0; i < replaced; i++)
                call(0x0053d590, dc, item, del);
        }
        if (count == 0)
            return 1;
    }
    // CoD2x: End

    // CoD2x: a field that is drawn by its width moves its drawn part itself (editfield_fitPart)
    editFieldDef_t* fittedDef = Item_GetEditFieldDef(item);
    int fittedOffset = fittedDef ? fittedDef->paintOffset : 0;
    // CoD2x: End

    // CoD2x: the text and the cursor before a typed character or a backspace, see below
    bool isTyped = (key & K_CHAR_FLAG) && (key & ~K_CHAR_FLAG) >= 0x20;
    bool isBackspace = key == (K_CHAR_FLAG | 8);
    bool isDeleted = key == K_DEL || key == K_KP_DEL;
    int beforeLen = (isTyped || isBackspace || isDeleted) && item->dvar ? (int)editfield_getValue(item).size() : -1;
    int beforeCursor = item->cursorPos;
    // CoD2x: End

    // Call the original function
    int ret = 0;
    for (int i = 0; i < count; i++)
        ret = call<int>(0x0053d590, dc, item, key);

    // CoD2x: the cursor is right behind the typed character and at the place of the deleted one - vanilla moved it
    // over a color code ("^1") that was next to it, the codes are shown as characters now: a character typed in front
    // of "^1Joe" was followed by the next one behind the code ("[AB]" was "[^1AB]Joe", a letter of 2 bytes was cut)
    if (!isDeleted && beforeLen >= 0 && beforeCursor >= 0 && beforeCursor <= beforeLen && item->dvar) {
        int moved = (int)editfield_getValue(item).size() - beforeLen;
        if (moved == (isTyped ? 1 : -count)) {
            item->cursorPos = beforeCursor + moved;
            if (fittedDef && fittedDef->maxPaintChars >= 0 && fittedDef->paintOffset > item->cursorPos)
                fittedDef->paintOffset = item->cursorPos;
        }
    }
    // CoD2x: End

    // CoD2x: the last digit of a number was deleted
    if ((isBackspace || isDeleted) && beforeLen == 1 && editfield_isNumberCvar(item) && editfield_getValue(item) == "0")
        editfield_selectDeletedNumber(item);
    // CoD2x: End

    // CoD2x: a field that is drawn by its width
    if (fittedDef && fittedDef->maxPaintChars < 0)
        fittedDef->paintOffset = fittedOffset;
    // CoD2x: End

    // CoD2x: insert mode also after Insert; UTF-8 texts - the first drawn byte at the start of a character
    key_overstrikeMode = 0;
    if (isUtf8Text) {
        std::string text = editfield_getValue(item);
        int paintOffset = editDef->paintOffset;
        if (paintOffset > 0 && paintOffset <= (int)text.size())
            editDef->paintOffset = editfield_getCharStart(text.c_str(), paintOffset);
    }
    // CoD2x: End

    return ret;
}

/**
 * The editing of the edit field of a menu starts: insert mode, the cursor at the end of the text and shown, nothing selected -
 * the value of a slider is all selected, a new number is typed over it.
 */
static void editfield_beginEdit(itemDef_t* item)
{
    key_overstrikeMode = 0;
    editfield_selAnchor = editfield_number_begin(item) ? 0 : -1;
    editfield_isDragging = false;

    editFieldDef_t* editDef = Item_GetEditFieldDef(item);
    if (!editDef || !item->dvar)
        return;
    std::string text = editfield_getValue(item);
    const char* value = text.c_str();
    int len = (int)text.size();
    item->cursorPos = len;

    // The end of the text in the drawn part (maxPaintChars bytes from paintOffset), from the start of a character
    int offset = 0;
    while (editDef->maxPaintChars > 0 && len - offset > editDef->maxPaintChars)
        offset += editfield_getStepAt(value, offset);
    editDef->paintOffset = offset;
}

#define EDITFIELD_CUT "..."         // drawn on the side where a part of the value is hidden (maxPaintChars -1)
#define EDITFIELD_PADDING 5.0f      // free space at the right edge of the field, for the cursor too
#define EDITFIELD_CURSOR_BLINK_TIME 500     // ms the cursor is shown, then hidden

// The value of the field that is drawn now with its EDITFIELD_CUT, only for maxPaintChars -1
static std::string editfield_partText;
static bool editfield_isPartDrawn = false;
static bool editfield_isNumberDrawn = false;    // it is the whole value of a slider (editfield_number_getText), without the cut
static int editfield_partPrefix = 0;    // bytes in front of the value
static int editfield_partEnd = 0;       // the end of the drawn part in the value
static const itemDef_t* editfield_partItem = NULL;  // the last edited one and its paintOffset: a click sets it to 0 (vanilla)
static int editfield_partOffset = 0;

/**
 * Width of the first len bytes of the text in units of the 640x480 screen, with fractions: UI_TextWidth cuts it to whole
 * units (4 pixels of a 2560 wide screen), the cursor and the selection would not be at the edges of the characters.
 */
static float editfield_textWidth(const char* text, int len, fontHandle_t* font, float scale)
{
    return (float)gfx_funcs_R_TextWidth(text, len, font) * gfx_funcs_R_NormalizedTextScale(font, scale);
}

/** x of the value of an edit field, like Item_TextField_Paint: behind the label. */
static float editfield_getValueX(const itemDef_t* item)
{
    return item->textRect.x + item->textRect.w + (item->text && item->text[0] ? 8.0f : 0.0f);
}

/** Moves the drawn part of the value (paintOffset) so it shows the cursor, and makes the text of it for the width of the field. */
static void editfield_fitPart(itemDef_t* item, editFieldDef_t* editDef, const char* value)
{
    fontHandle_t* font = UI_GetFontHandle(item->textFont, item->textScale);
    int len = (int)strlen(value);
    bool isEdited = g_editingField && g_editItem == item;
    int cursor = isEdited ? std::max(0, std::min((int)item->cursorPos, len)) : 0;
    int offset = isEdited ? std::max(0, std::min((int)editDef->paintOffset, cursor)) : 0;
    if (charset_isUtf8())
        offset = editfield_getCharStart(value, offset);

    text_setLiteral(true);
    float cutWidth = editfield_textWidth(EDITFIELD_CUT, INT_MAX, font, item->textScale);
    float width = item->window.rect.x + item->window.rect.w - EDITFIELD_PADDING - editfield_getValueX(item);
    auto isFitting = [&](int start, int end) {
        float partWidth = end > start ? editfield_textWidth(value + start, end - start, font, item->textScale) : 0.0f;
        return partWidth + (start > 0 ? cutWidth : 0.0f) + (end < len ? cutWidth : 0.0f) <= width;
    };
    while (offset < cursor && !isFitting(offset, cursor))
        offset += editfield_getStepAt(value, offset);
    while (offset > 0 && isFitting(offset - editfield_getStepBefore(value, offset), len)) // free space behind the end
        offset -= editfield_getStepBefore(value, offset);
    int end = len;
    if (!isFitting(offset, len)) {
        end = std::max(offset, cursor);
        while (end < len && isFitting(offset, end + editfield_getStepAt(value, end)))
            end += editfield_getStepAt(value, end);
    }
    text_setLiteral(false);

    editDef->paintOffset = offset;
    if (isEdited) {
        editfield_partItem = item;
        editfield_partOffset = offset;
    } else if (editfield_partItem == item) {
        editfield_partItem = NULL;
    }
    editfield_partPrefix = offset > 0 ? (int)strlen(EDITFIELD_CUT) : 0;
    editfield_partEnd = end;
    editfield_partText = (offset > 0 ? EDITFIELD_CUT : "") + std::string(value + offset, end - offset) + (end < len ? EDITFIELD_CUT : "");
}

// 005322c0    int32_t UI_DrawText(char* text, int32_t len, void* font @ esi, float x, float y, enum horizontalAlign_e horzAlign @ edi, enum verticalAlign_e vertAlign @ ebx, float scale, float* color, int32_t style)
// The value of a text field that is not edited, called by Item_TextField_Paint
static void editfield_drawValue(const char* text, int len, esi<fontHandle_t*> font, float x, float y, edi<int32_t> horzAlign, ebx<int32_t> vertAlign, float scale, float* color, int32_t style)
{
    // CoD2x: the part that fits into the field
    if (editfield_isPartDrawn) {
        // The number of a slider: the text of the game has the decimal comma in some languages ("0,55")
        size_t dot = editfield_isNumberDrawn && strchr(text, ',') ? editfield_partText.find('.') : std::string::npos;
        if (dot != std::string::npos)
            editfield_partText[dot] = ',';
        text = editfield_partText.c_str();
        len = INT_MAX;
    }
    // CoD2x: End

    // Call the original function
    call(0x005322c0, text, len, font, x, y, horzAlign, vertAlign, scale, color, style);
}

// 00532360    int32_t UI_DrawTextWithCursor(char* text, int32_t len, void* font @ esi, float x, float y, enum horizontalAlign_e horzAlign @ edi, enum verticalAlign_e vertAlign @ ebx, float scale, float* color, int32_t style, int32_t cursorPos, int32_t cursorChar)
// The value of the edited text field, called by Item_TextField_Paint. cursorPos is from the start of the text.
static void editfield_drawValueWithCursor(const char* text, int len, esi<fontHandle_t*> font, float x, float y, edi<int32_t> horzAlign, ebx<int32_t> vertAlign, float scale, float* color, int32_t style, int32_t cursorPos, int32_t cursorChar)
{
    // CoD2x: the part that fits into the field
    if (editfield_isPartDrawn) {
        text = editfield_partText.c_str();
        len = INT_MAX;
        cursorPos += editfield_partPrefix;
    }
    // CoD2x: End

    // CoD2x: the cursor is a thin line exactly between two characters, like in a text box of Windows. The renderer draws
    // the character '|' from that place: its line is in the middle of the width of the character, so it was drawn up to
    // half a character to the right, over the next letter. The value is drawn without the cursor of the renderer
    // (UI_DrawText, 0x005322c0).
    call(0x005322c0, text, len, font, x, y, horzAlign, vertAlign, scale, color, style);

    // It blinks, and is shown for the first half of a second after it moved or the text changed
    static int shownTime = 0, shownPos = -1;
    static std::string shownText;
    int time = ui_displayContext->realTime;
    if (cursorPos != shownPos || shownText != text || time < shownTime) {
        shownPos = cursorPos;
        shownText = text;
        shownTime = time;
    }
    if ((time - shownTime) % (2 * EDITFIELD_CURSOR_BLINK_TIME) >= EDITFIELD_CURSOR_BLINK_TIME)
        return;

    int textLen = (int)strlen(text);
    int cursor = cursorPos < 0 ? 0 : cursorPos > textLen ? textLen : cursorPos;
    float cursorX = x + (cursor > 0 ? editfield_textWidth(text, cursor, font, scale) : 0.0f);
    float height = (float)UI_TextHeight(font, scale);
    // Whole pixels: half a unit of the 640x480 screen, at least 1 (1 pixel up to 1280x960, 2 from 1920x1440)
    float unit = drawing_screenRect(0.0f, 0.0f, 1.0f, 1.0f, horzAlign, vertAlign).w;
    float width = unit > 0.0f ? std::max(1.0f, floorf(unit * 0.5f + 0.5f)) / unit : 0.5f;
    UI_DrawHandlePic(cursorX - width * 0.5f, y - height - 1.0f, width, height + 3.0f, horzAlign, vertAlign, color, shaderWhite);
    // CoD2x: End
}

/**
 * The place in the text of the edited field nearest to the cursor of the menus (the click): the byte index of a character
 * boundary in the drawn part (from paintOffset, maxPaintChars bytes). Measured like the value is drawn (Item_TextField_Paint):
 * 8 units behind the label, the codes as characters.
 */
static int editfield_getClickedPos(itemDef_t* item, editFieldDef_t* editDef, const char* value)
{
    int len = (int)strlen(value);
    if (editDef->maxPaintChars < 0)
        editDef->paintOffset = editfield_partItem == item ? editfield_partOffset : 0;
    int offset = editDef->paintOffset > 0 && editDef->paintOffset <= len ? editDef->paintOffset : 0;
    int end = editDef->maxPaintChars > 0 && offset + editDef->maxPaintChars < len ? offset + editDef->maxPaintChars : len;

    float x = editfield_getValueX(item);
    fontHandle_t* font = UI_GetFontHandle(item->textFont, item->textScale);
    if (editDef->maxPaintChars < 0 && offset > 0)
        x += editfield_textWidth(EDITFIELD_CUT, INT_MAX, font, item->textScale);
    float cursorX, cursorY;
    drawing_getMenuCursor(&cursorX, &cursorY);

    int best = offset;
    float bestDistance = 1e9f;
    text_setLiteral(true);
    for (int pos = offset; ; ) {
        float width = pos > offset ? editfield_textWidth(value + offset, pos - offset, font, item->textScale) : 0.0f;
        float distance = fabsf(drawing_screenRect(x + width, 0.0f, 0.0f, 0.0f, item->window.rect.horzAlign, item->window.rect.vertAlign).x - cursorX);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = pos;
        }
        if (pos >= end)
            break;
        pos += editfield_getStepAt(value, pos);
    }
    text_setLiteral(false);
    return best;
}

/**
 * The place of the cursor of the edited field while the mouse is dragged with the left button held: the place under the
 * mouse; out of the field the text scrolls to that side, a character per EDITFIELD_DRAG_SCROLL_TIME.
 */
static int editfield_getDragPos(itemDef_t* item, editFieldDef_t* editDef, const char* value)
{
    static int scrollTime = 0;
    int len = (int)strlen(value);
    int cursor = editfield_getCursor(item, len);
    int pos = editfield_getClickedPos(item, editDef, value);

    float cursorX, cursorY;
    drawing_getMenuCursor(&cursorX, &cursorY);
    const rectDef_t& rect = item->window.rect;
    float left = drawing_screenRect(editfield_getValueX(item), 0.0f, 0.0f, 0.0f, rect.horzAlign, rect.vertAlign).x;
    float right = drawing_screenRect(rect.x + rect.w, 0.0f, 0.0f, 0.0f, rect.horzAlign, rect.vertAlign).x;
    if (cursorX >= left && cursorX <= right)
        return pos;

    bool step = ui_displayContext->realTime - scrollTime >= EDITFIELD_DRAG_SCROLL_TIME || ui_displayContext->realTime < scrollTime;
    if (step)
        scrollTime = ui_displayContext->realTime;
    if (cursorX < left)
        return std::min(pos, step && cursor > 0 ? cursor - editfield_getStepBefore(value, cursor) : cursor);
    return std::max(pos, step && cursor < len ? cursor + editfield_getStepAt(value, cursor) : cursor);
}

/** The selected part of the value of the edited field is drawn with a colored background, under the text. */
static void editfield_drawSelection(itemDef_t* item, editFieldDef_t* editDef, const char* value)
{
    int start, end;
    if (!editfield_getSelection(item, value, &start, &end))
        return;
    int len = (int)strlen(value);
    bool fitted = editDef->maxPaintChars < 0;
    int offset = editDef->paintOffset > 0 && editDef->paintOffset <= len ? editDef->paintOffset : 0;
    int visibleEnd = fitted ? editfield_partEnd : editDef->maxPaintChars > 0 ? std::min(len, offset + editDef->maxPaintChars) : len;
    start = std::max(start, offset);
    end = std::min(end, visibleEnd);
    if (start >= end)
        return;

    fontHandle_t* font = UI_GetFontHandle(item->textFont, item->textScale);
    text_setLiteral(true);
    float x = editfield_getValueX(item);
    if (fitted && offset > 0)
        x += editfield_textWidth(EDITFIELD_CUT, INT_MAX, font, item->textScale);
    if (start > offset)
        x += editfield_textWidth(value + offset, start - offset, font, item->textScale);
    float w = editfield_textWidth(value + start, end - start, font, item->textScale);
    text_setLiteral(false);

    float h = (float)UI_TextHeight(font, item->textScale);
    vec4_t color = { 0.2f, 0.45f, 0.9f, 0.65f };
    UI_DrawHandlePic(x, item->textRect.y - h - 1.0f, w, h + 3.0f, item->window.rect.horzAlign, item->window.rect.vertAlign, color, shaderWhite);
}

/**
 * A key of a menu was handled by the game (Menu_HandleKey, ownerdraw.cpp). While an edit field is edited: insert mode;
 * a click on it (it starts or continues the editing) puts the cursor at the clicked place and the mouse then selects
 * while the button is held, with Shift it selects from the cursor to the clicked place, a double click selects the word.
 */
void editfield_menuKeyHandled(int key, int down)
{
    editfield_number_checkEnd();
    if (key == K_MOUSE1 && !down)
        editfield_isDragging = false;
    if (!g_editingField || !g_editItem)
        return;
    key_overstrikeMode = 0;

    // The first click or ENTER on the value of a slider only selects it
    itemDef_t* item = g_editItem;
    if (editfield_number_isItem(item)) {
        editfield_beginEdit(item);
        editfield_clickPos = -1;
        editfield_editItem = item;
        return;
    }
    if (key != K_MOUSE1 || !down)
        return;

    editFieldDef_t* editDef = Item_GetEditFieldDef(item);
    if (!editDef || !item->dvar)
        return;
    std::string text = editfield_getValue(item);
    const char* value = text.c_str();
    int pos = editfield_getClickedPos(item, editDef, value);
    bool wasEdited = editfield_editItem == item;
    int time = ui_displayContext->realTime;
    if (wasEdited && playerKeys[K_SHIFT].down) {
        if (editfield_selAnchor < 0)
            editfield_selAnchor = editfield_lastCursor;
        item->cursorPos = pos;
        editfield_isDragging = true;
    } else if (wasEdited && pos == editfield_clickPos && time - editfield_clickTime <= EDITFIELD_DOUBLE_CLICK_TIME && time >= editfield_clickTime) {
        editfield_selectWord(item, value, pos);
        editfield_isDragging = false;
        editfield_clickPos = -1;
    } else {
        editfield_selAnchor = pos;
        item->cursorPos = pos;
        editfield_isDragging = true;
        editfield_clickPos = pos;
        editfield_clickTime = time;
    }
    editfield_editItem = item;  // started, Item_TextField_Paint does not move the cursor to the end
}


// ------------------------------------------------------------------------------------------------------ context menu

// The edit field the context menu is open for
static itemDef_t* editfield_menuItem = NULL;

static bool editfield_menuIsAlive(int target)
{
    return g_editingField && g_editItem == editfield_menuItem;
}
static bool editfield_menuIsFor(int target, char who)
{
    return true;
}
static bool editfield_menuGetValue(int target, const std::string& name, std::string* value)
{
    return false;
}
static const contextMenuOwner_t editfield_menuOwner = { editfield_menuIsAlive, editfield_menuIsFor, editfield_menuGetValue };

/** An item of the context menu was clicked: done like its key. */
static void editfield_menuClicked(const std::string& path)
{
    int key = path == "cut" ? (K_CHAR_FLAG | EDITFIELD_CTRL_X) : path == "copy" ? (K_CHAR_FLAG | EDITFIELD_CTRL_C) :
        path == "paste" ? (K_CHAR_FLAG | EDITFIELD_CTRL_V) : path == "delete" ? K_DEL : path == "all" ? (K_CHAR_FLAG | EDITFIELD_CTRL_A) : 0;
    if (key)
        Item_TextField_HandleKey(ui_displayContext, editfield_menuItem, key);
}

/**
 * A key of the menu, before the game handles it (Menu_HandleKey, ownerdraw.cpp), true if it was used. The right button
 * over an edit field opens the context menu with cut, copy, paste, delete and select all; a field that is not edited
 * gets a click first, so its editing starts with the cursor at the clicked place.
 */
bool editfield_handleMenuKey(menuDef_t* menu, int key, int down)
{
    if (down && (key == K_MOUSE1 || key == K_MOUSE2))
        editfield_number_handleClick();
    if (key != K_MOUSE2 || !down)
        return false;

    itemDef_t* item = g_editingField && g_editItem && menu_helper_isCursorOver(g_editItem) ? g_editItem : NULL;
    if (!item) {
        itemDef_t* hovered = NULL;
        for (int i = 0; i < menu->itemCount && !hovered; i++) {
            itemDef_t* other = menu->items[i];
            if ((other->type == ITEM_TYPE_EDITFIELD || editfield_number_isItem(other)) && other->dvar &&
                (other->window.flags & WINDOW_VISIBLE) && !(other->window.staticFlags & WINDOW_DECORATION) && menu_helper_isCursorOver(other))
                hovered = other;
        }
        if (!hovered)
            return false;
        Menu_HandleKey(ui_displayContext, menu, K_MOUSE1, 1);
        editfield_isDragging = false;
        if (!g_editingField || g_editItem != hovered)
            return true;    // a disabled field
        item = hovered;
    }
    if (!item->dvar)
        return false;

    std::string text = editfield_getValue(item);
    int start, end;
    bool selected = editfield_getSelection(item, text.c_str(), &start, &end);
    bool hasText = !text.empty();
    std::vector<contextMenuLocalItem_t> items = {
        { "cut", UI_SafeTranslateString("COD2X_EDIT_CUT"), selected },
        { "copy", UI_SafeTranslateString("COD2X_EDIT_COPY"), hasText },
        { "paste", UI_SafeTranslateString("COD2X_EDIT_PASTE"), IsClipboardFormatAvailable(CF_UNICODETEXT) != 0 },
        { "delete", UI_SafeTranslateString("COD2X_EDIT_DELETE"), selected },
        { "separator-", "", true },
        { "all", UI_SafeTranslateString("COD2X_EDIT_SELECT_ALL"), hasText },
    };
    float x, y;
    drawing_getMenuCursor(&x, &y);
    editfield_menuItem = item;
    context_menu_openLocal(&editfield_menuOwner, items, editfield_menuClicked, x, y);
    return true;
}

// True if the value of the item is drawn as it is, its codes as characters: an edit field that can be edited. Mods show
// texts with an edit field that is a "decoration" (the names in the weapon menu of zPAM): these are drawn with their codes.
static bool editfield_isValueLiteral(const itemDef_t* item)
{
    return item->type == ITEM_TYPE_EDITFIELD && !(item->window.staticFlags & WINDOW_DECORATION);
}

// 0053fa50    void Item_Text_Paint(struct itemDef_t* item @ eax, void* dc)
// The label of an edit field, drawn by Item_TextField_Paint before the value: with its codes. Called instead of
// Item_Text_Paint at that one call (the other items: ownerdraw.cpp).
static void editfield_paintLabel(eax<itemDef_t*> item, void* dc)
{
    // CoD2x: only the value is drawn as it is
    text_setLiteral(false);
    // CoD2x: End

    // Call the original function
    call(0x0053fa50, item, dc);

    // CoD2x: the value is drawn as it is
    text_setLiteral(editfield_isValueLiteral(item));
    // CoD2x: End
}

// 0053fb80    void Item_TextField_Paint(void* dc, struct itemDef_t* item)
// Label and value of a text field (edit field, numeric and decimal field), every frame. Named after Quake 3.
static void Item_TextField_Paint(displayContextDef_t* dc, itemDef_t* item)
{
    // CoD2x: the editing started since the last frame (click, ENTER, script setfocus): insert mode, the cursor at the end
    editfield_number_checkEnd();
    if (!g_editingField) {
        editfield_editItem = NULL;
        editfield_isDragging = false;
    } else if (g_editItem == item && editfield_editItem != item) {
        editfield_editItem = item;
        editfield_beginEdit(item);
    }

    // The mouse selects while its left button is held since the click into the field
    bool isEdited = g_editingField && g_editItem == item && item->dvar;
    editFieldDef_t* editedDef = isEdited ? Item_GetEditFieldDef(item) : NULL;
    if (editedDef && editfield_isDragging) {
        if (playerKeys[K_MOUSE1].down) {
            std::string text = editfield_getValue(item);
            item->cursorPos = editfield_getDragPos(item, editedDef, text.c_str());
            editfield_showCursor(item, editedDef, text.c_str());
        } else {
            editfield_isDragging = false;
        }
    }

    // The part of the value that fits into the field
    editFieldDef_t* editDef = item->type == ITEM_TYPE_EDITFIELD && item->dvar ? Item_GetEditFieldDef(item) : NULL;
    editfield_isPartDrawn = editDef && editDef->maxPaintChars < 0;
    if (editfield_isPartDrawn)
        editfield_fitPart(item, editDef, editfield_getValue(item).c_str());

    // The value of a slider with more than 2 decimals
    std::string number = editfield_number_isItem(item) ? editfield_number_getText(item) : "";
    if (!number.empty()) {
        editfield_partText = number;
        editfield_isPartDrawn = editfield_isNumberDrawn = true;
    }

    // The selected part, under the text
    if (editedDef) {
        editfield_drawSelection(item, editedDef, editfield_getValue(item).c_str());
        editfield_lastCursor = item->cursorPos;
    }

    // The value of an edit field is drawn as it is, its codes as characters
    text_setLiteral(editfield_isValueLiteral(item));

    // The value of a disabled field is drawn in the disableColor like its label, the engine draws it like an enabled one
    float savedColor[4];
    bool disabled = menu_disabled_beginColor(item, savedColor);
    // CoD2x: End

    // Call the original function
    call(0x0053fb80, dc, item);

    // CoD2x: End of the edit field
    if (disabled)
        menu_disabled_endColor(item, savedColor);
    editfield_isPartDrawn = editfield_isNumberDrawn = false;
    text_setLiteral(false);
    // CoD2x: End
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called before the entry point is called. Used to patch the memory. */
void editfield_patch()
{
    patch_call<Field_CharEvent>(0x0040bd25); // CL_CharEvent - the chat field
    patch_call<Field_CharEvent>(0x0040bd3a); // CL_CharEvent - the console field
    patch_call<Field_KeyDownEvent>(0x0040ac7a); // Console_Key
    patch_call<Field_KeyDownEvent>(0x0040ae01); // Message_Key
    patch_call(0x0040a02d, (unsigned int)Field_Paste); // Field_KeyDownEvent - shift-insert
    patch_call(0x0040a1d1, (unsigned int)Field_Paste); // Field_CharEvent - ctrl-v
    patch_call(0x0053ea6b, (unsigned int)Item_TextField_HandleKey); // Menu_HandleKey
    patch_call(0x00541d65, (unsigned int)Item_TextField_HandleKey); // sub_541940 - key 0x9b to the edited field
    patch_call(0x00541ffd, (unsigned int)Item_TextField_Paint); // Item_Paint (sub_541940)
    patch_call<editfield_paintLabel>(0x0053fbb2); // Item_TextField_Paint - the label
    patch_call<editfield_drawValueWithCursor>(0x0053fdde); // Item_TextField_Paint - UI_DrawTextWithCursor
    patch_call<editfield_drawValue>(0x0053fe2f); // Item_TextField_Paint - UI_DrawText

    // CL_KeyEvent: the repeats of a held key go to the menus only for the keys 0x9a .. 0xa4 with 0 in this table (up,
    // down, page down, page up); the left / right arrow and Delete get 0 too, so they repeat in the edit fields (and
    // move a slider, switch a list) - Alt, Ctrl, Shift and Insert stay without repeats
    // 0040b7eb  lea eax, [keyNum - 0x9a];  cmp eax, 0xa;  ja drop;  movzx eax, byte [eax + 0x40bcb8];  jmp [eax * 4 + 0x40bcb0]
    patch_byte(0x0040bcb8 + (K_LEFTARROW - 0x9a), 0);
    patch_byte(0x0040bcb8 + (K_RIGHTARROW - 0x9a), 0);
    patch_byte(0x0040bcb8 + (K_DEL - 0x9a), 0);
}
