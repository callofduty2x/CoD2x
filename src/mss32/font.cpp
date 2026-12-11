/*
 * Fonts of the texts - the fonts of the main menu and the console font, in the font style cl_fontStyle.
 *
 * How the game works: the fonts are registered by the main menu (assetGlobalDef: font, smallFont, bigFont, extraBigFont,
 * boldFont, consoleFont) with RegisterFontHack, which takes "fonts/<language>/<name>" for russian, polish, korean,
 * taiwanese, japanese, chinese, thai and czech, and the path from the menu for the other languages. The console font is
 * registered in CL_InitRenderer the same way (without czech, a vanilla bug).
 *
 * What CoD2x changes:
 *   - the fonts of the language of the texts (language.cpp): the unified fonts of the CoD2x language IWD for the UTF-8
 *     texts (charset.cpp, every language but the asian ones and thai), the game's fonts of the language for the others.
 *   - cl_fontStyle (enum), the unified fonts fonts/<style>/<font>: "original" = the look of the fonts of the game,
 *     "cod4" = CoD4 fonts, "arial" = Arial. A missing font falls back to the original style, then to the font of the
 *     game. The change is applied by vid_restart (done automatically).
 */

#include "font.h"

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_file.h"
#include "../shared/cod2_shared.h"

#include "charset.h"
#include "drawing.h"
#include "language.h"


dvar_t* cl_fontStyle = NULL;

static const char* font_styleNames[FONT_STYLE_COUNT + 1] = { "original", "cod4", "arial", NULL };
static int font_styleApplied = -1; // cl_fontStyle the fonts were registered with, -1 = not registered yet

// True if the file is in the search path
static bool font_fileExists(const char* path)
{
    return FS_ReadFile(path, NULL) > 0;
}

/** cl_fontStyle (FONT_STYLE_...) */
int font_getStyle()
{
    return cl_fontStyle ? cl_fontStyle->value.integer : FONT_STYLE_ORIGINAL;
}

// Remembers the font style the fonts were registered with
static void font_setStyleApplied()
{
    font_styleApplied = font_getStyle();
}

/** Sets cl_fontStyle from the options menu, before its vid_restart registers the fonts (font_frame must not add another
 *  vid_restart) */
void font_setStyleFromMenu(int style)
{
    if (!cl_fontStyle || style < 0 || style >= FONT_STYLE_COUNT || style == font_getStyle())
        return;
    Dvar_SetInt(cl_fontStyle, style);
    font_setStyleApplied();
}

// Path of a unified font of a font style: fonts/<style>/<font> of the CoD2x language IWD
static void font_buildStylePath(int style, const char* fontName, char* path, size_t size)
{
    snprintf(path, size, "fonts/%s/%s", font_styleNames[style], fontName);
}

/** True if the font style has the fonts for a fonts folder (language_getTextFontFolder): the unified fonts of the style
 *  for the UTF-8 texts (NULL), only the original style for the game's fonts of a language */
bool font_hasStyle(int style, const char* folder)
{
    if (style == FONT_STYLE_ORIGINAL)
        return true;
    if (folder)
        return false;
    char path[256];
    font_buildStylePath(style, "normalFont", path, sizeof(path));
    return font_fileExists(path);
}

// Path of a font for the texts:
//   - the game's fonts of the language of the texts ("fonts/<folder>/<font>": the asian languages and thai - the text
//     language, else loc_language)
//   - the UTF-8 texts: the unified font of the font style cl_fontStyle ("fonts/<style>/<font>"), else the one of the
//     original style
//   - else defaultPath (the western fonts of the game - the CoD2x language IWD is missing)
static void font_getPath(const char* fontName, const char* defaultPath, char* path, size_t size)
{
    const char* folder = language_getTextFontFolder();
    if (folder) {
        snprintf(path, size, "fonts/%s/%s", folder, fontName);
        return;
    }

    font_buildStylePath(font_getStyle(), fontName, path, size);
    if (font_fileExists(path))
        return;
    if (font_getStyle() != FONT_STYLE_ORIGINAL) {
        Com_Printf("^3Font style '%s' has no font %s, the original style is used\n", font_styleNames[font_getStyle()], path);
        font_buildStylePath(FONT_STYLE_ORIGINAL, fontName, path, size);
        if (font_fileExists(path))
            return;
    }
    snprintf(path, size, "%s", defaultPath);
}

