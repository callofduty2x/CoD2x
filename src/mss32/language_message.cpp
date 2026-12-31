/*
 * Localized messages with parameters on the client - the texts of the server translated by SEH_LocalizeTextMessage
 * ("MOD_KILLED\x15Player\x15" "3", see src/shared/localization.cpp for how the server makes them).
 *
 * How the original translates: the first part is a key, the parts after it fill the placeholders "&&1" .. "&&9" of
 * the translated text in order (searched in the whole text made so far, also in the parameters put in), the parts
 * without a placeholder are added at the end. Vanilla bugs: an empty part is skipped (the next parameter takes its
 * placeholder), a placeholder number that is missing (only "&&1" and "&&3") writes over the end of the text, a
 * placeholder that got no parameter is shown as it is.
 *
 * CoD2x, on servers since LOCALIZATION_PROTOCOL (g_cod2x) - language_message_localize:
 *   - parameter N fills every "&&N" of the translated text, also an empty one (with nothing); a parameter whose
 *     placeholder is missing is added at the end (vanilla: the parameters without a placeholder)
 *   - placeholders that got no parameter are removed (also on older servers: with the CoD2x text codes "&3" would be
 *     the light color 3, text.cpp)
 *   - a placeholder in a plain parameter is filled by a parameter after it, like vanilla (the game's own "You killed"
 *     of a teammate: "CGAME_YOUKILLED\x15^1&&2^7 name\x14CGAME_TEAMMATE"); a player name can not have "&&2", the
 *     server removes one '&' (ClientCleanName)
 *   - a localized parameter (&"KEY" after the first) is a part of the text: its placeholders are filled with the
 *     parameters of the same message by their number, like vanilla ("&&1 left" + &"MOD_TEAM" "the &&2 team" + "Allies")
 *   - a nested message ("\x17KEY\x15param\x18", localizedMessage on the server) is translated on its own: its key with
 *     its own parameters, the result is one plain parameter of the message around it
 *   - the CoD2x text codes of a plain parameter or a nested message (colors "$1", fonts, rainbow, background, text.cpp)
 *     end behind it, so a parameter does not restyle the rest of the translated text: "^1&&1 won" with "@+$2Tom" is
 *     "^1@+$2Tom^7^1 won". The vanilla "^N" of a parameter colors the text behind it like in vanilla, old mods use it on
 *     purpose (iprintln(&"KEY", "^1" + score) colors the rest of the line). The parts of a message without a key
 *     (iprintln("@+", "text")) are one text, their codes work on.
 *   - the result is cut at LOCALIZATION_MESSAGE_MAX - 1 bytes, never in the middle of a UTF-8 letter
 *   A message with 0x16 (vanilla: placeholders not counted) is translated by the original.
 *
 * Hint strings (setHintString) keep a "&&1" that got no parameter: the engine fills it with the key bound to +activate
 * after the translation ("Hold USE [&&1] to plant explosives", language_message_localizeHint).
 *
 * Also:
 *   - the text of a menu item that shows a cvar ('dvar "ui_x"' of a menu file) is translated when the value is a
 *     localized message: setClientCvar("ui_x", &"MOD_TEXT", value) gives "MOD_TEXT\x15value" (vanilla draws it as it
 *     is), setClientCvar("ui_x", &"MOD_TEXT") gives "\x14MOD_TEXT" on these servers. A value without the markers is
 *     drawn as before ("@MOD_TEXT" is translated by the original).
 *   - "@" followed by a digit is a text code (color "@7", text.cpp), not a key: menu texts, cvar texts and every
 *     "@KEY" the client translates keep it (UI_SafeTranslateString)
 *   - game messages (iprintln, iprintlnbold, announcement) up to LOCALIZATION_MESSAGE_MAX - 1 bytes after the
 *     translation (vanilla: a text over 255 bytes is not shown, the buffer is left as it was)
 *   - the disconnect reason of a kick with a localized message is translated (kick(id, &"KEY", ...), gsc_player.cpp)
 */

#include "language.h"
#include "language_internal.h"

#include <string.h>

#include <algorithm>

#include "shared.h"
#include "charset.h"
#include "menu_binds.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/localization.h"


#define LANGUAGE_MESSAGE_BUFFERS        4       // results that are valid at the same time
#define LANGUAGE_MESSAGE_PARAMS_MAX     32      // parameters of one message (only 1 .. 9 have a placeholder)
#define LANGUAGE_MESSAGE_RENDER_DEPTH   8       // nested messages read (the server allows LOCALIZATION_MAX_DEPTH)
#define LANGUAGE_MESSAGE_ARENA          16384   // the translated parts of one message
#define LANGUAGE_MESSAGE_EMIT_MAX       256     // parts written for one message, a parameter in more placeholders more times
#define LANGUAGE_MESSAGE_KEY_MAX        256     // bytes of a key of a .str file
#define LANGUAGE_MESSAGE_ORIGINAL_MAX   1000    // the original SEH_LocalizeTextMessage copies a part into a 1024 byte stack buffer

