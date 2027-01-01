/*
 * Chat between players of different languages (say, say_team).
 *
 *   - servers since CHAT_UTF8_PROTOCOL (g_cod2x): the messages are sent as UTF-8, shortcodes (":fire:") as their emoji;
 *     the players with the UTF-8 texts draw them as they are, the others (asian, thai) get them in their code page
 *   - older and vanilla servers: sent in the code page of the texts like vanilla (a character the code page does not
 *     have becomes the nearest one: ť -> t, Cyrillic -> Latin) - their players would see the UTF-8 bytes
 *
 * The percent sign: the engine sends every '%' of a command as '.'. On the servers with the UTF-8 chat a '%' of the name
 * and of a chat message is sent as the fullwidth percent sign (shared_replacePercentSigns), drawn as '%'.
 */

#include "chat.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "charset.h"
#include "language.h"
#include "../shared/cod2_cmd.h"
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
bool chat_utf8ToCodePage(const char* text, char* out, int size, bool stopAtCut)
{
    UINT codePage = language_getTextCodePage();
    bool changed = false;
    int len = 0;
    const uint8_t* p = (const uint8_t*)text;
    while (*p && len < size - 1) {
        uint32_t c;
        int seqLen = *p >= 0x80 ? shared_readUtf8(p, &c) : 0;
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
        } else if (stopAtCut && *p >= 0x80 && shared_isCutUtf8(p)) {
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
        int seqLen = (uint8_t)*p >= 0x80 ? shared_readUtf8((const uint8_t*)p, &c) : 0;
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

// say typed into the console or from a bind has no quotes: the engine (client and server) reads a byte 0x80+ out of quotes
// as a space. The chat command with the text in quotes into out, like the chat field sends it. False if it stays as it is:
// the text has quotes already or the command would not fit.
static bool chat_quoteText(const char* cmd, char* out, int size)
{
    const char* text = strchr(cmd, ' ') + 1;
    if (strchr(text, '"'))
        return false;
    return snprintf(out, size, "%.*s\"%s\"", (int)(text - cmd), cmd, text) < size;
}

// True for a chat command with letters 0x80+
static bool chat_isChatWithLetters(const char* cmd)
{
    if (!chat_isChatCommand(cmd))
        return false;
    for (const char* p = cmd; *p; p++) {
        if ((uint8_t)*p >= 0x80)
            return true;
    }
    return false;
}

// The text of a bind with its CHAT_BIND_SEMICOLON as ';'. A real ';' would end the command when the bind is read from the
// config: Cbuf_Execute splits the lines at a ';' that is not in quotes, but it counts also the escaped ones, so in
// bind K "say \"a; b\"" the ';' is not in quotes.
std::string chat_restoreSemicolons(std::string text)
{
    for (size_t pos = 0; (pos = text.find(CHAT_BIND_SEMICOLON, pos)) != std::string::npos; pos++)
        text.replace(pos, strlen(CHAT_BIND_SEMICOLON), ";");
    return text;
}

// 0040c000    void CL_AddReliableCommand(char* cmd)
// Hooked in Message_Key (the chat field), CL_ForwardCommandToServer (say typed into the console, binds) and
// CL_ForwardToServer_f (the command "cmd", its arguments joined with spaces: a text typed without a slash).
static void CL_AddReliableCommand(const char* cmd)
{
    // CoD2x: chat messages in UTF-8
    char utf8[CHAT_MAX_COMMAND];
    if (chat_commandToUtf8(cmd, utf8, sizeof(utf8)))
        cmd = utf8;
    // Quotes are checked after the conversion: a shortcode (say :fire:) has letters 0x80+ only now. The arguments of "cmd"
    // are also without the quotes the player typed
    char quoted[CHAT_MAX_COMMAND];
    if (chat_isChatWithLetters(cmd) && chat_quoteText(cmd, quoted, sizeof(quoted)))
        cmd = quoted;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040c000, 1, PUSH(cmd));
}

// 004214c0    void Cmd_ExecuteString(char* cmd)
// Hooked in Cbuf_Execute: every command from the console, binds and configs.
static void Cbuf_Execute_ExecuteString(const char* cmd)
{
    // CoD2x: a text typed into the console without a slash comes as: cmd say příšera. The command "cmd" sends its split
    // arguments, the letters 0x80+ are lost there. As one argument, cmd "say \"příšera\"", it sends: say "příšera"
    char escaped[CHAT_MAX_COMMAND];
    if (_strnicmp(cmd, "cmd ", 4) == 0 && chat_isChatWithLetters(cmd + 4)) {
        const char* chat = cmd + 4;
        const char* text = strchr(chat, ' ') + 1;
        if (!strchr(text, '"') &&
            snprintf(escaped, sizeof(escaped), "cmd \"%.*s\\\"%s\\\"\"", (int)(text - chat), chat, text) < (int)sizeof(escaped))
            cmd = escaped;
    }
    // CoD2x: End

    // Call the original function
    Cmd_ExecuteString(cmd);
}

// 0040cef0    void CL_ForwardCommandToServer(char* cmd)
// Hooked in Cmd_ExecuteString: a command the client does not know (say is one of them) is sent to the server.
static void CL_ForwardCommandToServer(const char* cmd)
{
    // CoD2x: a chat text with letters 0x80+ in quotes, on every server ("say příšera" showed "p era"). The arguments are
    // read again: a text of such letters only ("say привет") had none, then the engine sends only the name of the command
    char quoted[CHAT_MAX_COMMAND];
    if (chat_isChatWithLetters(cmd) && chat_quoteText(cmd, quoted, sizeof(quoted))) {
        Cmd_TokenizeString(quoted);
        cmd = quoted;
    }
    // The ';' of a chat bind of the Options (custom_binds.cpp)
    std::string restored;
    if (chat_isChatCommand(cmd)) {
        restored = chat_restoreSemicolons(cmd);
        cmd = restored.c_str();
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040cef0, 1, PUSH(cmd));
}

// The userinfo or chat command with every '%' as the fullwidth percent sign into out (shared_replacePercentSigns), false
// if it stays as it is: another command, no '%', a text that is not UTF-8, the longer command does not fit, or an older /
// vanilla server - it gets the '.' of the engine, its players would see the 3 bytes.
static bool chat_replacePercentSigns(const char* cmd, char* out, int size)
{
    if (!chat_isUtf8Server())
        return false;
    if (!chat_isChatCommand(cmd))
        return _strnicmp(cmd, "userinfo ", 9) == 0 && shared_replacePercentSigns(cmd, out, size);

    // The fullwidth percent sign is 3 bytes 0x80+, so the text must be in quotes (say gg 100%)
    char quoted[CHAT_MAX_COMMAND];
    if (!strchr(cmd, '"')) {
        if (!chat_quoteText(cmd, quoted, sizeof(quoted)))
            return false;
        cmd = quoted;
    }
    return shared_replacePercentSigns(cmd, out, size);
}

// 00444940    void MSG_WriteReliableCommandToBuffer(char* pszCommand @ eax, char* pszBuffer, int32_t iBufferSize @ ebx)
// Hooked in CL_AddReliableCommand: every command the client sends to the server. Copies the command into the buffer of
// the reliable commands, every '%' as '.' (the text is never a printf format on the server).
static void MSG_WriteReliableCommandToBuffer(const char* pszCommand, char* pszBuffer, int iBufferSize)
{
    // CoD2x: '%' in the name (userinfo) and in a chat message is sent as the fullwidth percent sign, drawn as '%'
    char percent[CHAT_MAX_COMMAND];
    if (chat_replacePercentSigns(pszCommand, percent, sizeof(percent)))
        pszCommand = percent;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x00444940, 1, EAX(pszCommand), PUSH(pszBuffer), EBX(iBufferSize));

    // CoD2x: a vanilla / older server reads the byte 0x92 as an apostrophe (MSG_ReadString), CoD2x keeps it (common.cpp).
    // The packets are encoded with the text of the last command (SV_Netchan_Encode, CL_Netchan_Decode), so the copy of the
    // client must be the same as the one the server reads - otherwise the client can not read the next packets and drops
    // with "CL_ParseServerMessage: Illegible server message" (a name with Œ = C5 92 or the ’ of cp1252). The original
    // function did this replace before CoD2x.
    if (!chat_isUtf8Server()) {
        for (char* p = pszBuffer; *p; p++) {
            if ((uint8_t)*p == 0x92)
                *p = '\'';
        }
    }
    // CoD2x: End
}

