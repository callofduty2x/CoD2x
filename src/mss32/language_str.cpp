/*
 * Translations - the .str files in the folder "localizedstrings" of all IWDs.
 *
 * How the game works: every file is loaded (SE_LoadLanguage), but CStringEdPackage::ParseLine does not check the
 * language of a "LANG_xxx" line - every line overwrites the string, the last one wins. The game is fine with it, because
 * its files have LANG_ENGLISH and the one language of the install. A mod can not have more languages in one file.
 * Of the files with the same name only the first one in the search path is loaded (FS_ReadFile): a mod, zPAM or the
 * localized IWDs of the install in front of the CoD2x language IWD replace its file with all its languages.
 *
 * What CoD2x changes:
 *   - only the LANG_ line of the language of the texts is loaded (LANG_ENGLISH when the string has no translation to
 *     it). A mod can have all languages in one file, every player sees his own (SE_LoadFileData).
 *   - a string the loaded file does not have in the language of the texts is taken from the file with the same name of
 *     the CoD2x language IWD - only when the English text is the same in both files, so a string changed by a mod stays
 *     as the mod has it. The files of zPAM, of mods and of an install in another language are English for the other
 *     languages; with this their unchanged strings are translated.
 *   - files in UTF-8 (with or without BOM): kept as UTF-8 for the UTF-8 texts (charset.cpp), else converted to the code
 *     page of the fonts of the player (asian, thai; a character the code page does not have becomes '?'). Files in a
 *     code page (the game, older mods) are loaded as before.
 */

#include "language_internal.h"

#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "shared.h"
#include "charset.h"
#include "language.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_file.h"
#include "../shared/cod2_shared.h"


// Line of a .str file
struct languageStrText_t {
    char* start;        // the first character behind the spaces
    char* end;          // the end of the text, without the spaces and the line break
    char* next;         // the next line, NULL after the last one
};

// LANG_ line of a .str file
struct languageStrLine_t {
    char* keyword;      // "LANG_..." in the file buffer
    char* end;          // the end of the line (languageStrText_t)
    const char* value;  // the text behind the keyword, with its quotes
    size_t valueLen;
    bool current;       // the language of the player
    bool english;
    bool same;          // the value is "#same" (= the english text)
};

// String of a .str file of the CoD2x language IWD
struct languageStrCoD2xString_t {
    const char* reference;
    size_t referenceLen;
    const char* english;    // the value of its LANG_ENGLISH line, NULL if it has none
    size_t englishLen;
    const char* line;       // its LANG_ line of the language of the player, NULL if it has none
    size_t lineLen;
};

// Strings of a .str file of the CoD2x language IWD
struct languageStrCoD2xFile_t {
    std::vector<languageStrCoD2xString_t> strings;
    size_t next;            // where the search starts: the files have their strings in the same order
};

// LANG_ENGLISH line of the loaded file that is replaced by the line of the CoD2x language IWD
struct languageStrFill_t {
    const char* line;
    const char* lineEnd;
    const char* fill;
    size_t fillLen;
};

#define LANGUAGE_STR_MAX_LINES 64 // LANG_ lines of one REFERENCE, the files of the CoD2x language IWD have 22 languages