static char language_message_buffers[LANGUAGE_MESSAGE_BUFFERS][LOCALIZATION_MESSAGE_MAX];
static int language_message_bufferIndex = 0;

// The translated parts of the message that is being translated
static char language_message_arena[LANGUAGE_MESSAGE_ARENA];
static size_t language_message_arenaUsed = 0;
static int language_message_emitted = 0;        // parts written, see language_message_emit

// A game message, translated (CG_TranslateHudElemMessage in CG_ServerCommand) for CG_GameMessage / CG_BoldGameMessage
static char language_message_gameMessage[LOCALIZATION_MESSAGE_MAX];

static const char* UI_SafeTranslateString(const char* reference);


// ======================================================================================================
// Translation
// ======================================================================================================

// A part of a message: the translated text of a key (its placeholders are filled), or a plain text
typedef struct language_message_part_s
{
    const char* text;
    bool isTemplate;
    bool isNested;      // the result of a nested message: a plain text whose placeholders are not filled
} language_message_part_t;

// A text that is being written
typedef struct language_message_output_s
{
    char* text;
    size_t size;
    size_t len;
    bool truncated;
    bool keepKey;       // hint string: a "&&1" that got no parameter stays, the engine fills it with a key
} language_message_output_t;


// Removes the placeholders "&&0" .. "&&9" that are left in a translated message (more placeholders than parameters)
// keepKey: "&&1" stays (hint strings)
static void language_message_removeUnusedPlaceholders(char* text, bool keepKey)
{
    if (!text)
        return;

    char* out = text;
    for (const char* in = text; *in; ) {
        if (in[0] == '&' && in[1] == '&' && in[2] >= '0' && in[2] <= '9' && !(keepKey && in[2] == '1')) {
            in += 3;
            continue;
        }
        *out++ = *in++;
    }
    *out = '\0';
}

// True if the byte is a marker of a localized message
static bool language_message_isMarker(unsigned char c)
{
    return c >= LOCALIZATION_MARKER_LOCALIZED && c <= LOCALIZATION_MARKER_CLOSE;
}


// Length of the text without a UTF-8 letter that is not whole at its end (UTF-8 texts only)
static size_t language_message_utf8Length(const char* text, size_t len)
{
    if (!charset_isUtf8() || len == 0)
        return len;

    // The lead byte of the last letter
    size_t start = len;
    while (start > 0 && len - start < 4 && ((unsigned char)text[start - 1] & 0xC0) == 0x80)
        start--;
    if (start == 0)
        return len;

    unsigned char lead = (unsigned char)text[start - 1];
    size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (len - (start - 1) < need)
        return start - 1;
    return len;
}

// Adds n bytes of the text, as many as fit
static void language_message_append(language_message_output_t* out, const char* text, size_t n)
{
    size_t room = out->size - 1 - out->len;
    if (n > room) {
        n = room;
        out->truncated = true;
    }
    memcpy(out->text + out->len, text, n);
    out->len += n;
    out->text[out->len] = '\0';
}

// Ends a plain parameter that was written from the offset start of the text: its CoD2x text codes end behind it
static void language_message_endParameter(language_message_output_t* out, size_t start)
{
    if (out->truncated)         // full, nothing more fits
        return;

    char before[LOCALIZATION_MESSAGE_MAX];
    char inserted[LOCALIZATION_MESSAGE_MAX];
    snprintf(before, sizeof(before), "%.*s", (int)start, out->text);
    snprintf(inserted, sizeof(inserted), "%s", out->text + start);
    if (out->keepKey) {
        // Hint string: the "&&1" of the key is not the light color "&1"
        language_message_removeUnusedPlaceholders(before, false);
        language_message_removeUnusedPlaceholders(inserted, false);
    }

    char restoreCodes[TEXT_RESTORE_CODES_SIZE];
    text_getRestoreCodes(before, inserted, restoreCodes);
    language_message_append(out, restoreCodes, strlen(restoreCodes));
}

// Ends the text: a UTF-8 letter cut by the limit is removed
static void language_message_finish(language_message_output_t* out)
{
    if (out->truncated) {
        out->len = language_message_utf8Length(out->text, out->len);
        out->text[out->len] = '\0';
    }
}

// Keeps a copy of the text for the message that is being translated
static const char* language_message_store(const char* text)
{
    size_t room = sizeof(language_message_arena) - language_message_arenaUsed;
    if (room == 0)
        return "";

    size_t len = strlen(text);
    if (len > room - 1)
        len = language_message_utf8Length(text, room - 1);

    char* copy = language_message_arena + language_message_arenaUsed;
    memcpy(copy, text, len);
    copy[len] = '\0';
    language_message_arenaUsed += len + 1;
    return copy;
}

