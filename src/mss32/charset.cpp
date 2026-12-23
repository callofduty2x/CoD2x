/*
 * Texts in UTF-8 - the characters the renderer draws and the typed characters.
 *
 * Vanilla is an ANSI program: a text is bytes, drawn with the fonts of the language - one Windows code page
 * (cp1250 czech / polish / hungarian, cp1251 russian, cp1252 western, cp1254 turkish, ...). Windows types the
 * characters in the code page of the keyboard layout (WM_CHAR of an ANSI window), the server passes the bytes of
 * a chat message on unchanged, and every player draws them with his fonts - "žluťoučký" of a czech player is
 * "žlu?ouèký" for a german one and "ћluќouиkэ" for a russian one.
 *
 * CoD2x texts are UTF-8 for every language of the unified fonts (fonts/<font style>: every letter of cp1250, cp1251, cp1252
 * and cp1254, Greek, symbols and emoji; one per font style): the .str files, typing, the chat. A byte that is not UTF-8
 * (texts of vanilla players and servers, older mods, old configs) is a character of the code page of the texts, so it
 * is drawn as vanilla draws it.
 * The asian languages (two bytes per character) and thai keep the fonts and the code page of their language: the typed
 * characters and the UTF-8 of the received chat messages are converted to it.
 *
 * The other parts: chat.cpp (the chat messages in UTF-8), editfield.cpp (the edit fields with whole UTF-8 characters).
 */

#include "charset.h"

#include <windows.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "charset_extra.h"
#include "chat.h"
#include "drawing.h"
#include "language.h"


// ======================================================================================================
// Code pages
// ======================================================================================================

/** True if the texts of a language with the code page are UTF-8, drawn with the unified fonts (font.cpp) */
bool charset_isUtf8CodePage(unsigned int codePage)
{
    return codePage == 1250 || codePage == 1251 || codePage == 1252 || codePage == 1254;
}

/** True if the texts are UTF-8, drawn with the unified fonts (every language except the asian ones and thai) */
bool charset_isUtf8()
{
    return charset_isUtf8CodePage(language_getTextCodePage());
}

// Code page of WM_CHAR: the ANSI code page of the language of the keyboard layout. The layout is its KLID ("00000405" =
// Czech, "00010405" Czech QWERTY), not the input language: the input language English (United States) with the Czech
// keyboard (HKL 0x04050409) types "č" as 0xE8 of cp1250, not of the cp1252 of English. The input language is used when
// the KLID can not be read.
static UINT charset_getKeyboardCodePage()
{
    char layoutName[KL_NAMELENGTH];
    LANGID language = 0;
    if (GetKeyboardLayoutNameA(layoutName))
        language = LOWORD(strtoul(layoutName, NULL, 16));
    if (!language)
        language = LOWORD((UINT_PTR)GetKeyboardLayout(0));
    LCID lcid = MAKELCID(language, SORT_DEFAULT);
    UINT codePage = 0;
    if (!GetLocaleInfoA(lcid, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER, (LPSTR)&codePage, sizeof(codePage)) || codePage == 0)
        return GetACP();
    return codePage;
}

// True if every character of the code page is one byte (not korean, japanese, chinese)
static bool charset_isSingleByte(UINT codePage)
{
    CPINFO info;
    return GetCPInfo(codePage, &info) && info.MaxCharSize == 1;
}

// Latin letters of the Cyrillic letters U+0410 .. U+044F (А .. я), russian transliteration
static const char* const charset_cyrillic[64] = {
    "A", "B", "V", "G", "D", "E", "Zh", "Z", "I", "Y", "K", "L", "M", "N", "O", "P",
    "R", "S", "T", "U", "F", "Kh", "Ts", "Ch", "Sh", "Shch", "", "Y", "'", "E", "Yu", "Ya",
    "a", "b", "v", "g", "d", "e", "zh", "z", "i", "y", "k", "l", "m", "n", "o", "p",
    "r", "s", "t", "u", "f", "kh", "ts", "ch", "sh", "shch", "", "y", "'", "e", "yu", "ya",
};

