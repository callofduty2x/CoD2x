#ifndef LANGUAGE_INTERNAL_H
#define LANGUAGE_INTERNAL_H

// Parts of the languages that use each other, only for language*.cpp:
//   language.cpp         loc_language, loc_textLanguage, cl_language, options menu, lifecycle of all parts
//   language_str.cpp     the .str files: only the language of the player, UTF-8 files
//   language_assets.cpp  the localized assets: English fallback, CoD2x language IWD, locked localized IWDs
//   language_share.cpp   sharing of the language files of the installs
//   language_message.cpp localized messages of the server with parameters: unused placeholders, menu cvar texts


// language.cpp

// loc_language (0 before it is registered)
int language_getCurrent();
// Name of the game language ("english", "czech", ...)
const char* language_getName(int language);
// Name of loc_language
const char* language_getCurrentName();
// The setting loc_textLanguage (0 = the texts of loc_language)
int language_getTextSetting();
// Language of the texts the player sees ("english", "czech", "hungarian", ...): the text language, else loc_language
const char* language_getTextName();


// language_str.cpp

void language_str_patch();


// language_assets.cpp

// True if the install has localized assets of the language (localized IWDs or folders), the CoD2x IWD not counted.
// The fallback marks must be restored before (language_assets_restoreFallback).
bool language_assets_hasOwnAssets(int language);
// Moves the English localized assets to the end of the search path and makes them the fallback of the current language
void language_assets_applyFallback();
// Gives the English fallback search paths back their language
void language_assets_restoreFallback();
// True if the English localized assets are the fallback of the current language
bool language_assets_hasFallback();
// Reads a file from the CoD2x language IWDs only. Returns the length and the buffer for FS_FreeFile, or -1.
int language_assets_readCoD2xFile(const char* path, void** buffer);

void language_assets_patch();


// language_share.cpp

void language_share_frame();


// language_message.cpp

void language_message_frame();
void language_message_patch();

#endif
