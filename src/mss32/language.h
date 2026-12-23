#ifndef LANGUAGE_H
#define LANGUAGE_H

#include <stdint.h>

// Code page of the fonts of the texts (cp1250, cp1252, ...)
unsigned int language_getTextCodePage();
// Folder of the game's fonts of the texts ("fonts/<folder>/<font>": the asian languages and thai), NULL = the unified
// fonts of the UTF-8 texts (font.cpp)
const char* language_getTextFontFolder();

// Translates a message of the server ("MOD_KILLED\x15Player\x15" "3", see src/shared/localization.cpp) like
// SEH_LocalizeTextMessage: the CoD2x way on servers since LOCALIZATION_PROTOCOL, else the original without the
// placeholders that got no parameter. NULL when errType is 1 and a key is not found. Returns one of 4 static buffers.
char* language_message_localize(const char* pszInputBuffer, const char* pszMessageType, int32_t errType);

void language_frame();
void language_init();
void language_patch();

#endif