// Latin letters of a Cyrillic letter, NULL if c is not one
static const char* charset_transliterateCyrillic(wchar_t c)
{
    if (c >= 0x0410 && c <= 0x044F) return charset_cyrillic[c - 0x0410];
    switch (c) {
        case 0x0401: return "Yo";  case 0x0451: return "yo";    // Ё ё
        case 0x0404: return "Ye";  case 0x0454: return "ye";    // Є є (ukrainian)
        case 0x0406: return "I";   case 0x0456: return "i";     // І і
        case 0x0407: return "Yi";  case 0x0457: return "yi";    // Ї ї
        case 0x040E: return "U";   case 0x045E: return "u";     // Ў ў (belarusian)
        case 0x0490: return "G";   case 0x0491: return "g";     // Ґ ґ
        case 0x0402: return "Dj";  case 0x0452: return "dj";    // Ђ ђ (serbian)
        case 0x0403: return "G";   case 0x0453: return "g";     // Ѓ ѓ (macedonian)
        case 0x0405: return "Dz";  case 0x0455: return "dz";    // Ѕ ѕ (macedonian)
        case 0x0408: return "J";   case 0x0458: return "j";     // Ј ј
        case 0x0409: return "Lj";  case 0x0459: return "lj";    // Љ љ
        case 0x040A: return "Nj";  case 0x045A: return "nj";    // Њ њ
        case 0x040B: return "C";   case 0x045B: return "c";     // Ћ ћ
        case 0x040C: return "K";   case 0x045C: return "k";     // Ќ ќ
        case 0x040F: return "Dz";  case 0x045F: return "dz";    // Џ џ
    }
    return NULL;
}

// Latin letters of the Greek letters U+0391 .. U+03C9 (Α .. ω), ELOT 743
static const char* const charset_greek[57] = {
    "A", "V", "G", "D", "E", "Z", "I", "Th", "I", "K", "L", "M", "N", "X", "O", "P", "R", NULL, "S", "T", "Y", "F", "Ch", "Ps", "O",
    NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    "a", "v", "g", "d", "e", "z", "i", "th", "i", "k", "l", "m", "n", "x", "o", "p", "r", "s", "s", "t", "y", "f", "ch", "ps", "o",
};

// Latin letters of a Greek letter without its accent, NULL if c is not one
static const char* charset_transliterateGreek(wchar_t c)
{
    return c >= 0x0391 && c <= 0x03C9 ? charset_greek[c - 0x0391] : NULL;
}

// ASCII of punctuation and symbols that some fonts do not have (the CoD4 fonts have nothing at 0x80 - 0x9F, the polish
// fonts have boxes), NULL if c is not one
static const char* charset_transliterateSymbol(wchar_t c)
{
    switch (c) {
        case 0x2018: case 0x2019: case 0x201A: return "'";                                    // ‘ ’ ‚
        case 0x201C: case 0x201D: case 0x201E: return "\"";                                   // “ ” „
        case 0x2039: return "<";                                                              // ‹
        case 0x203A: return ">";                                                              // ›
        case 0x2026: return "...";                                                          // …
        case 0x2013: case 0x2014: return "-";                                                 // – —
        case 0x2020: case 0x2021: return "+";                                                 // † ‡
        case 0x2022: return "*";                                                              // •
        case 0x2030: return "%";                                                              // ‰
        case 0xFF05: return "%";                                                              // ％ the '%' of a chat message (shared_replacePercentSigns)
        case 0x20AC: return "EUR";                                                            // €
        case 0x2122: return "TM";                                                             // ™
        case 0x2116: return "No";                                                             // №
        case 0x0192: return "f";                                                              // ƒ
        case 0x02C6: return "^";                                                              // ˆ
        case 0x02DC: return "~";                                                              // ˜
        case 0x00A1: return "!";                                                              // ¡
        case 0x2190: return "<-";                                                             // ←
        case 0x2192: return "->";                                                             // →
        case 0x2260: return "!=";                                                             // ≠
        case 0x2264: return "<=";                                                             // ≤
        case 0x2265: return ">=";                                                             // ≥
        case 0x2248: return "~";                                                              // ≈
    }
    return NULL;
}

