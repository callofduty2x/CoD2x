/*
 * Chat between players of different languages (say, say_team).
 *
 *   - servers since CHAT_UTF8_PROTOCOL (g_cod2x): the messages are sent as UTF-8, shortcodes (":fire:") as their emoji;
 *     the players with the UTF-8 texts draw them as they are, the others (asian, thai) get them in their code page
 *   - older and vanilla servers: sent in the code page of the texts like vanilla (a character the code page does not
 *     have becomes the nearest one: ť -> t, Cyrillic -> Latin) - their players would see the UTF-8 bytes
 */

#include "chat.h"

#include <windows.h>
#include <string.h>

#include "shared.h"
#include "charset.h"
#include "language.h"
#include "../shared/cod2_dvars.h"
#include "../shared/game.h"

// Protocol of the server since chat messages are UTF-8 (1.4.7.x)
#define CHAT_UTF8_PROTOCOL 7

// UTF-8 of a chat command is longer than the bytes, MAX_STRING_CHARS of the reliable commands
#define CHAT_MAX_COMMAND 1024

/** True on servers whose players send chat messages in UTF-8 (g_cod2x is 0 in the menus and on older servers) */
bool chat_isUtf8Server()
{
    return g_cod2x && g_cod2x->value.integer >= CHAT_UTF8_PROTOCOL;
}

// UTF-8 text into out in the code page of the texts (a byte that is not UTF-8 is in the code page already), true if
// something changed. stopAtCut: a character the end of the text cut (the server cuts long messages) is left out.
static bool chat_utf8ToCodePage(const char* text, char* out, int size, bool stopAtCut)
{
    UINT codePage = language_getTextCodePage();
    bool changed = false;
    int len = 0;
    const uint8_t* p = (const uint8_t*)text;
    while (*p && len < size - 1) {
        uint32_t c;
        int seqLen = *p >= 0x80 ? charset_readUtf8(p, &c) : 0;
        if (seqLen) {
            int n = charset_fromUnicode(c, codePage, out + len, size - 1 - len);
            if (n < 0)
                break;
            // A double quote ends the chat command (say "%s"): the transliteration of „ “ ” is '
            for (int i = len; i < len + n; i++) {
                if (out[i] == '"')
                    out[i] = '\'';
            }
            len += n;
            p += seqLen;
            changed = true;
        } else if (stopAtCut && *p >= 0x80 && charset_isCutUtf8(p)) {
            changed = true; // the rest of a character the server cut
            break;
        } else {
            out[len++] = (char)*p++;
        }
    }
    out[len] = '\0';
    return changed;
}


// ======================================================================================================
// Sending
// ======================================================================================================

// True for the chat commands "say <text>" and "say_team <text>"
static bool chat_isChatCommand(const char* cmd)
{
    return _strnicmp(cmd, "say ", 4) == 0 || _strnicmp(cmd, "say_team ", 9) == 0;
}

// UTF-8 texts on a server without UTF-8 chat: the chat command in the code page of the texts into out, like a vanilla
// player sends it. False if it stays as it is.
static bool chat_commandFromUtf8(const char* cmd, char* out, int size)
{
    if (chat_isUtf8Server() || !chat_isChatCommand(cmd))
        return false;
    return chat_utf8ToCodePage(cmd, out, size, false);
}