// The unified font with the letters of every language - the native names of the languages of the language button of
// the main menu ("^U" texts, text.cpp) for the asian languages and thai. Not needed with the UTF-8 texts, their fonts
// draw them.
#define FONT_UNICODE_PATH "fonts/original/extraBigFont"
static font_t* font_unicode = NULL;

// Fonts registered in the renderer (R_RegisterFont): max 16, one more is a fatal error
#define FONT_RENDERER_MAX 16
// 101ce848 (gfx)    Font_s* rg_fonts[16]
// 109be62c (gfx)    int32_t rg_fontCount
static fontHandle_t** font_getRegistered(int* count)
{
    uint8_t* gfx = (uint8_t*)GetModuleHandleA("gfx_d3d_mp_x86_s.dll");
    if (!gfx)
        return NULL;
    *count = *(int32_t*)(gfx + (0x109be62c - 0x10000000));
    return (fontHandle_t**)(gfx + (0x101ce848 - 0x10000000));
}

// Image track of the last registered font, for the fonts registered later by CoD2x (font_getDevFont)
static int font_imageTrack = -1;

/**
 * The font of the FPS counter and other development texts of cgame ("fonts/bigDevFont"). cgame registers it in a match;
 * out of a match (the preview of the HUD settings) it is registered here when the renderer has room - cgame gets the
 * same font then, the number of fonts in a match does not change. NULL when it can not be registered.
 */
fontHandle_t* font_getDevFont()
{
    static const char* path = "fonts/bigDevFont";
    int count = 0;
    fontHandle_t** fonts = font_getRegistered(&count);
    if (!fonts || count < 0 || count > FONT_RENDERER_MAX)
        return NULL;
    for (int i = 0; i < count; i++) {
        const font_t* font = (const font_t*)fonts[i];
        if (font && font->fontName && stricmp(font->fontName, path) == 0)
            return fonts[i];
    }
    if (count >= FONT_RENDERER_MAX || font_imageTrack < 0 || !font_fileExists(path))
        return NULL;
    return gfx_funcs_R_RegisterFont(path, font_imageTrack);
}

// Registers the unified font with the fonts of the main menu (they are registered again after vid_restart; a font
// registered before returns the same handle). The renderer has 16 fonts, the game uses 15 - not registered when the
// renderer has no room (the "^U" texts are then drawn by the engine).
static void font_registerUnicode(int imageTrack)
{
    font_unicode = NULL;
    if (charset_isUtf8())
        return;
    int count = 0;
    fontHandle_t** fonts = font_getRegistered(&count);
    if (!fonts || count < 0 || count > FONT_RENDERER_MAX || !font_fileExists(FONT_UNICODE_PATH))
        return;

    bool registered = false;
    for (int i = 0; i < count && !registered; i++)
        registered = fonts[i] && _stricmp(((font_t*)fonts[i])->fontName, FONT_UNICODE_PATH) == 0;
    if (!registered && count >= FONT_RENDERER_MAX) {
        Com_DPrintf("Font %s is not registered, the renderer has %i fonts\n", FONT_UNICODE_PATH, count);
        return;
    }
    font_unicode = (font_t*)gfx_funcs_R_RegisterFont(FONT_UNICODE_PATH, imageTrack);
}

/** The unified font with the letters of every language, NULL if the CoD2x language IWD does not have it */
const font_t* font_getUnicode()
{
    return font_unicode;
}