static languageStrText_t language_str_getLine(char* line)
{
    languageStrText_t text;
    char* end = strchr(line, '\n');
    text.next = end ? end + 1 : NULL;
    if (!end)
        end = line + strlen(line);

    text.start = line;
    while (*text.start == ' ' || *text.start == '\t')
        text.start++;
    while (end > text.start && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
        end--;
    text.end = end;
    return text;
}

// The first space or tab of the text
static char* language_str_findSpace(char* text, char* end)
{
    while (text < end && *text != ' ' && *text != '\t')
        text++;
    return text;
}

static char* language_str_skipSpaces(char* text, char* end)
{
    while (text < end && (*text == ' ' || *text == '\t'))
        text++;
    return text;
}

// True if the line starts with the keyword (REFERENCE, ENDMARKER)
static bool language_str_isKeyword(const languageStrText_t& text, const char* keyword)
{
    return I_strnicmp(text.start, keyword, (int)strlen(keyword)) == 0;
}

// Reads a LANG_ line, false if the line is another one. currentName is the language of the player.
static bool language_str_getLangLine(const languageStrText_t& text, const char* currentName, languageStrLine_t* line)
{
    if (I_strnicmp(text.start, "LANG_", 5) != 0)
        return false;

    char* lang = text.start + 5;
    char* langEnd = language_str_findSpace(lang, text.end);
    size_t langLen = langEnd - lang;
    char* value = language_str_skipSpaces(langEnd, text.end);

    line->keyword = text.start;
    line->end = text.end;
    line->value = value;
    line->valueLen = text.end - value;
    line->current = langLen == strlen(currentName) && I_strnicmp(lang, currentName, (int)langLen) == 0;
    line->english = langLen == 7 && I_strnicmp(lang, "english", 7) == 0;
    line->same = I_strnicmp(value, "\"#same\"", 7) == 0;
    return true;
}

// Disables a line, the parser reads "//" as a comment (CStringEdPackage::ReadLine removes it, an empty line is skipped)
static void language_str_disableLine(char* keyword)
{
    keyword[0] = '/';
    keyword[1] = '/';
}

// Keeps one LANG_ line of a REFERENCE: the language of the player, else english, else all of them (vanilla).
// Returns the line that is kept, -1 for all of them.
static int language_str_filterReference(languageStrLine_t* lines, int count)
{
    int keep = -1;
    for (int i = 0; i < count; i++) {
        if (lines[i].current && !lines[i].same) {
            keep = i;
            break;
        }
    }
    if (keep < 0) {
        for (int i = 0; i < count; i++) {
            if (lines[i].english) {
                keep = i;
                break;
            }
        }
    }
    if (keep < 0)
        return -1;

    for (int i = 0; i < count; i++) {
        if (i != keep)
            language_str_disableLine(lines[i].keyword);
    }
    return keep;
}

// Lists the strings of a .str file of the CoD2x language IWD. They point into the buffer.
static void language_str_readCoD2xFile(char* buffer, const char* currentName, languageStrCoD2xFile_t* file)
{
    file->next = 0;
    for (char* pos = buffer; pos && *pos; ) {
        languageStrText_t text = language_str_getLine(pos);
        languageStrLine_t line;

        if (language_str_isKeyword(text, "REFERENCE")) {
            languageStrCoD2xString_t string = {};
            string.reference = language_str_skipSpaces(language_str_findSpace(text.start, text.end), text.end);
            string.referenceLen = text.end - string.reference;
            file->strings.push_back(string);

        } else if (!file->strings.empty() && language_str_getLangLine(text, currentName, &line)) {
            languageStrCoD2xString_t& string = file->strings.back();
            if (line.english) {
                string.english = line.value;
                string.englishLen = line.valueLen;
            }
            if (line.current && !line.same) {
                string.line = line.keyword;
                string.lineLen = line.end - line.keyword;
            }
        }

        pos = text.next;
    }
}

static const languageStrCoD2xString_t* language_str_findCoD2xString(languageStrCoD2xFile_t* file, const char* reference, size_t referenceLen)
{
    size_t count = file->strings.size();
    for (size_t n = 0; n < count; n++) {
        size_t i = (file->next + n) % count;
        const languageStrCoD2xString_t& string = file->strings[i];
        if (string.referenceLen == referenceLen && I_strnicmp(string.reference, reference, (int)referenceLen) == 0) {
            file->next = i + 1;
            return &string;
        }
    }
    return NULL;
}

// A string that stayed English (kept is its LANG_ENGLISH line) gets the translation of the CoD2x language IWD - only
// if the English text is the same there: a text changed by the mod is another string, its translation would be wrong.
static void language_str_fillReference(const languageStrLine_t& kept, const char* reference, size_t referenceLen,
                                       languageStrCoD2xFile_t* cod2x, std::vector<languageStrFill_t>& fills)
{
    const languageStrCoD2xString_t* string = language_str_findCoD2xString(cod2x, reference, referenceLen);
    if (!string || !string->line || !string->english)
        return;
    if (string->englishLen != kept.valueLen || memcmp(string->english, kept.value, kept.valueLen) != 0)
        return;

    languageStrFill_t fill = { kept.keyword, kept.end, string->line, string->lineLen };
    fills.push_back(fill);
}

// Removes the LANG_ lines of other languages from a .str file, so ParseLine sets each string only once.
// cod2x: the same file of the CoD2x language IWD (NULL = none), the lines to take from it are added to fills (in the
// order of the file).
static void language_str_filterStrFile(char* buffer, const char* currentName, languageStrCoD2xFile_t* cod2x, std::vector<languageStrFill_t>& fills)
{
    languageStrLine_t lines[LANGUAGE_STR_MAX_LINES];
    int count = 0;
    const char* reference = NULL;
    size_t referenceLen = 0;

    auto finishReference = [&]() {
        int keep = language_str_filterReference(lines, count);
        bool translated = keep >= 0 && lines[keep].current && !lines[keep].same;
        if (keep >= 0 && !translated && cod2x && reference)
            language_str_fillReference(lines[keep], reference, referenceLen, cod2x, fills);
        count = 0;
    };

    for (char* pos = buffer; pos && *pos; ) {
        languageStrText_t text = language_str_getLine(pos);
        bool isReference = language_str_isKeyword(text, "REFERENCE");

        if (isReference || language_str_isKeyword(text, "ENDMARKER")) {
            finishReference();
            reference = NULL;
            if (isReference) {
                reference = language_str_skipSpaces(language_str_findSpace(text.start, text.end), text.end);
                referenceLen = text.end - reference;
            }

        } else if (count < LANGUAGE_STR_MAX_LINES && language_str_getLangLine(text, currentName, &lines[count])) {
            count++;
        }

        pos = text.next;
    }

    finishReference();
}

// The file with the lines of the CoD2x language IWD in place of its own
static std::string language_str_applyFills(const char* buffer, int len, const std::vector<languageStrFill_t>& fills)
{
    std::string text;
    const char* pos = buffer;
    for (const languageStrFill_t& fill : fills) {
        text.append(pos, fill.line - pos);
        text.append(fill.fill, fill.fillLen);
        pos = fill.lineEnd;
    }
    text.append(pos, buffer + len - pos);
    return text;
}

// Removes the UTF-8 BOM from the start of the file, true if it had one
static bool language_str_removeBom(char* buffer, int* len)
{
    if (*len < 3 || memcmp(buffer, "\xEF\xBB\xBF", 3) != 0)
        return false;
    memmove(buffer, buffer + 3, *len - 3 + 1);
    *len -= 3;
    return true;
}

// True if the text has a byte above ASCII
static bool language_str_hasNonAscii(const char* text, int len)
{
    for (int i = 0; i < len; i++) {
        if ((uint8_t)text[i] >= 0x80)
            return true;
    }
    return false;
}

// Converts a UTF-8 .str file to the code page of the fonts of the player, in place. A character the code page does not
// have becomes '?'. Every character takes the same or fewer bytes in the code page than in UTF-8 (1-2 bytes vs 2-4),
// so the text fits into the buffer. Returns the new length.
// A file is UTF-8 if it started with the UTF-8 BOM (hasBom, removed before), or it has non-ASCII bytes that are all
// valid UTF-8. The files of the game and of older mods are in the code page of their language (cp1252, ...), such text
// is practically never valid UTF-8 (an accented letter would have to be followed by exactly the right symbols); they
// are returned unchanged.
static int language_str_convertUtf8StrFile(char* buffer, int len, bool hasBom)
{
    if (len <= 0 || (!hasBom && !language_str_hasNonAscii(buffer, len)))
        return len; // ASCII only, the same in every code page

    // One validating pass (UTF-16 units never outnumber the UTF-8 bytes); a file that is not UTF-8 fails here
    wchar_t* wide = (wchar_t*)malloc(len * sizeof(wchar_t));
    int wideLen = wide ? MultiByteToWideChar(CP_UTF8, hasBom ? 0 : MB_ERR_INVALID_CHARS, buffer, len, wide, len) : 0;
    if (wideLen > 0) {
        // No font of the game has the no-break space (U+00A0, before French punctuation): a normal space
        for (int i = 0; i < wideLen; i++) {
            if (wide[i] == 0x00A0)
                wide[i] = L' ';
        }
        // wide is a copy, the code page text can be written over the buffer
        UINT codePage = language_getTextCodePage();
        int convertedLen = WideCharToMultiByte(codePage, 0, wide, wideLen, buffer, len, "?", NULL);
        if (convertedLen > 0) {
            buffer[convertedLen] = '\0';
            len = convertedLen;
        }
    }

    free(wide);
    return len;
}

// The text of a .str file as the game draws it: without the BOM; a UTF-8 file is kept as UTF-8 for the UTF-8 texts,
// else converted to the code page of the player. In place, returns the new length.
static int language_str_convertStrFile(char* text, int len)
{
    bool hasBom = language_str_removeBom(text, &len);
    if (!charset_isUtf8())
        len = language_str_convertUtf8StrFile(text, len, hasBom);
    return len;
}

// Changes a loaded .str file (the buffer of FS_ReadFile) to what the player gets: only his language, the strings the
// file does not have in his language from the CoD2x language IWD. Returns the new length, the buffer may be a new one.
static int language_str_loadStrFile(const char* fileName, void** buffer, int len)
{
    char* text = (char*)*buffer;
    if (!loc_language)
        return language_str_convertStrFile(text, len);

    const char* currentName = language_getTextName();

    // The same file of the CoD2x language IWD, when the loaded file is another one (of a mod, of zPAM, of the install).
    // English is in every file.
    void* cod2xBuffer = NULL;
    languageStrCoD2xFile_t cod2x;
    bool hasCoD2x = false;
    if (I_strnicmp(currentName, "english", 8) != 0) {
        int cod2xLen = language_assets_readCoD2xFile(fileName, &cod2xBuffer);
        if (cod2xLen > 0 && cod2xBuffer && (cod2xLen != len || memcmp(cod2xBuffer, text, len) != 0)) {
            language_str_convertStrFile((char*)cod2xBuffer, cod2xLen);
            language_str_readCoD2xFile((char*)cod2xBuffer, currentName, &cod2x);
            hasCoD2x = true;
        }
    }

    // Converted before the lines of the CoD2x language IWD are put in, they are converted already
    len = language_str_convertStrFile(text, len);

    std::vector<languageStrFill_t> fills;
    language_str_filterStrFile(text, currentName, hasCoD2x ? &cod2x : NULL, fills);

    std::string filled;
    if (!fills.empty())
        filled = language_str_applyFills(text, len, fills);

    // The buffers are freed in the reverse order (Hunk_AllocateTempMemory)
    if (cod2xBuffer)
        FS_FreeFile(cod2xBuffer);

    if (!fills.empty()) {
        // The text is longer: a new buffer in place of the one of FS_ReadFile, the caller frees it with FS_FreeFile
        FS_FreeFile(text);
        len = (int)filled.size();
        text = (char*)Hunk_AllocateTempMemory(len + 1);
        fs_loadStack++;
        memcpy(text, filled.c_str(), len + 1);
        *buffer = text;
    }
    return len;
}

// SE_LoadFileData (a function in the Mac build) is inlined in the Windows build: SE_Load calls FS_ReadFile directly.
// This hook replaces that call. Returns the length of the file, or -1.
// 004ad1b0    char* SE_Load(char* fileName @ esi, uint8_t forceEnglish)
static int SE_LoadFileData(const char* fileName, void** buffer)
{
    int len = FS_ReadFile(fileName, buffer);

    // CoD2x: only the language of the player is loaded from the file, the strings it does not have in his language
    // from the CoD2x language IWD; a UTF-8 file is kept as UTF-8 for the UTF-8 texts, else converted to his code page
    if (len > 0 && buffer && *buffer)
        len = language_str_loadStrFile(fileName, buffer, len);
    // CoD2x: End

    return len;
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called before the entry point is called. Used to patch the memory. */
void language_str_patch() {
    patch_call(0x004ad1c4, (unsigned int)SE_LoadFileData); // SE_Load
}
