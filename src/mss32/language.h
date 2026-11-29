#ifndef LANGUAGE_H
#define LANGUAGE_H

// Code page of the fonts of the texts (cp1250, cp1252, ...)
unsigned int language_getTextCodePage();
// Folder of the fonts of the texts ("fonts/<folder>/<font>", "unicode" for the UTF-8 texts), NULL = the western fonts
const char* language_getTextFontFolder();

void language_frame();
void language_init();
void language_patch();

#endif
