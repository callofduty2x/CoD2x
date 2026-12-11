#ifndef FONT_H
#define FONT_H

#include "drawing.h"

// Values of cl_fontStyle, the name is the folder of the unified fonts of the style: "fonts/<name>/<font>"
#define FONT_STYLE_ORIGINAL 0
#define FONT_STYLE_COD4 1
#define FONT_STYLE_ARIAL 2
#define FONT_STYLE_COUNT 3

// cl_fontStyle (FONT_STYLE_...)
int font_getStyle();
// Sets cl_fontStyle from the options menu, before its vid_restart registers the fonts
void font_setStyleFromMenu(int style);
// True if the font style has the fonts for a fonts folder (language_getTextFontFolder: NULL = the unified fonts; the
// original style always)
bool font_hasStyle(int style, const char* folder);
// The unified font with the letters of every language for the "^U" texts (text.cpp), NULL with the UTF-8 texts (their
// fonts draw them) or if the CoD2x language IWD does not have it. Registered with the fonts of the main menu.
const font_t* font_getUnicode();

// The font of the FPS counter of the game ("fonts/bigDevFont"), registered when cgame did not do it yet; NULL without it
fontHandle_t* font_getDevFont();

void font_frame();
void font_init();
void font_patch();

#endif
