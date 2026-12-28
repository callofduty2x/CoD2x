#ifndef LANGUAGE_H
#define LANGUAGE_H

#include <stddef.h>
#include <stdint.h>

#include <string>

// Code page of the fonts of the texts (cp1250, cp1252, ...)
unsigned int language_getTextCodePage();
// Folder of the game's fonts of the texts ("fonts/<folder>/<font>": the asian languages and thai), NULL = the unified
// fonts of the UTF-8 texts (font.cpp)
const char* language_getTextFontFolder();

// Translates a message of the server ("MOD_KILLED\x15Player\x15" "3", see src/shared/localization.cpp) like
// SEH_LocalizeTextMessage: the CoD2x way on servers since LOCALIZATION_PROTOCOL, else the original without the
// placeholders that got no parameter. NULL when errType is 1 and a key is not found. Returns one of 4 static buffers.
char* language_message_localize(const char* pszInputBuffer, const char* pszMessageType, int32_t errType);
// Like CG_TranslateHudElemMessage: the translated message in text (size bytes), "[{+activate}]" replaced by the names of the bound keys
void language_message_localizeWithKeys(const char* message, const char* messageType, char* text, size_t size);
// A text of the server: as it is, or the text of a localized string (&"KEY" or localizedMessage() in the script)
std::string language_message_localizeText(const std::string& text, const char* messageType);

void language_frame();
void language_init();
void language_patch();

#endif
