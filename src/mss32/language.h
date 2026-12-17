#ifndef LANGUAGE_H
#define LANGUAGE_H

// Code page of the fonts of the texts (cp1250, cp1252, ...)
unsigned int language_getTextCodePage();
// Folder of the game's fonts of the texts ("fonts/<folder>/<font>": the asian languages and thai), NULL = the unified
// fonts of the UTF-8 texts (font.cpp)
const char* language_getTextFontFolder();

void language_frame();
void language_init();
void language_patch();

#endif