// ASCII letters of a Latin letter without a decomposition (ß, ı, ł, ...), NULL if c is not one
static const char* charset_transliterateLatin(wchar_t c)
{
    switch (c) {
        case 0x00DF: return "ss";                               // ß
        case 0x00C6: return "AE";  case 0x00E6: return "ae";    // Æ æ
        case 0x0152: return "OE";  case 0x0153: return "oe";    // Œ œ
        case 0x00D8: return "O";   case 0x00F8: return "o";     // Ø ø
        case 0x0110: return "D";   case 0x0111: return "d";     // Đ đ
        case 0x0141: return "L";   case 0x0142: return "l";     // Ł ł
        case 0x0131: return "i";                                // ı
        case 0x00D0: return "D";   case 0x00F0: return "d";     // Ð ð
        case 0x00DE: return "Th";  case 0x00FE: return "th";    // Þ þ
    }
    return NULL;
}

// Bytes of the character in the code page into out if the code page has it, else 0. No best fit of Windows: it maps
// characters to look-alikes with another meaning (∞ -> 8, → -> ›).
static int charset_encode(wchar_t c, UINT codePage, char* out, int size)
{
    BOOL usedDefault = FALSE;
    int len = WideCharToMultiByte(codePage, WC_NO_BEST_FIT_CHARS, &c, 1, out, size, NULL, &usedDefault);
    if (len <= 0 || usedDefault)
        return 0;
    return len;
}

// ASCII letters of a character (Cyrillic, Greek, special Latin letters, punctuation), NULL if it has none
static const char* charset_transliterate(wchar_t c)
{
    const char* text = charset_transliterateCyrillic(c);
    if (!text) text = charset_transliterateGreek(c);
    if (!text) text = charset_transliterateLatin(c);
    if (!text) text = charset_transliterateSymbol(c);
    return text;
}

/** Writes the character c in the code page into out (no terminating zero), returns the count of bytes (0 for a letter
 *  transliterated to nothing, like the hard sign ъ), -1 if it does not fit into size. A character the code page does not
 *  have is the nearest one: the letter without its accent (ť -> t in cp1252), else the transliteration of the character
 *  or of its letter without the accent (Cyrillic, Greek, ß, “ -> "), else '?' (also the characters above U+FFFF). */
int charset_fromUnicode(uint32_t codePoint, unsigned int codePage, char* out, int size)
{
    wchar_t c = codePoint > 0xFFFF ? L'?' : (wchar_t)codePoint;
    char bytes[8];
    int len = charset_encode(c, codePage, bytes, sizeof(bytes));
    const char* text = bytes;
    if (!len) {
        // The letter without its accent: the decomposition starts with the base letter (ü = u + ¨, ё = е + ¨)
        wchar_t decomposed[8];
        int count = FoldStringW(MAP_COMPOSITE, &c, 1, decomposed, 8);
        // Not with an overlay (≠ = '=' + U+0338): that is another character, not an accent
        bool overlay = count > 1 && decomposed[1] >= 0x0334 && decomposed[1] <= 0x0338;
        wchar_t base = count > 1 && !overlay ? decomposed[0] : c;
        if (base != c)
            len = charset_encode(base, codePage, bytes, sizeof(bytes));
        if (!len) {
            text = charset_transliterate(c);
            if (!text) text = charset_transliterate(base);
            if (!text) text = "?";
            len = (int)strlen(text);
        }
    }
    if (len > size)
        return -1;
    memcpy(out, text, len);
    return len;
}

/** UTF-8 of the code point into out, returns the count of bytes, 0 if it does not fit into size */
int charset_writeUtf8(uint32_t c, char* out, int size)
{
    int len = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    if (len > size)
        return 0;
    if (len == 1) {
        out[0] = (char)c;
        return 1;
    }
    for (int i = len - 1; i > 0; i--, c >>= 6)
        out[i] = (char)(0x80 | (c & 0x3F));
    out[0] = (char)((len == 2 ? 0xC0 : len == 3 ? 0xE0 : 0xF0) | c);
    return len;
}

/** Length of the UTF-8 sequence at text (2 - 4), 1 if it is not one (ASCII or a byte of a code page) */
int charset_getUtf8Length(const char* text)
{
    uint32_t c;
    int len = (uint8_t)text[0] >= 0x80 ? shared_readUtf8((const uint8_t*)text, &c) : 0;
    return len ? len : 1;
}



// ======================================================================================================
// UTF-8 texts
// ======================================================================================================