static void language_message_emit(language_message_output_t* out, const char* text, bool isTemplate,
    const language_message_part_t* params, int count, bool* used, unsigned int expanding);

// Writes the plain parameter number (1 .. count), its CoD2x text codes end behind it. Like vanilla, a placeholder
// in it is filled by a parameter after it: the game's own "You killed" of a teammate is
// "CGAME_YOUKILLED\x15^1&&2^7 name\x14CGAME_TEAMMATE", old mods can do the same. Vanilla fills the parameters in
// order, so a placeholder of the parameter itself or of one before it stays as text. A nested message is not filled.
static void language_message_emitParameter(language_message_output_t* out, int number,
    const language_message_part_t* params, int count, bool* used, unsigned int expanding)
{
    if (++language_message_emitted > LANGUAGE_MESSAGE_EMIT_MAX || out->truncated)
        return;

    const language_message_part_t* param = &params[number - 1];
    size_t start = out->len;
    const char* run = param->text;
    const char* t = param->text;

    while (*t) {
        int filled = t[0] == '&' && t[1] == '&' && t[2] >= '1' && t[2] <= '9' ? t[2] - '0' : 0;
        if (param->isNested || filled <= number || filled > count || (expanding & (1u << filled))) {
            t++;
            continue;
        }

        language_message_append(out, run, t - run);
        t += 3;
        run = t;

        used[filled - 1] = true;
        if (params[filled - 1].isTemplate)
            language_message_emit(out, params[filled - 1].text, true, params, count, used, expanding | (1u << filled));
        else
            language_message_emitParameter(out, filled, params, count, used, expanding | (1u << filled));
    }

    language_message_append(out, run, t - run);
    language_message_endParameter(out, start);
}

// Writes the text of a part: the placeholders of a translated text are filled with the parameters of the message
// (expanding: the parameters being written, a placeholder of a parameter in itself is not filled)
static void language_message_emit(language_message_output_t* out, const char* text, bool isTemplate,
    const language_message_part_t* params, int count, bool* used, unsigned int expanding)
{
    // Nine parameters that have each other's placeholders would be written almost a million times
    if (++language_message_emitted > LANGUAGE_MESSAGE_EMIT_MAX || out->truncated)
        return;

    const char* run = text;
    const char* t = text;

    while (*t) {
        if (isTemplate && t[0] == '&' && t[1] == '&' && t[2] >= '0' && t[2] <= '9') {
            language_message_append(out, run, t - run);

            int number = t[2] - '0';
            t += 3;
            run = t;

            // A placeholder without a parameter is removed ("&&1" of a hint string stays for the engine)
            if (number < 1 || number > count) {
                if (out->keepKey && number == 1)
                    language_message_append(out, "&&1", 3);
                continue;
            }

            used[number - 1] = true;
            if (expanding & (1u << number)) {
                if (out->keepKey && number == 1)
                    language_message_append(out, "&&1", 3);
                continue;
            }

            const language_message_part_t* param = &params[number - 1];
            if (param->isTemplate)
                language_message_emit(out, param->text, true, params, count, used, expanding | (1u << number));
            else
                language_message_emitParameter(out, number, params, count, used, expanding | (1u << number));
            continue;
        }
        t++;
    }

    language_message_append(out, run, t - run);
}