static void MSG_WriteReliableCommandToBuffer_Win32(char* pszBuffer)
{
    const char* pszCommand;
    int iBufferSize;
    ASM( movr, pszCommand, "eax" );
    ASM( movr, iBufferSize, "ebx" );
    MSG_WriteReliableCommandToBuffer(pszCommand, pszBuffer, iBufferSize);
}

/**
 * The UTF-8 of a userinfo (the name) in the code page of the texts, in place: what a vanilla / older server gets. A
 * character the code page does not have is the nearest one, an emoji or a symbol a '?'. It stays as it is when the
 * texts are not UTF-8 or the result would be longer (a transliteration of more letters). True if it was changed.
 */
bool chat_userinfoToCodePage(char* info)
{
    char converted[1024];
    if (!charset_isUtf8() || !chat_utf8ToCodePage(info, converted, sizeof(converted), false) || strlen(converted) > strlen(info))
        return false;
    strcpy(info, converted);
    return true;
}

// 0043a9d0    char* Dvar_InfoString(int32_t bit)
// Hooked in CL_CheckForResend (the userinfo of the connect packet) and CL_CheckUserinfo (the userinfo command).
static char* Dvar_InfoString(int32_t bit)
{
    // Call the original function
    char* info;
    ASM_CALL(RETURN(info), 0x0043a9d0, 1, PUSH(bit));

    // CoD2x: the name is UTF-8 (the config, the edit field). A vanilla / older server and its players take every byte as
    // a character of the code page ("†" = E2 80 A0 was "â€ "), so it is sent in the code page of the texts like vanilla,
    // the same as the chat. While connecting the server is not known yet: also the code page, chat_serverChanged sends
    // the UTF-8 when the server turns out to have the UTF-8 chat.
    if (!chat_isUtf8Server())
        chat_userinfoToCodePage(info);
    // CoD2x: End

    return info;
}