// The unified fonts have a glyph for every 2 byte UTF-8 character they draw (U+0080 - U+07FF: Latin, Greek, Cyrillic),
// its letter is the 2 bytes ((b0 << 8) + b1, like the double-byte characters of the asian languages). Above U+07FF
// (3 and 4 bytes) the fonts have the characters of charset_extra.h (symbols, emoji) with letters from 0xE000, and the
// punctuation of cp1252 (quotes, ellipsis, dashes, euro, trade mark) with the glyph of its byte 0x80 - 0x9F. A byte
// that is not UTF-8 is the character of the byte in the code page of the texts (texts of vanilla players, older mods).

// Letter of a 2 byte UTF-8 character (U+0080 - U+07FF): its 2 bytes
static uint32_t charset_getTwoByteLetter(uint32_t c)
{
    return ((0xC0u | (c >> 6)) << 8) | (0x80u | (c & 0x3F));
}

// cp1252 bytes 0x80 - 0x9F
static const uint16_t charset_cp1252High[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
};

// The cp1252 byte 0x80 - 0x9F of the character, 0 if it has none
static uint8_t charset_getCp1252HighByte(uint32_t c)
{
    for (int i = 0; i < 32; i++) {
        if (charset_cp1252High[i] && charset_cp1252High[i] == c)
            return (uint8_t)(0x80 + i);
    }
    return 0;
}

// Index of the character in charset_extra (charset_extra.h), -1 if the fonts do not have it
static int charset_findExtra(uint32_t c)
{
    int low = 0, high = (int)(sizeof(charset_extra) / sizeof(charset_extra[0])) - 1;
    while (low <= high) {
        int mid = (low + high) / 2;
        if (charset_extra[mid].codePoint == c)
            return mid;
        if (charset_extra[mid].codePoint < c)
            low = mid + 1;
        else
            high = mid - 1;
    }
    return -1;
}

/** Code point of the extra character with the shortcode name (len characters, ":fire:" without the colons), 0 if
 *  there is none */
uint32_t charset_findShortcode(const char* name, int len)
{
    for (int i = 0; i < (int)(sizeof(charset_extra) / sizeof(charset_extra[0])); i++) {
        if (charset_extra[i].name && (int)strlen(charset_extra[i].name) == len && _strnicmp(charset_extra[i].name, name, len) == 0)
            return charset_extra[i].codePoint;
    }
    return 0;
}

// Font letter of a character above U+07FF (3 and 4 byte UTF-8): its extra letter, its cp1252 punctuation, its
// letter without the accent (ὶ -> ι, ờ -> o), else '?'
static uint32_t charset_getFontLetter(uint32_t c)
{
    // The fullwidth percent sign is the '%' of a name or a chat message (shared_replacePercentSigns)
    if (c == 0xFF05)
        return '%';
    int index = charset_findExtra(c);
    if (index >= 0)
        return CHARSET_EXTRA_LETTER + index;
    uint8_t b = charset_getCp1252HighByte(c);
    if (b)
        return b;
    if (c <= 0xFFFF) {
        wchar_t wc = (wchar_t)c;
        wchar_t decomposed[8];
        int count = FoldStringW(MAP_COMPOSITE, &wc, 1, decomposed, 8);
        if (count > 1 && decomposed[0] >= 0x20 && decomposed[0] < 0x80)
            return decomposed[0];
        if (count > 1 && decomposed[0] >= 0xA0 && decomposed[0] < 0x800) // the letter of its 2 bytes
            return charset_getTwoByteLetter(decomposed[0]);
    }
    return '?';
}

// Letter of a character in the unified fonts: a 2 byte UTF-8 character is the letter of its 2 bytes, a longer one see
// charset_getFontLetter
static uint32_t charset_getLetter(uint32_t c)
{
    if (c < 0x80)
        return c;
    if (c < 0x800)
        return charset_getTwoByteLetter(c);
    return charset_getFontLetter(c);
}

// Letter in the unified fonts of a byte 0x80 - 0xFF that is not UTF-8: its character in the code page of the texts, '?'
// if the code page does not have it
static uint32_t charset_getCodePageLetter(uint8_t byte)
{
    static UINT cachedCodePage = 0;
    static uint32_t letters[128];
    UINT codePage = language_getTextCodePage();
    if (codePage != cachedCodePage) {
        cachedCodePage = codePage;
        for (int i = 0; i < 128; i++) {
            char b = (char)(0x80 + i);
            wchar_t c;
            bool ok = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, &b, 1, &c, 1) == 1 && c >= 0xA0;
            letters[i] = ok ? charset_getLetter(c) : '?';
        }
    }
    return letters[byte - 0x80];
}

