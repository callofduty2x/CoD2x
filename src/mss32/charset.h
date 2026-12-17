#ifndef CHARSET_H
#define CHARSET_H

#include <stdint.h>

// True if the texts are UTF-8, drawn with the unified fonts (every language except the asian ones and thai)
bool charset_isUtf8();
// True if the texts of a language with the code page are UTF-8
bool charset_isUtf8CodePage(unsigned int codePage);

// Length of the UTF-8 sequence at text (2 - 4), 1 if it is not one (ASCII or a byte of a code page)
int charset_getUtf8Length(const char* text);
// Count of bytes of the character at text as the game draws it (UTF-8, a double-byte character of the asian languages)
int charset_getCharLength(const char* text);
// UTF-8 of the code point into out, returns the count of bytes, 0 if it does not fit into size
int charset_writeUtf8(uint32_t c, char* out, int size);
// The character in the code page into out (no terminating zero), the nearest one if the code page does not have it.
// Returns the count of bytes, -1 if it does not fit into size.
int charset_fromUnicode(uint32_t codePoint, unsigned int codePage, char* out, int size);
// Code point of the extra character with the shortcode name ("fire" of ":fire:", len characters), 0 if there is none
uint32_t charset_findShortcode(const char* name, int len);

// Character of WM_CHAR (code page of the keyboard layout) in the code page of the texts. Writes the characters to send
// instead into out and returns their count (0 = nothing is typed), -1 = the character is passed on unchanged.
int charset_convertTypedChar(uint32_t ch, char* out, int size);
// Typed Unicode character in the code page of the texts, writes its bytes into out and returns their count
// (0 = nothing is typed), -1 if it does not fit into size
int charset_convertTypedUnicode(uint32_t c, char* out, int size);

// Reads one UTF-8 character and moves text behind it. Returns its letter in the unified fonts (font.cpp): ASCII as
// it is, a 2 byte character the letter of its 2 bytes, a longer one an extra letter or a similar one
uint32_t charset_readUnicodeFontLetter(const char** text);

void charset_patch();

#endif