// Translates a message, from *input to its end (depth 0) or to the close marker of the nested message (depth 1+).
// False when a key is not found and errType is 1.
static bool language_message_render(const char** input, int depth, const char* pszMessageType, int32_t errType, language_message_output_t* out)
{
    language_message_part_t head = { "", false, false };
    language_message_part_t params[LANGUAGE_MESSAGE_PARAMS_MAX];
    int count = 0;
    bool first = true;

    const char* p = *input;
    while (*p) {
        unsigned char c = (unsigned char)*p;
        language_message_part_t part = { "", false, false };

        // The end of the nested message (a close marker of no nested message is skipped)
        if (c == LOCALIZATION_MARKER_CLOSE) {
            p++;
            if (depth > 0)
                break;
            continue;
        }

        if (c == LOCALIZATION_MARKER_OPEN) {
            // A nested message, translated on its own: one plain parameter
            p++;
            char nested[LOCALIZATION_MESSAGE_MAX];
            language_message_output_t nestedOut = { nested, sizeof(nested), 0, false, out->keepKey };
            nested[0] = '\0';

            if (depth + 1 >= LANGUAGE_MESSAGE_RENDER_DEPTH) {
                // Too deep: skipped to its end
                int level = 1;
                for (; *p && level > 0; p++) {
                    if ((unsigned char)*p == LOCALIZATION_MARKER_OPEN) level++;
                    else if ((unsigned char)*p == LOCALIZATION_MARKER_CLOSE) level--;
                }
            } else if (!language_message_render(&p, depth + 1, pszMessageType, errType, &nestedOut)) {
                return false;
            }

            part.text = language_message_store(nested);
            part.isTemplate = false;
            part.isNested = true;

        } else {
            // A key (the first part of a message is a key without a marker) or a plain text, up to the next marker
            bool localized = first;
            if (c == LOCALIZATION_MARKER_LOCALIZED) {
                localized = true;
                p++;
            } else if (c == LOCALIZATION_MARKER_PLAIN) {
                localized = false;
                p++;
            }

            const char* start = p;
            while (*p && !language_message_isMarker((unsigned char)*p))
                p++;

            char token[LOCALIZATION_MESSAGE_MAX];
            size_t len = (size_t)(p - start);
            if (len > sizeof(token) - 1)
                len = sizeof(token) - 1;
            memcpy(token, start, len);
            token[len] = '\0';

            if (localized && len > LANGUAGE_MESSAGE_KEY_MAX) {
                // Not a key, the original would return the same text. "UNLOCALIZED(...)" around it is longer than its buffer.
                part.text = language_message_store(token);
                part.isTemplate = true;
            } else if (localized) {
                // The original translates one key (with the warnings and "UNLOCALIZED(...)" of loc_warnings)
                const char* translated = SEH_LocalizeTextMessage(token, pszMessageType, errType);
                if (!translated)
                    return false;
                part.text = language_message_store(translated);
                part.isTemplate = true;
            } else {
                part.text = language_message_store(token);
                part.isTemplate = false;
            }
        }

        if (first)
            head = part;
        else if (count < LANGUAGE_MESSAGE_PARAMS_MAX)
            params[count++] = part;
        first = false;
    }
    *input = p;

    // The first part with the parameters in its placeholders, then the parameters that have no placeholder
    bool used[LANGUAGE_MESSAGE_PARAMS_MAX] = {};
    language_message_emit(out, head.text, head.isTemplate, params, count, used, 0);

    for (int i = 0; i < count; i++) {
        if (used[i])
            continue;
        used[i] = true;
        unsigned int expanding = i < 9 ? 1u << (i + 1) : 0; // only 1 .. 9 have a placeholder
        if (head.isTemplate && !params[i].isTemplate) {
            language_message_emitParameter(out, i + 1, params, count, used, expanding);
            continue;
        }
        language_message_emit(out, params[i].text, params[i].isTemplate, params, count, used, expanding);
    }

    language_message_finish(out);
    return true;
}

// Translates a message of a server since LOCALIZATION_PROTOCOL
static char* language_message_localizeCoD2x(const char* pszInputBuffer, const char* pszMessageType, int32_t errType, bool keepKey)
{
    language_message_bufferIndex = (language_message_bufferIndex + 1) % LANGUAGE_MESSAGE_BUFFERS;
    char* buffer = language_message_buffers[language_message_bufferIndex];
    buffer[0] = '\0';

    language_message_arenaUsed = 0;
    language_message_emitted = 0;
    language_message_output_t out = { buffer, sizeof(language_message_buffers[0]), 0, false, keepKey };

    const char* p = pszInputBuffer;
    if (!language_message_render(&p, 0, pszMessageType, errType, &out))
        return NULL;

    return buffer;
}

// SEH_LocalizeTextMessage of the texts of the server: the CoD2x way on servers since LOCALIZATION_PROTOCOL, else
// the original without the placeholders that got no parameter (keepKey: "&&1" stays, hint strings)
static char* language_message_translate(const char* pszInputBuffer, const char* pszMessageType, int32_t errType, bool keepKey)
{
    if (!pszInputBuffer)
        return NULL;

    // CoD2x: the CoD2x way (empty parameters, nested messages, placeholders by number). A CoD2x server does not send the
    // 0x16 (NOCOUNT) marker; one that sends it anyway must not push the client into the original SEH_LocalizeTextMessage,
    // which copies a plain part of the message into a stack buffer of 1024 bytes without a length check - a longer part
    // overwrites the stack and crashes the client. The marker is removed and the message is translated the CoD2x way.
    if (localization_isCoD2x()) {
        if (!strchr(pszInputBuffer, LOCALIZATION_MARKER_NOCOUNT))
            return language_message_localizeCoD2x(pszInputBuffer, pszMessageType, errType, keepKey);
        std::string message = pszInputBuffer;
        message.erase(std::remove(message.begin(), message.end(), (char)LOCALIZATION_MARKER_NOCOUNT), message.end());
        return language_message_localizeCoD2x(message.c_str(), pszMessageType, errType, keepKey);
    }
    // CoD2x: End

    // The original function on an older / vanilla server. It has the same stack overflow, so a message that is too long
    // for its buffer (only an abnormal one - a normal message is far shorter) is cut to a safe length first.
    char safe[LANGUAGE_MESSAGE_ORIGINAL_MAX];
    if (strlen(pszInputBuffer) >= sizeof(safe)) {
        size_t len = language_message_utf8Length(pszInputBuffer, sizeof(safe) - 1);
        memcpy(safe, pszInputBuffer, len);
        safe[len] = '\0';
        pszInputBuffer = safe;
    }

    // Call the original function
    char* ret = (char*)SEH_LocalizeTextMessage(pszInputBuffer, pszMessageType, errType);

    // CoD2x: placeholders without a parameter are not shown
    language_message_removeUnusedPlaceholders(ret, keepKey);
    // CoD2x: End

    return ret;
}

