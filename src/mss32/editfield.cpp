/*
 * Edit fields with whole UTF-8 characters.
 *
 * The edit fields of the engine (console, chat: field_t) and of the menus (Item_TextField_HandleKey) work with bytes:
 * backspace, delete and the arrows would split a UTF-8 character (the rest of it is then drawn as characters of the
 * code page). With the UTF-8 texts they work with whole characters, and a character is typed only if it fits whole.
 * Paste reads the Unicode text of the clipboard.
 */

#include "editfield.h"

#include <windows.h>
#include <string.h>

#include "shared.h"
#include "charset.h"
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

// Keys and characters (key | K_CHAR_FLAG) of the edit field of a menu that is edited (the value of its dvar).
// Returns 0 when the editing ends.
// 0053d590    int32_t Item_TextField_HandleKey(struct mouse_movement_data* dc, struct itemDef_t* item, int32_t key)
static int Item_TextField_HandleKey(displayContextDef_t* dc, itemDef_t* item, int key)
{
    // CoD2x: UTF-8 texts - backspace and delete delete the whole character, a character is typed only whole and in
    // overstrike mode replaces the whole character at the cursor (its bytes are inserted)
    editFieldDef_t* editDef = charset_isUtf8() ? Item_GetEditFieldDef(item) : NULL;
    const char* value = editDef && item->dvar ? Dvar_GetString(item->dvar) : NULL;
    int count = 1;
    bool insert = false;
    if (value) {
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
            insert = true;
        }
        if (count == 0)
            return 1;
    }
    int overstrike = key_overstrikeMode;
    if (insert)
        key_overstrikeMode = 0;
    // CoD2x: End

    // Call the original function
    int ret = 0;
    for (int i = 0; i < count; i++)
        ASM_CALL(RETURN(ret), 0x0053d590, 3, PUSH(dc), PUSH(item), PUSH(key));

    // CoD2x: UTF-8 texts - the arrows move over whole characters
    key_overstrikeMode = overstrike;
    if (value && item->dvar) {
        value = Dvar_GetString(item->dvar);
        int len = (int)strlen(value);
        int cursor = item->cursorPos;
        if (cursor >= 0 && cursor <= len) {
            bool right = key == K_RIGHTARROW || key == K_KP_RIGHTARROW;
            if (right || key == K_LEFTARROW || key == K_KP_LEFTARROW)
                item->cursorPos = editfield_snapCursor(value, cursor, right);
        }
        int paintOffset = editDef->paintOffset;
        if (paintOffset > 0 && paintOffset <= len)
            editDef->paintOffset = editfield_getCharStart(value, paintOffset);
    }
    // CoD2x: End

    return ret;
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
}
