/*
 * Edit fields with whole UTF-8 characters.
 *
 * The edit fields of the engine (console, chat: field_t) and of the menus (Item_TextField_HandleKey) work with bytes:
 * backspace, delete and the arrows would split a UTF-8 character (the rest of it is then drawn as characters of the
 * code page). With the UTF-8 texts they work with whole characters, and a character is typed only if it fits whole.
 * Paste reads the Unicode text of the clipboard.
 *
 * Edit fields of the menus:
 *   - always in insert mode (cursor "|"): vanilla switched to overstrike mode (cursor "_", the typed characters overwrite
 *     the text) at every click on the field, Insert does not switch it any more
 *   - a click puts the cursor at the clicked place, the keyboard (ENTER) at the end of the text - vanilla put it at the start
 *   - the keys of the numeric keypad with digits are ignored with NumLock or Alt held (an Alt code), they only type
 *   - held left / right arrow and Delete repeat like in the console - vanilla passed their repeats only to the console
 *   - the value is drawn as it is typed, its codes as characters ("^1Name" - the field edits the codes, not their look)
 *   - maxPaintChars -1 (vanilla: a count of characters, whatever their width is): as much of the value as fits into the
 *     field, with "..." on the side where the rest of it is ("...go go go everybody...")
 */

#include "editfield.h"

#include <windows.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <string>

#include "shared.h"
#include "charset.h"
#include "text.h"
#include "drawing.h"
#include "menu_disabled.h"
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
static void Field_CharEvent(field_t* edit, int ch)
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
        ASM_CALL(RETURN_VOID, 0x0040a1b0, 0, EAX(edit), EBX(ch));

    // CoD2x: UTF-8 texts
    key_overstrikeMode = overstrike;
    if (charset_isUtf8())
        editfield_snapFieldScroll(edit);
    // CoD2x: End
}

static void Field_CharEvent_Win32()
{
    field_t* edit;
    int ch;
    ASM( movr, edit, "eax" );
    ASM( movr, ch, "ebx" );

    Field_CharEvent(edit, ch);
}

// Keys of the console and the chat field: arrows, delete, home, end, insert, paste (shift-insert)
// 00409ff0    void Field_KeyDownEvent(void* edit @ eax, int32_t key @ ebx)
static void Field_KeyDownEvent(field_t* edit, int key)
{
    // CoD2x: UTF-8 texts - delete deletes the whole character
    int count = 1;
    if (charset_isUtf8() && key == K_DEL)
        count = editfield_getCharLengthAt(edit->buffer, edit->cursor);
    // CoD2x: End

    // Call the original function
    for (int i = 0; i < count; i++)
        ASM_CALL(RETURN_VOID, 0x00409ff0, 0, EAX(edit), EBX(key));

    // CoD2x: UTF-8 texts - the arrows move over whole characters
    if (charset_isUtf8()) {
        if (key == K_LEFTARROW || key == K_RIGHTARROW)
            edit->cursor = editfield_snapCursor(edit->buffer, edit->cursor, key == K_RIGHTARROW);
        editfield_snapFieldScroll(edit);
    }
    // CoD2x: End
}

static void Field_KeyDownEvent_Win32()
{
    field_t* edit;
    int key;
    ASM( movr, edit, "eax" );
    ASM( movr, key, "ebx" );

    Field_KeyDownEvent(edit, key);
}