// 004ab700    char* SEH_LocalizeTextMessage(char* pszInputBuffer, char* pszMessageType, int32_t errType)
char* language_message_localize(const char* pszInputBuffer, const char* pszMessageType, int32_t errType)
{
    return language_message_translate(pszInputBuffer, pszMessageType, errType, false);
}

// language_message_localize of a hint string (setHintString): sub_4c5b90 fills every "&&1" of the translated text with
// the key bound to +activate (UI_ReplaceConversionString), so it is kept when the script gave no parameter for it.
// Also a "&&1" in a plain text ("Press &&1 to buy"), like vanilla. The other placeholders are removed everywhere, also in
// plain texts: UI_ReplaceConversionString has only one argument and crashes on them (NULL).
// 004ab700    char* SEH_LocalizeTextMessage(char* pszInputBuffer, char* pszMessageType, int32_t errType)
static char* language_message_localizeHint(const char* pszInputBuffer, const char* pszMessageType, int32_t errType)
{
    char* ret = language_message_translate(pszInputBuffer, pszMessageType, errType, true);
    language_message_removeUnusedPlaceholders(ret, true);
    return ret;
}

#if DEBUG
// Logs the hint string as it is drawn, when it changes (tests/test_language.py)
// 00539880    char* UI_ReplaceConversionString(char* sourceString, char* replaceString @ ecx)
static const char* language_message_UI_ReplaceConversionString_Win32(const char* sourceString)
{
    const char* replaceString;
    ASM( movr, replaceString, "ecx" );

    // Call the original function
    const char* text;
    ASM_CALL(RETURN(text), 0x00539880, 1, ECX(replaceString), PUSH(sourceString));

    static char last[LOCALIZATION_MESSAGE_MAX];
    if (strncmp(last, text, sizeof(last) - 1) != 0) {
        strncpy(last, text, sizeof(last) - 1);
        Com_DPrintf("hint string: %s\n", last);
    }
    return text;
}
#endif


// ======================================================================================================
// Where the texts are translated
// ======================================================================================================

// The value of the cvar of a menu item that shows a cvar, translated when it is a localized message.
// Called instead of Dvar_GetValue_String_Safe in Item_Text_Paint: the item copies the text, the original translates
// "@KEY", measures, wraps and draws it.
// 004375f0    char* Dvar_GetValue_String_Safe(char* name)
static const char* language_message_getItemDvarText(const char* name)
{
    const char* value = Dvar_GetValue_String_Safe(name);

    if (!localization_isCoD2x() || !localization_hasMarkers(value))
        return value;

    char* text = language_message_localize(value, "menu dvar text", 0);
    return text ? text : value;
}


// Replaces the key binding directives "[{+attack}]" of the text with the names of the keys bound to the command
// ("MOUSE1"), like ReplaceDirective of CG_TranslateHudElemMessage, for a text of up to size - 1 bytes
static void language_message_replaceKeyBindings(char* text, size_t size)
{
    size_t from = 0;
    for (;;) {
        char* start = strstr(text + from, "[{");
        if (!start)
            return;
        char* end = strstr(start, "}]");
        if (!end)
            return;
        size_t commandLen = (size_t)(end - start - 2);
        if (commandLen == 0 || commandLen > 255)
            return;

        char command[256];
        memcpy(command, start + 2, commandLen);
        command[commandLen] = '\0';

        char keyBinding[256];
        Controls_GetConfig();
        if (!CL_GetKeyBindingLocalizedString(command, keyBinding)) {
            strncpy(keyBinding, UI_SafeTranslateString("KEY_UNBOUND"), sizeof(keyBinding) - 1);
            keyBinding[sizeof(keyBinding) - 1] = '\0';
        }

        size_t keyLen = strlen(keyBinding);
        size_t textLen = strlen(text);
        size_t directiveLen = commandLen + 4;
        if (textLen - directiveLen + keyLen + 1 > size)
            return;

        size_t at = (size_t)(start - text);
        memmove(start + keyLen, start + directiveLen, textLen - at - directiveLen + 1);
        memcpy(start, keyBinding, keyLen);
        from = at + keyLen;
    }
}