/** The server of the client changed (g_cod2x): the userinfo is sent again if the name has a '%' or a letter 0x80+. While
 *  connecting it was sent with the '.' of the engine and in the code page - the server was not known yet. */
void chat_serverChanged()
{
    if (!chat_isUtf8Server())
        return;
    for (const char* p = Dvar_GetString("name"); *p; p++) {
        if (*p == '%' || (uint8_t)*p >= 0x80) {
            cvar_modifiedFlags |= DVAR_USERINFO; // CL_CheckUserinfo sends the userinfo
            return;
        }
    }
}


// ======================================================================================================
// Receiving
// ======================================================================================================

/** Chat message from the server in the code page of the texts (UTF-8 of CoD2x players converted), returns text if
 *  unchanged. The result is valid until the next call. */
const char* chat_convertMessage(const char* text)
{
    static char converted[1024];

    if (!chat_isUtf8Server() || charset_isUtf8()) // UTF-8 texts draw the UTF-8 as it is
        return text;
    // A message with bytes that are not UTF-8 is in the code page (a vanilla player, a name in the userinfo): the double
    // byte characters of the asian code pages can look like UTF-8 sequences
    if (!shared_isUtf8(text))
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
    patch_call(0x00420cd4, (unsigned int)Cbuf_Execute_ExecuteString); // Cbuf_Execute
    patch_call(0x0040d3a7, (unsigned int)CL_AddReliableCommand); // CL_ForwardToServer_f - the command "cmd"
    patch_call(0x004216bb, (unsigned int)CL_ForwardCommandToServer); // Cmd_ExecuteString
    patch_jump(0x0040cf2c, (unsigned int)CL_AddReliableCommand); // CL_ForwardCommandToServer - tail call
    patch_call(0x0040c047, (unsigned int)MSG_WriteReliableCommandToBuffer_Win32); // CL_AddReliableCommand
    patch_call(0x0040e182, (unsigned int)Dvar_InfoString); // CL_CheckForResend - the userinfo of the connect packet
    patch_call(0x0040f55f, (unsigned int)Dvar_InfoString); // CL_CheckUserinfo - the userinfo command
}