// UTF-8 texts on a server with UTF-8 chat: the chat command into out with the shortcodes of the extra characters
// (":fire:") replaced by the characters, and the bytes that are not UTF-8 (binds of old configs, pasted text) converted
// from the code page of the texts. False if it stays as it is.
static bool chat_normalizeUtf8(const char* cmd, char* out, int size)
{
    if (!chat_isUtf8Server() || !chat_isChatCommand(cmd))
        return false;

    bool changed = false;
    int len = 0;
    const char* p = cmd;
    while (*p && len < size - 1) {
        const char* end = *p == ':' ? strchr(p + 1, ':') : NULL;
        uint32_t shortcode = end ? charset_findShortcode(p + 1, (int)(end - p - 1)) : 0;
        uint32_t c;
        int seqLen = (uint8_t)*p >= 0x80 ? charset_readUtf8((const uint8_t*)p, &c) : 0;
        if (shortcode) {
            int n = charset_writeUtf8(shortcode, out + len, size - 1 - len);
            if (n == 0)
                break;
            len += n;
            p = end + 1;
            changed = true;
        } else if (seqLen) {
            if (seqLen > size - 1 - len)
                break;
            memcpy(out + len, p, seqLen);
            len += seqLen;
            p += seqLen;
        } else if ((uint8_t)*p >= 0x80) {
            wchar_t wc;
            if (MultiByteToWideChar(language_getTextCodePage(), MB_ERR_INVALID_CHARS, p, 1, &wc, 1) != 1)
                wc = L'?';
            int n = charset_writeUtf8(wc, out + len, size - 1 - len);
            if (n == 0)
                break;
            len += n;
            p++;
            changed = true;
        } else {
            out[len++] = *p++;
        }
    }
    out[len] = '\0';
    return changed;
}

// The chat command in UTF-8 (from the code page of the texts) into out, false if it stays as it is
static bool chat_commandToUtf8(const char* cmd, char* out, int size)
{
    if (charset_isUtf8()) // already UTF-8
        return chat_normalizeUtf8(cmd, out, size) || chat_commandFromUtf8(cmd, out, size);
    if (!chat_isUtf8Server() || !chat_isChatCommand(cmd))
        return false;

    bool nonAscii = false;
    for (const char* p = cmd; *p && !nonAscii; p++)
        nonAscii = (uint8_t)*p >= 0x80;
    if (!nonAscii)
        return false;

    wchar_t wide[CHAT_MAX_COMMAND];
    int len = MultiByteToWideChar(language_getTextCodePage(), 0, cmd, -1, wide, CHAT_MAX_COMMAND);
    if (len <= 0)
        return false;
    return WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, size, NULL, NULL) > 0;
}

// 0040c000    void CL_AddReliableCommand(char* cmd)
// Hooked in Message_Key (the chat field) and CL_ForwardCommandToServer (say typed into the console, binds).
static void CL_AddReliableCommand(const char* cmd)
{
    // CoD2x: chat messages in UTF-8
    char utf8[CHAT_MAX_COMMAND];
    if (chat_commandToUtf8(cmd, utf8, sizeof(utf8)))
        cmd = utf8;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040c000, 1, PUSH(cmd));
}



// ======================================================================================================
// Receiving
// ======================================================================================================

// True if every byte above ASCII is a part of a UTF-8 sequence (the last one may be cut by the server)
static bool chat_isUtf8(const char* text)
{
    const uint8_t* p = (const uint8_t*)text;
    while (*p) {
        uint32_t c;
        int len = *p >= 0x80 ? charset_readUtf8(p, &c) : 1;
        if (!len)
            return charset_isCutUtf8(p);
        p += len;
    }
    return true;
}

/** Chat message from the server in the code page of the texts (UTF-8 of CoD2x players converted), returns text if
 *  unchanged. The result is valid until the next call. */
const char* chat_convertMessage(const char* text)
{
    static char converted[1024];

    if (!chat_isUtf8Server() || charset_isUtf8()) // UTF-8 texts draw the UTF-8 as it is
        return text;
    // A message with bytes that are not UTF-8 is in the code page (a vanilla player, a name in the userinfo): the double
    // byte characters of the asian code pages can look like UTF-8 sequences
    if (!chat_isUtf8(text))
        return text;
    return chat_utf8ToCodePage(text, converted, sizeof(converted), true) ? converted : text;
}


// ======================================================================================================
// Module
// ======================================================================================================

/** Called before the entry point is called. Used to patch the memory. */
void chat_patch()
{
    patch_call(0x0040ae57, (unsigned int)CL_AddReliableCommand); // Message_Key - the chat field
    patch_jump(0x0040cf2c, (unsigned int)CL_AddReliableCommand); // CL_ForwardCommandToServer - tail call
}