// Copies the translated text into text (size bytes, cut at a whole UTF-8 letter), the key binding directives replaced
static void language_message_copyWithKeys(const char* translated, char* text, size_t size)
{
    if (!translated)
        translated = "";

    size_t len = strlen(translated);
    if (len > size - 1)
        len = language_message_utf8Length(translated, size - 1);
    memcpy(text, translated, len);
    text[len] = '\0';

    language_message_replaceKeyBindings(text, size);
}

void language_message_localizeWithKeys(const char* message, const char* messageType, char* text, size_t size)
{
    language_message_copyWithKeys(language_message_localize(message, messageType, 0), text, size);
}

std::string language_message_localizeText(const std::string& text, const char* messageType)
{
    if (text.empty() || (text[0] != LOCALIZATION_MARKER_LOCALIZED && text[0] != LOCALIZATION_MARKER_OPEN))
        return text;
    // Never the original: it copies a part of any length into 2048 bytes of the stack, and these texts are longer than a server command.
    // 0x16 is only for the original, our server does not send it.
    std::string message = text;
    message.erase(std::remove(message.begin(), message.end(), (char)LOCALIZATION_MARKER_NOCOUNT), message.end());
    const char* localized = language_message_localizeCoD2x(message.c_str(), messageType, 0, false);
    return localized ? localized : "";
}

// The rest of CG_TranslateHudElemMessage for a translated text: copied into text (size bytes) with the keys, its first
// 255 bytes (a whole letter) into hudElemString (256 bytes)
static void language_message_writeHudText(const char* translated, char* text, size_t size, char* hudElemString)
{
    language_message_copyWithKeys(translated, text, size);

    size_t shortLen = language_message_utf8Length(text, strnlen(text, 255));
    memcpy(hudElemString, text, shortLen);
    hudElemString[shortLen] = '\0';
}

// The game messages of CG_ServerCommand (iprintln, iprintlnbold, announcement): translated into a buffer of
// LOCALIZATION_MESSAGE_MAX bytes, CG_GameMessage / CG_BoldGameMessage below draw it. The original copies only a text of
// up to 255 bytes into hudElemString (else nothing). hudElemString gets the first 255 bytes.
// 004c0830    void CG_TranslateHudElemMessage(char* messageType @ eax, char* message @ ecx, char* hudElemString @ ebx)
static void CG_TranslateHudElemMessage(const char* messageType, const char* message, char* hudElemString)
{
    const char* translated = language_message_localize(message, messageType, 0);

    // CoD2x: the whole text (vanilla: up to 255 bytes), cut at a whole UTF-8 letter
    language_message_writeHudText(translated, language_message_gameMessage, sizeof(language_message_gameMessage), hudElemString);
    // CoD2x: End
}

void CG_TranslateHudElemMessage_Win32()
{
    const char* messageType;
    const char* message;
    char* hudElemString;
    ASM( movr, messageType, "eax" );
    ASM( movr, message, "ecx" );
    ASM( movr, hudElemString, "ebx" );
    CG_TranslateHudElemMessage(messageType, message, hudElemString);
}

// The game message of CG_ServerCommand: the text of CG_TranslateHudElemMessage above, not its 255 bytes
// 004bf650    void CG_GameMessage(char* msg @ ecx)
void CG_ServerCommand_CG_GameMessage_Win32()
{
    #if DEBUG
    Com_DPrintf("game message (%d bytes): %s\n", (int)strlen(language_message_gameMessage), language_message_gameMessage);
    #endif
    CG_GameMessage(language_message_gameMessage);
}

// 004bf770    void CG_BoldGameMessage(char* msg @ ecx)
void CG_ServerCommand_CG_BoldGameMessage_Win32()
{
    #if DEBUG
    Com_DPrintf("bold game message (%d bytes): %s\n", (int)strlen(language_message_gameMessage), language_message_gameMessage);
    #endif
    CG_BoldGameMessage(language_message_gameMessage);
}


// The texts of hud elements with parameters (setText(&"KEY", ...), gsc_hudelem.cpp): translated every frame, so the
// translation of each text is kept (per language of the texts; emptied when the client is not in game)
#define LANGUAGE_MESSAGE_HUD_CACHE      32

typedef struct language_message_hudCache_s
{
    char message[LOCALIZATION_MESSAGE_MAX];
    char translated[LOCALIZATION_MESSAGE_MAX];
    const char* language;
    unsigned int lastUse;
} language_message_hudCache_t;