// The first line of the text of the clipboard, typed into the field. Reimplemented: the original reads the ANSI text
// (Windows replaces the characters its code page does not have by look-alikes or '?') and passes its bytes signed, so
// Field_CharEvent drops every byte above 0x7F. CoD2x reads the Unicode text and types it like the keyboard (UTF-8, else
// the nearest characters of the code page of the texts).
// 00409fa0    void Field_Paste(void* edit)
static void Field_Paste(field_t* edit)
{
    if (!OpenClipboard(NULL))
        return;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* text = data ? (const wchar_t*)GlobalLock(data) : NULL;
    if (text) {
        for (const wchar_t* p = text; *p && *p != L'\n' && *p != L'\r' && *p != L'\b'; p++) {
            uint32_t c = *p;
            if (c < 0x20)
                continue; // control characters: 0x16 would paste again, 0x03 clears the field
            if (c >= 0xD800 && c <= 0xDBFF && p[1] >= 0xDC00 && p[1] <= 0xDFFF) { // surrogate pair
                c = 0x10000 + ((c - 0xD800) << 10) + (p[1] - 0xDC00);
                p++;
            }
            char bytes[8];
            int len = charset_convertTypedUnicode(c, bytes, sizeof(bytes));
            for (int i = 0; i < len; i++)
                Field_CharEvent(edit, (uint8_t)bytes[i]);
        }
        GlobalUnlock(data);
    }
    CloseClipboard();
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

/** An arrow in the edit field of a menu: the cursor one character to the left / right, the drawn part follows it. */
static void editfield_moveCursor(itemDef_t* item, editFieldDef_t* editDef, const char* value, bool right)
{
    int len = (int)strlen(value);
    int cursor = item->cursorPos >= 0 && item->cursorPos <= len ? item->cursorPos : len;
    if (right && cursor < len)
        cursor += editfield_getStepAt(value, cursor);
    else if (!right && cursor > 0)
        cursor -= editfield_getStepBefore(value, cursor);
    if (cursor > len)
        cursor = len;
    item->cursorPos = cursor;

    // The drawn part (maxPaintChars bytes from paintOffset) shows the cursor
    int offset = editDef->paintOffset >= 0 && editDef->paintOffset <= len ? editDef->paintOffset : 0;
    if (cursor < offset)
        offset = cursor;
    while (editDef->maxPaintChars > 0 && cursor - offset > editDef->maxPaintChars)
        offset += editfield_getStepAt(value, offset);
    editDef->paintOffset = offset;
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
        int cursor = item->cursorPos;
        int len = (int)strlen(value);
        if (cursor < 0 || cursor > len)
            cursor = len;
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
                ASM_CALL(RETURN_VOID, 0x0053d590, 3, PUSH(dc), PUSH(item), PUSH(del));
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
    int beforeLen = (isTyped || isBackspace) && item->dvar ? (int)editfield_getValue(item).size() : -1;
    int beforeCursor = item->cursorPos;
    // CoD2x: End

    // Call the original function
    int ret = 0;
    for (int i = 0; i < count; i++)
        ASM_CALL(RETURN(ret), 0x0053d590, 3, PUSH(dc), PUSH(item), PUSH(key));

    // CoD2x: the cursor is right behind the typed character and at the place of the deleted one - vanilla moved it
    // over a color code ("^1") that was next to it, the codes are shown as characters now: a character typed in front
    // of "^1Joe" was followed by the next one behind the code ("[AB]" was "[^1AB]Joe", a letter of 2 bytes was cut)
    if (beforeLen >= 0 && beforeCursor >= 0 && beforeCursor <= beforeLen && item->dvar) {
        int moved = (int)editfield_getValue(item).size() - beforeLen;
        if (moved == (isTyped ? 1 : -count)) {
            item->cursorPos = beforeCursor + moved;
            if (fittedDef && fittedDef->maxPaintChars >= 0 && fittedDef->paintOffset > item->cursorPos)
                fittedDef->paintOffset = item->cursorPos;
        }
    }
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



// The edit field the editing of which was started (editfield_beginEdit), NULL when no field is edited
static itemDef_t* editfield_editItem = NULL;

/** The editing of the edit field of a menu starts: insert mode, the cursor at the end of the text and shown. */
static void editfield_beginEdit(itemDef_t* item)
{
    key_overstrikeMode = 0;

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

// The value of the field that is drawn now with its EDITFIELD_CUT, only for maxPaintChars -1
static std::string editfield_partText;
static bool editfield_isPartDrawn = false;
static int editfield_partPrefix = 0;    // bytes in front of the value
static const itemDef_t* editfield_partItem = NULL;  // the last edited one and its paintOffset: a click sets it to 0 (vanilla)
static int editfield_partOffset = 0;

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
    float cutWidth = (float)UI_TextWidth(EDITFIELD_CUT, INT_MAX, font, item->textScale);
    float width = item->window.rect.x + item->window.rect.w - EDITFIELD_PADDING - editfield_getValueX(item);
    auto isFitting = [&](int start, int end) {
        float partWidth = end > start ? (float)UI_TextWidth(value + start, end - start, font, item->textScale) : 0.0f;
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
    editfield_partText = (offset > 0 ? EDITFIELD_CUT : "") + std::string(value + offset, end - offset) + (end < len ? EDITFIELD_CUT : "");
}

// 005322c0    int32_t UI_DrawText(char* text, int32_t len, void* font @ esi, float x, float y, enum horizontalAlign_e horzAlign @ edi, enum verticalAlign_e vertAlign @ ebx, float scale, float* color, int32_t style)
// The value of a text field that is not edited, called by Item_TextField_Paint
static void editfield_drawValue_Win32(const char* text, int len, float x, float y, float scale, float* color, int32_t style)
{
    fontHandle_t* font;
    int32_t horzAlign, vertAlign;
    ASM( movr, font, "esi" );
    ASM( movr, horzAlign, "edi" );
    ASM( movr, vertAlign, "ebx" );

    // CoD2x: the part that fits into the field
    if (editfield_isPartDrawn) {
        text = editfield_partText.c_str();
        len = INT_MAX;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x005322c0, 7, PUSH(text), PUSH(len), ESI(font), PUSH(x), PUSH(y), EDI(horzAlign), EBX(vertAlign), PUSH(scale), PUSH(color), PUSH(style));
}

// 00532360    int32_t UI_DrawTextWithCursor(char* text, int32_t len, void* font @ esi, float x, float y, enum horizontalAlign_e horzAlign @ edi, enum verticalAlign_e vertAlign @ ebx, float scale, float* color, int32_t style, int32_t cursorPos, int32_t cursorChar)
// The value of the edited text field, called by Item_TextField_Paint. cursorPos is from the start of the text.
static void editfield_drawValueWithCursor_Win32(const char* text, int len, float x, float y, float scale, float* color, int32_t style, int32_t cursorPos, int32_t cursorChar)
{
    fontHandle_t* font;
    int32_t horzAlign, vertAlign;
    ASM( movr, font, "esi" );
    ASM( movr, horzAlign, "edi" );
    ASM( movr, vertAlign, "ebx" );

    // CoD2x: the part that fits into the field
    if (editfield_isPartDrawn) {
        text = editfield_partText.c_str();
        len = INT_MAX;
        cursorPos += editfield_partPrefix;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x00532360, 9, PUSH(text), PUSH(len), ESI(font), PUSH(x), PUSH(y), EDI(horzAlign), EBX(vertAlign), PUSH(scale), PUSH(color), PUSH(style), PUSH(cursorPos), PUSH(cursorChar));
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
        x += (float)UI_TextWidth(EDITFIELD_CUT, INT_MAX, font, item->textScale);
    float cursorX, cursorY;
    drawing_getMenuCursor(&cursorX, &cursorY);

    int best = offset;
    float bestDistance = 1e9f;
    text_setLiteral(true);
    for (int pos = offset; ; ) {
        float width = pos > offset ? (float)UI_TextWidth(value + offset, pos - offset, font, item->textScale) : 0.0f;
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
 * A key of a menu was handled by the game (Menu_HandleKey, ownerdraw.cpp). While an edit field is edited: insert mode;
 * a click on it (it starts or continues the editing) puts the cursor at the clicked place.
 */
void editfield_menuKeyHandled(int key, int down)
{
    if (!g_editingField || !g_editItem)
        return;
    key_overstrikeMode = 0;
    if (key != K_MOUSE1 || !down)
        return;

    itemDef_t* item = g_editItem;
    editFieldDef_t* editDef = Item_GetEditFieldDef(item);
    if (!editDef || !item->dvar)
        return;
    item->cursorPos = editfield_getClickedPos(item, editDef, editfield_getValue(item).c_str());
    editfield_editItem = item;  // started, Item_TextField_Paint does not move the cursor to the end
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
static void editfield_paintLabel_Win32(void* dc)
{
    itemDef_t* item;
    ASM( movr, item, "eax" );

    // CoD2x: only the value is drawn as it is
    text_setLiteral(false);
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0053fa50, 1, EAX(item), PUSH(dc));

    // CoD2x: the value is drawn as it is
    text_setLiteral(editfield_isValueLiteral(item));
    // CoD2x: End
}

// 0053fb80    void Item_TextField_Paint(void* dc, struct itemDef_t* item)
// Label and value of a text field (edit field, numeric and decimal field), every frame. Named after Quake 3.
static void Item_TextField_Paint(displayContextDef_t* dc, itemDef_t* item)
{
    // CoD2x: the editing started since the last frame (click, ENTER, script setfocus): insert mode, the cursor at the end
    if (!g_editingField)
        editfield_editItem = NULL;
    else if (g_editItem == item && editfield_editItem != item) {
        editfield_editItem = item;
        editfield_beginEdit(item);
    }

    // The part of the value that fits into the field
    editFieldDef_t* editDef = item->type == ITEM_TYPE_EDITFIELD && item->dvar ? Item_GetEditFieldDef(item) : NULL;
    editfield_isPartDrawn = editDef && editDef->maxPaintChars < 0;
    if (editfield_isPartDrawn)
        editfield_fitPart(item, editDef, editfield_getValue(item).c_str());

    // The value of an edit field is drawn as it is, its codes as characters
    text_setLiteral(editfield_isValueLiteral(item));

    // The value of a disabled field is drawn in the disableColor like its label, the engine draws it like an enabled one
    float savedColor[4];
    bool disabled = menu_disabled_beginColor(item, savedColor);
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0053fb80, 2, PUSH(dc), PUSH(item));

    // CoD2x: End of the edit field
    if (disabled)
        menu_disabled_endColor(item, savedColor);
    editfield_isPartDrawn = false;
    text_setLiteral(false);
    // CoD2x: End
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called before the entry point is called. Used to patch the memory. */
void editfield_patch()
{
    patch_call(0x0040bd25, (unsigned int)Field_CharEvent_Win32); // CL_CharEvent - the chat field
    patch_call(0x0040bd3a, (unsigned int)Field_CharEvent_Win32); // CL_CharEvent - the console field
    patch_call(0x0040ac7a, (unsigned int)Field_KeyDownEvent_Win32); // Console_Key
    patch_call(0x0040ae01, (unsigned int)Field_KeyDownEvent_Win32); // Message_Key
    patch_call(0x0040a02d, (unsigned int)Field_Paste); // Field_KeyDownEvent - shift-insert
    patch_call(0x0040a1d1, (unsigned int)Field_Paste); // Field_CharEvent - ctrl-v
    patch_call(0x0053ea6b, (unsigned int)Item_TextField_HandleKey); // Menu_HandleKey
    patch_call(0x00541d65, (unsigned int)Item_TextField_HandleKey); // sub_541940 - key 0x9b to the edited field
    patch_call(0x00541ffd, (unsigned int)Item_TextField_Paint); // Item_Paint (sub_541940)
    patch_call(0x0053fbb2, (unsigned int)editfield_paintLabel_Win32); // Item_TextField_Paint - the label
    patch_call(0x0053fdde, (unsigned int)editfield_drawValueWithCursor_Win32); // Item_TextField_Paint - UI_DrawTextWithCursor
    patch_call(0x0053fe2f, (unsigned int)editfield_drawValue_Win32); // Item_TextField_Paint - UI_DrawText

    // CL_KeyEvent: the repeats of a held key go to the menus only for the keys 0x9a .. 0xa4 with 0 in this table (up,
    // down, page down, page up); the left / right arrow and Delete get 0 too, so they repeat in the edit fields (and
    // move a slider, switch a list) - Alt, Ctrl, Shift and Insert stay without repeats
    // 0040b7eb  lea eax, [keyNum - 0x9a];  cmp eax, 0xa;  ja drop;  movzx eax, byte [eax + 0x40bcb8];  jmp [eax * 4 + 0x40bcb0]
    patch_byte(0x0040bcb8 + (K_LEFTARROW - 0x9a), 0);
    patch_byte(0x0040bcb8 + (K_RIGHTARROW - 0x9a), 0);
    patch_byte(0x0040bcb8 + (K_DEL - 0x9a), 0);
}