// Letter of the UTF-8 character at text in the unified fonts: a 2 byte character is the letter of its 2 bytes, a longer
// one see charset_getFontLetter. Returns its length, 0 if it is not a UTF-8 sequence (ASCII or a byte of a code page).
static int charset_decodeUnicodeFontLetter(const char* text, uint32_t* letter)
{
    const uint8_t* s = (const uint8_t*)text;
    uint32_t c;
    int len = s[0] >= 0x80 ? shared_readUtf8(s, &c) : 0;
    if (len)
        *letter = len == 2 ? ((uint32_t)s[0] << 8) | s[1] : charset_getFontLetter(c);
    return len;
}

/** Reads one UTF-8 character and moves text behind it, returns its letter in the unified fonts */
uint32_t charset_readUnicodeFontLetter(const char** text)
{
    uint32_t letter;
    int len = charset_decodeUnicodeFontLetter(*text, &letter);
    if (len) {
        *text += len;
        return letter;
    }
    return (uint8_t)*(*text)++;
}

// Reads one character. The renderer reads every character of a text with it (cod2_funcs, set in CL_InitRef), the
// scoreboard calls it too.
// 004abd20    uint32_t SEH_ReadCharFromString(char** text, int32_t* isPunctuation)
static uint32_t SEH_ReadCharFromString(const char** text, int32_t* isPunctuation)
{
    // CoD2x: UTF-8 texts - the letters of the unified fonts, a byte that is not UTF-8 is a character of the code page
    if ((uint8_t)**text >= 0x80 && charset_isUtf8()) {
        uint32_t letter;
        int len = charset_decodeUnicodeFontLetter(*text, &letter);
        if (!len) {
            letter = charset_getCodePageLetter((uint8_t)**text);
            len = 1;
        }
        *text += len;
        if (isPunctuation)
            *isPunctuation = 0;
        return letter;
    }
    // CoD2x: End

    // Call the original function
    uint32_t ret;
    ASM_CALL(RETURN(ret), 0x004abd20, 2, PUSH(text), PUSH(isPunctuation));
    return ret;
}

/** Count of bytes of the character at text as the game draws it: 1 - 4 in the UTF-8 texts, 2 for a double-byte character
 *  of the asian languages (its second byte can be an ASCII character), else 1 */
int charset_getCharLength(const char* text)
{
    if ((uint8_t)text[0] < 0x80)
        return 1;
    const char* end = text;
    SEH_ReadCharFromString(&end, NULL);
    return (int)(end - text);
}



// ======================================================================================================
// Typing
// ======================================================================================================

/** Character of WM_CHAR (code page of the keyboard layout) in the code page of the texts. Writes the characters to
 *  send instead into out and returns their count (0 = nothing is typed), -1 = the character is passed on unchanged. */
int charset_convertTypedChar(uint32_t ch, char* out, int size)
{
    if (ch < 0x80 || ch > 0xFF)
        return -1;

    // UTF-8 texts: every non-ASCII character is typed as UTF-8
    UINT from = charset_getKeyboardCodePage();
    if (!charset_isUtf8()) {
        UINT to = language_getTextCodePage();
        if (!chat_isUtf8Server() || !charset_isSingleByte(from) || !charset_isSingleByte(to))
            return -1;
    }

    char byte = (char)ch;
    wchar_t c;
    if (MultiByteToWideChar(from, MB_ERR_INVALID_CHARS, &byte, 1, &c, 1) != 1)
        return -1;
    // The same code page: unchanged
    if (!charset_isUtf8() && from == language_getTextCodePage())
        return -1;
    return charset_convertTypedUnicode(c, out, size);
}

/** Typed Unicode character in the code page of the texts (UTF-8, else the nearest character of the code page). Writes
 *  its bytes into out and returns their count (0 = nothing is typed), -1 if it does not fit into size. */