static language_message_hudCache_t language_message_hudCache[LANGUAGE_MESSAGE_HUD_CACHE];
static unsigned int language_message_hudCacheUse = 0;

// The translation of the text of a hud element, from the cache or translated now. NULL when a key is not found.
static const char* language_message_localizeHudText(const char* message, const char* messageType)
{
    const char* language = language_getTextName();

    language_message_hudCache_t* oldest = &language_message_hudCache[0];
    for (int i = 0; i < LANGUAGE_MESSAGE_HUD_CACHE; i++) {
        language_message_hudCache_t* entry = &language_message_hudCache[i];
        if (entry->lastUse && entry->language == language && strcmp(entry->message, message) == 0) {
            entry->lastUse = ++language_message_hudCacheUse;
            return entry->translated;
        }
        if (entry->lastUse < oldest->lastUse)
            oldest = entry;
    }

    const char* translated = language_message_localize(message, messageType, 0);
    if (!translated || strlen(message) >= sizeof(oldest->message))
        return translated;

    strcpy(oldest->message, message);
    strncpy(oldest->translated, translated, sizeof(oldest->translated) - 1);
    oldest->translated[sizeof(oldest->translated) - 1] = '\0';
    oldest->language = language;
    oldest->lastUse = ++language_message_hudCacheUse;
    return oldest->translated;
}

// The text or the label of a hud element (CG_GetHudElemInfo): a text with parameters is translated like a game message
// (cut at a whole UTF-8 letter of 255 bytes, vanilla: not shown over 255 bytes), other texts by the original
// 004c0830    void CG_TranslateHudElemMessage(char* messageType @ eax, char* message @ ecx, char* hudElemString @ ebx)
static void CG_GetHudElemInfo_CG_TranslateHudElemMessage(const char* messageType, const char* message, char* hudElemString)
{
    // CoD2x: texts with parameters on servers since LOCALIZATION_PROTOCOL
    if (localization_isCoD2x() && localization_hasMarkers(message)) {
        char text[LOCALIZATION_MESSAGE_MAX];
        language_message_writeHudText(language_message_localizeHudText(message, messageType), text, sizeof(text), hudElemString);
        return;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004c0830, 0, EAX(messageType), ECX(message), EBX(hudElemString));
}

void CG_GetHudElemInfo_CG_TranslateHudElemMessage_Win32()
{
    const char* messageType;
    const char* message;
    char* hudElemString;
    ASM( movr, messageType, "eax" );
    ASM( movr, message, "ecx" );
    ASM( movr, hudElemString, "ebx" );
    CG_GetHudElemInfo_CG_TranslateHudElemMessage(messageType, message, hudElemString);
}

// The text of a hud element (setText) into hudElemString: the localized string of the index, translated. Name unknown
// (Binary Ninja name), a tail call of CG_TranslateHudElemMessage.
// 004c08a0    void sub_4c08a0(int32_t text @ eax, char* hudElemString @ ebx)
static void sub_4c08a0(int text, char* hudElemString)
{
    if (!text)
        return;

    // CoD2x: a text with parameters is translated by CoD2x
    CG_GetHudElemInfo_CG_TranslateHudElemMessage("hudelem string", CL_GetConfigString(CS_LOCALIZED_STRINGS + text), hudElemString);
    // CoD2x: End
}

void sub_4c08a0_Win32()
{
    int text;
    char* hudElemString;
    ASM( movr, text, "eax" );
    ASM( movr, hudElemString, "ebx" );
    sub_4c08a0(text, hudElemString);
}

/** Called every frame. The translations of the hud texts are kept only while in game (a server change, the .str files of a mod). */
void language_message_frame()
{
    if (clientState != CLIENT_STATE_ACTIVE && language_message_hudCacheUse) {
        memset(language_message_hudCache, 0, sizeof(language_message_hudCache));
        language_message_hudCacheUse = 0;
    }
}


// The reason of the disconnect message of the server ('w' command), the text after "Server disconnected - ":
// a kick with a localized message is translated the CoD2x way
// 004ab560    char* SEH_SafeTranslateString(char* pszReference @ esi)
static const char* CL_GetServerCommand_SEH_SafeTranslateString(const char* pszReference)
{
    // CoD2x: a localized message (kick(id, &"KEY", ...))
    if (localization_isCoD2x() && localization_hasMarkers(pszReference)) {
        const char* text = language_message_localize(pszReference, "disconnect reason", 0);
        if (text)
            return text;
    }
    // CoD2x: End

    // Call the original function
    return SEH_SafeTranslateString(pszReference);
}

const char* CL_GetServerCommand_SEH_SafeTranslateString_Win32()
{
    const char* pszReference;
    ASM( movr, pszReference, "esi" );
    return CL_GetServerCommand_SEH_SafeTranslateString(pszReference);
}