// Registers the fonts of the main menu (assetGlobalDef font, smallFont, bigFont, extraBigFont, boldFont, consoleFont).
// fontName is the font name ("normalFont", "smallFont", ...), defaultPath the path from the menu.
// 00545740    Font_s* RegisterFontHack(char* fontName @ ecx, char* defaultPath, int32_t imageTrack)
static fontHandle_t* RegisterFontHack(const char* fontName, const char* defaultPath, int imageTrack)
{
    char path[256];

    // CoD2x: the fonts of the language of the texts (font_getPath): the unified fonts of the font style for the UTF-8
    // texts, the game's fonts of the language for the others (the folders of the original switch, language_games); the
    // unified font for the "^U" texts in every language
    font_setStyleApplied();
    font_registerUnicode(imageTrack);
    font_getPath(fontName, defaultPath, path, sizeof(path));
    /*
    switch (loc_language->value.integer)
    {
        case 6:  snprintf(path, sizeof(path), "fonts/russian/%s", fontName); break;
        ... 7 polish, 8 korean, 9 taiwanese, 10 japanese, 11 chinese, 12 thai, 14 czech
        default: snprintf(path, sizeof(path), "%s", defaultPath); break; // Com_sprintf(path, 256, defaultPath)
    }
    */
    // CoD2x: End

    return gfx_funcs_R_RegisterFont(path, imageTrack);
}

static fontHandle_t* RegisterFontHack_Win32(const char* defaultPath, int imageTrack)
{
    const char* fontName;
    ASM( movr, fontName, "ecx" );

    return RegisterFontHack(fontName, defaultPath, imageTrack);
}

// Console font in CL_InitRenderer: "fonts/<language>/consoleFont" or "fonts/consoleFont".
// The call of the renderer slot is replaced by a call of this function.
// 1000bd00 (gfx)    Font_s* R_RegisterFont(char* name, int32_t imageTrack)
static fontHandle_t* R_RegisterFont(const char* name, int imageTrack)
{
    font_imageTrack = imageTrack;

    // CoD2x: the console font of the language of the texts like the menus (font_getPath; CL_InitRenderer does not have
    // czech and the text languages); a missing one: the font of CL_InitRenderer
    char path[256];
    font_getPath("consoleFont", "fonts/consoleFont", path, sizeof(path));
    if (strcmp(path, name) != 0 && font_fileExists(path))
        return gfx_funcs_R_RegisterFont(path, imageTrack);
    // CoD2x: End

    return gfx_funcs_R_RegisterFont(name, imageTrack);
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called every frame on frame start. */
void font_frame() {
    // Font style changed: register the fonts again
    if (cl_fontStyle && font_styleApplied >= 0 && cl_fontStyle->value.integer != font_styleApplied) {
        font_setStyleApplied(); // once, also if the restart fails
        Com_Printf("Font style changed to '%s', restarting video\n", font_styleNames[cl_fontStyle->value.integer]);
        Cbuf_AddText("vid_restart\n");
    }
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void font_init() {
    cl_fontStyle = Dvar_RegisterEnum("cl_fontStyle", font_styleNames, FONT_STYLE_ORIGINAL, (enum dvarFlags_e)(DVAR_ARCHIVE));
}

/** Called before the entry point is called. Used to patch the memory. */
void font_patch() {
    // Fonts of the main menu
    patch_call(0x005458ef, (unsigned int)RegisterFontHack_Win32); // Asset_Parse - font
    patch_call(0x0054596b, (unsigned int)RegisterFontHack_Win32); // Asset_Parse - smallFont
    patch_call(0x005459d6, (unsigned int)RegisterFontHack_Win32); // Asset_Parse - bigFont
    patch_call(0x00545a41, (unsigned int)RegisterFontHack_Win32); // Asset_Parse - extraBigFont
    patch_call(0x00545aac, (unsigned int)RegisterFontHack_Win32); // Asset_Parse - boldFont
    patch_call(0x00545b17, (unsigned int)RegisterFontHack_Win32); // Asset_Parse - consoleFont

    // Console font: "call dword [gfx_funcs.R_RegisterFont]" (6 bytes) -> "call R_RegisterFont; nop"
    patch_call(0x0040faea, (unsigned int)R_RegisterFont); // CL_InitRenderer
    patch_nop(0x0040faef, 1);
}