int charset_convertTypedUnicode(uint32_t c, char* out, int size)
{
    if (c < 0x80) {
        if (size < 1)
            return -1;
        out[0] = (char)c;
        return 1;
    }
    if (charset_isUtf8()) {
        int len = charset_writeUtf8(c, out, size);
        return len > 0 ? len : -1;
    }
    int len = charset_fromUnicode(c, language_getTextCodePage(), out, size);
    // A double quote ends the chat message (say "%s", Message_Key): „ “ ” of fonts without them are typed as '
    for (int i = 0; i < len; i++) {
        if (out[i] == '"')
            out[i] = '\'';
    }
    return len;
}



// ======================================================================================================
// Objective text of the scoreboard
// ======================================================================================================

// The scoreboard (004d95f0) wraps the objective text by itself. In the languages with one byte per character it gives the
// length of a line in bytes, the drawing counts characters: with UTF-8 letters the start of the next line was drawn at the
// end of the line too. The line is given as a text of its own.
#define CHARSET_OBJECTIVE_SIZE 1024 // the scoreboard has a buffer of 260 bytes

// Copies the first len bytes of the text, without a UTF-8 character cut at the end
static const char* charset_getObjectiveLine(const char* text, int len, char out[CHARSET_OBJECTIVE_SIZE])
{
    if (len < 0)
        len = 0; // vanilla: a word longer than the line
    if (len > CHARSET_OBJECTIVE_SIZE - 1)
        len = CHARSET_OBJECTIVE_SIZE - 1;
    int end = 0;
    while (end < len && text[end]) {
        int charLen = charset_getCharLength(text + end);
        if (end + charLen > len)
            break;
        end += charLen;
    }
    memcpy(out, text, end);
    out[end] = '\0';
    return out;
}

// 00532250    int32_t UI_TextWidth(char* text, int32_t len, float scale, void* font @ esi)
static int charset_objectiveTextWidth_Win32(const char* text, int len, float scale)
{
    fontHandle_t* font; ASM( movr, font, "esi" );

    char line[CHARSET_OBJECTIVE_SIZE];
    return UI_TextWidth(charset_getObjectiveLine(text, len, line), 0, font, scale);
}

// 005322c0    void UI_DrawText(char* text, int32_t len, void* font @ esi, float x, float y, horzAlign @ edi, vertAlign @ ebx, float scale, float* color, int32_t style)
static void charset_objectiveDrawText_Win32(const char* text, int len, float x, float y, float scale, float* color, textStyle_e style)
{
    fontHandle_t* font;          ASM( movr, font, "esi" );
    horizontalAlign_e horzAlign; ASM( movr, horzAlign, "edi" );
    verticalAlign_e vertAlign;   ASM( movr, vertAlign, "ebx" );

    char line[CHARSET_OBJECTIVE_SIZE];
    UI_DrawText(charset_getObjectiveLine(text, len, line), INT_MAX, font, x, y, horzAlign, vertAlign, scale, color, style);
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called before the entry point is called. Used to patch the memory. */
void charset_patch()
{
    // UTF-8 texts: the characters the renderer and the scoreboard read
    patch_int32(0x0040ff8e, (int32_t)SEH_ReadCharFromString); // CL_InitRef - cod2_funcs+0x128 (mov [esp+0x134], imm32)
    patch_call(0x004d97b5, (unsigned int)SEH_ReadCharFromString); // scoreboard (0x4d95f0)
    patch_call(0x004d97ed, (unsigned int)SEH_ReadCharFromString);
    patch_call(0x004d980c, (unsigned int)SEH_ReadCharFromString);
    patch_call(0x004d989a, (unsigned int)SEH_ReadCharFromString);
    patch_call(0x004d98ec, (unsigned int)SEH_ReadCharFromString);
    patch_call(0x004d9903, (unsigned int)SEH_ReadCharFromString);
    patch_call(0x004d9932, (unsigned int)SEH_ReadCharFromString);
    patch_call(0x004d9946, (unsigned int)SEH_ReadCharFromString);

    // The objective text of the scoreboard: lines by bytes (the last line is the whole rest of the text)
    patch_call(0x004d9a0f, (unsigned int)charset_objectiveTextWidth_Win32);
    patch_call(0x004d9a5d, (unsigned int)charset_objectiveDrawText_Win32); // line that is full
    patch_call(0x004d9ab4, (unsigned int)charset_objectiveDrawText_Win32); // line ended by a new line
}