// ======================================================================================================
// "@KEY" and "@7"
// ======================================================================================================

static char UI_SafeTranslateString_buffer[1024]; // the engine's buffer 0x019a7100 of a reference that is not found

// The text of a localization reference ("MENU_OPTIONS" of "@MENU_OPTIONS"), the reference itself when it is not found.
// 00539770    char* UI_SafeTranslateString(char* reference @ eax)
static const char* UI_SafeTranslateString(const char* reference)
{
    // CoD2x: "@" followed by a digit is a text code ("@7", text.cpp), not a key. The callers check the '@' and translate
    // the text after it ("@7text" -> "7text"), the text is given back with its '@'.
    if (reference[0] >= '0' && reference[0] <= '9' && reference[-1] == '@')
        return reference - 1;
    // CoD2x: End

    const char* name = reference;
    if ((unsigned char)name[0] != LOCALIZATION_MARKER_PLAIN) {
        const char* result;
        if (!loc_translate || !loc_translate->value.boolean || !name[0] || !name[1])
            result = name;
        else
            result = SEH_StringEd_GetString(name);
        if (result)
            return result;
    } else {
        name++; // a plain text is not translated
    }

    if (!loc_warnings->value.boolean) {
        strncpy(UI_SafeTranslateString_buffer, name, sizeof(UI_SafeTranslateString_buffer) - 1);
        UI_SafeTranslateString_buffer[sizeof(UI_SafeTranslateString_buffer) - 1] = '\0';
        return UI_SafeTranslateString_buffer;
    }

    if (!loc_warningsAsErrors->value.boolean)
        Com_Printf("^3WARNING: Could not translate string \"%s\"\n", name);
    else
        Com_Error(ERR_LOCALIZATION, "Could not translate string \"%s\"", name);

    snprintf(UI_SafeTranslateString_buffer, sizeof(UI_SafeTranslateString_buffer), "^1UNLOCALIZED(^7%s^1)^7", name);
    return UI_SafeTranslateString_buffer;
}

const char* UI_SafeTranslateString_Win32()
{
    const char* reference;
    ASM( movr, reference, "eax" );
    return UI_SafeTranslateString(reference);
}


/** Called before the entry point is called. Used to patch the memory. */
void language_message_patch()
{
    // Texts of the server translated on the client (the chat: CG_ServerCommand_SEH_LocalizeTextMessage in text.cpp)
    patch_call(0x004c0838, (unsigned int)language_message_localize); // CG_TranslateHudElemMessage - CG_PriorityCenterPrint,
                                                                     // hud element strings (sub_4c08a0, CG_GetHudElemInfo)
    patch_call(0x004c5bf1, (unsigned int)language_message_localizeHint); // sub_4c5b90 - hint string (setHintString)
    #if DEBUG
    patch_call(0x004c5bfb, (unsigned int)language_message_UI_ReplaceConversionString_Win32);
    #endif
    patch_call(0x004cbae8, (unsigned int)language_message_localize); // CG_DrawFollow - "Following <name>"
    patch_call(0x004c0b57, (unsigned int)language_message_localize); // sub_4c0b00 - vote string
    patch_call(0x004d0be1, (unsigned int)language_message_localize); // sub_4d0b70 - vote string

    // Game messages of CG_ServerCommand longer than 255 bytes
    patch_call(0x004d1c1e, (unsigned int)CG_TranslateHudElemMessage_Win32);         // announcement
    patch_call(0x004d1c25, (unsigned int)CG_ServerCommand_CG_BoldGameMessage_Win32);
    patch_call(0x004d1c5b, (unsigned int)CG_TranslateHudElemMessage_Win32);         // game message
    patch_call(0x004d1c62, (unsigned int)CG_ServerCommand_CG_GameMessage_Win32);
    patch_call(0x004d1c89, (unsigned int)CG_TranslateHudElemMessage_Win32);         // bold game message
    patch_call(0x004d1c90, (unsigned int)CG_ServerCommand_CG_BoldGameMessage_Win32);

    // Texts of hud elements with parameters
    patch_jump(0x004c08a0, (unsigned int)sub_4c08a0_Win32);                                         // text (CG_GetHudElemInfo)
    patch_call(0x004dd611, (unsigned int)CG_GetHudElemInfo_CG_TranslateHudElemMessage_Win32);       // CG_GetHudElemInfo - label

    // Disconnect reason of the server
    patch_call(0x00401937, (unsigned int)CL_GetServerCommand_SEH_SafeTranslateString_Win32); // CL_GetServerCommand 'w'

    // Menu items that show a cvar
    patch_call(0x0053fa74, (unsigned int)language_message_getItemDvarText); // Item_Text_Paint

    // "@KEY" and "@7"
    patch_jump(0x00539770, (unsigned int)UI_SafeTranslateString_Win32);
}
