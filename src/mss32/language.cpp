/*
 * Languages - the language of the player (loc_language), the language of the texts (loc_textLanguage) and the options
 * menu that sets them. The parts of this module (.str files, localized assets, sharing) are listed in
 * language_internal.h. Other modules of the languages:
 *   font.cpp             the fonts of the texts, the font styles (cl_fontStyle)
 *   charset.cpp          UTF-8 texts
 *
 * How the game works (CoD2 1.3):
 *   - Text is plain bytes. The fonts are bitmaps with one glyph per byte value (0x01 .. 0xff); which character a byte
 *     shows depends on the font. The fonts of a western install (english, french, german, italian, spanish, british)
 *     have the cp1252 characters, the russian install has its own fonts with cp1251, polish and czech with cp1250, the
 *     asian languages (korean, taiwanese, japanese, chinese) read two bytes per character (SEH_ReadCharFromString).
 *   - The language (loc_language) is one of the localized IWDs of the install ("localized_<language>_*.iwd") - its
 *     localized assets: the .str files, the fonts, the voices.
 *
 * What CoD2x changes:
 *   - loc_language stays the engine language, as in vanilla: only the languages of the localized IWDs of the install
 *     (not the CoD2x IWD) can be selected. 0 is "auto" - the language of the install.
 *   - loc_textLanguage: the texts in another language - the game languages of the CoD2x language IWD (french, german,
 *     russian, czech, ...) and the CoD2x translations to languages the game does not have (LANG_HUNGARIAN lines,
 *     src/translations/<language>). The texts and the fonts follow the text language, see language_texts.
 *   - loc_forceEnglish is replaced by loc_textLanguage english (one setting for the texts): it is not registered and
 *     not used, a loc_forceEnglish 1 of a vanilla config becomes loc_textLanguage english.
 *   - cl_language (userinfo, read-only): name of the language of the texts, so the server knows the language of the player
 *     (GSC: player getLanguage()) and can send plain text in it.
 */

#include "language.h"
#include "language_internal.h"

#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "charset.h"
#include "font.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_shared.h"


static dvar_t* cl_language = NULL;
static dvar_t* ui_textLanguageCode = NULL; // code of the text language for the language button of the main menu
static dvar_t* loc_textLanguage = NULL;


// ======================================================================================================
// Languages
// ======================================================================================================

// The game languages (g_languages order)
struct languageGame_t {
    const char* fontFolder; // fonts/<folder>/<font> of the languages with own fonts (RegisterFontHack, czech included),
                            // NULL = the western fonts of the game
    UINT codePage;          // Windows code page of its fonts - the bytes the fonts draw
    const char* code;       // shown by the language button of the main menu (ui_textLanguageCode): ISO 639-1, CZ for czech
};
static const languageGame_t language_games[LANGUAGE_COUNT] = {
    { NULL,        1252, "EN" },  // 0 english
    { NULL,        1252, "FR" },  // 1 french
    { NULL,        1252, "DE" },  // 2 german
    { NULL,        1252, "IT" },  // 3 italian
    { NULL,        1252, "ES" },  // 4 spanish
    { NULL,        1252, "EN" },  // 5 british
    { "russian",   1251, "RU" },  // 6 russian (fonts)
    { "polish",    1250, "PL" },  // 7 polish (fonts)
    { "korean",    949,  "KO" },  // 8 korean (EUC-KR, two bytes per character)
    { "taiwanese", 950,  "ZH" },  // 9 taiwanese (Big5)
    { "japanese",  932,  "JA" },  // 10 japanese (Shift-JIS)
    { "chinese",   936,  "ZH" },  // 11 chinese (GBK)
    { "thai",      874,  "TH" },  // 12 thai (TIS-620)
    { NULL,        1252, "EN" },  // 13 leet
    { "czech",     1250, "CZ" },  // 14 czech (fonts)
};

/** loc_language (0 before it is registered) */
int language_getCurrent()
{
    return loc_language ? loc_language->value.integer : 0;
}

static const languageGame_t* language_getGame(int language)
{
    return &language_games[language >= 0 && language < LANGUAGE_COUNT ? language : 0];
}

// Name of the game language ("english", "czech", ...)
const char* language_getName(int language)
{
    if (language < 0 || language >= LANGUAGE_COUNT)
        language = 0;
    return g_languages[language].name;
}

// Name of loc_language
const char* language_getCurrentName()
{
    return language_getName(language_getCurrent());
}

// CoD2x text languages (loc_textLanguage, the row "Text Language" of the options menu): the game languages of the CoD2x
// language IWD (the .str files of the game with all languages, the fonts of russian, polish and czech) and the
// translations of the game's .str files to languages the game does not have (src/translations/<name>, merged into the
// CoD2x language IWD as LANG_<NAME> lines). loc_language stays the engine language (the localized assets of the install,
// the voices). The texts and the fonts follow the text language: its code page and the fonts with its characters (the
// letters the fonts of the game do not have are added by tools/fonts/glyph_fix.py of the language IWD build).
struct languageText_t {
    const char* name;       // loc_textLanguage, LANG_<NAME> of the .str files, cl_language
    UINT codePage;          // Windows code page of its fonts (the .str files are converted to it), 0 = the fonts and the
                            // code page of loc_language
    const char* fontFolder; // fonts/<folder>/<font> with its characters, NULL = the western fonts of the game
    const char* code;       // shown by the language button of the main menu (ui_textLanguageCode): ISO 639-1, CZ for czech
};
static const languageText_t language_texts[] = {
    { "game",       0,    NULL,      NULL },    // 0: the texts of loc_language
    { "english",    0,    NULL,      "EN" },    // the fonts of the install (like vanilla loc_forceEnglish): ASCII is in
                                                // every font, the chat of the other players stays readable
    { "french",     1252, NULL,      "FR" },    // the game languages of the CoD2x language IWD
    { "german",     1252, NULL,      "DE" },
    { "italian",    1252, NULL,      "IT" },
    { "spanish",    1252, NULL,      "ES" },
    { "russian",    1251, "russian", "RU" },
    { "polish",     1250, "polish",  "PL" },
    { "czech",      1250, "czech",   "CZ" },
    { "hungarian",  1250, "czech",   "HU" },    // the czech fonts with ő ű
    { "portuguese", 1252, NULL,      "PT" },    // brazilian portuguese
    { "croatian",   1250, "czech",   "HR" },    // the czech fonts with ć đ; for bosnian and serbian latin too
    { "turkish",    1254, "turkish", "TR" },    // the western fonts with ğ ı İ ş
    { "dutch",      1252, NULL,      "NL" },
    { "slovenian",  1250, "czech",   "SL" },
    { "danish",     1252, NULL,      "DA" },
};
#define LANGUAGE_TEXT_COUNT ((int)(sizeof(language_texts) / sizeof(language_texts[0])))
static const char* language_textNames[LANGUAGE_TEXT_COUNT + 1];


// The setting loc_textLanguage (index into language_texts, 0 = the texts of loc_language), see languageTextState_t
int language_getTextSetting()
{
    int text = loc_textLanguage ? loc_textLanguage->value.integer : 0;
    return text > 0 && text < LANGUAGE_TEXT_COUNT ? text : 0;
}

// Folder of the fonts of a language with the code page: the unified fonts "unicode" for the UTF-8 texts (charset.cpp),
// else the folder of the language (NULL = the western fonts - not used with UTF-8 texts)
static const char* language_getFontFolder(const char* languageFolder, UINT codePage)
{
    return charset_isUtf8CodePage(codePage) ? "unicode" : languageFolder;
}

// The language of the texts, from loc_language, loc_textLanguage and loc_isMultiByteLanguage. The renderer asks for it
// per character (charset_isUtf8), so it is computed only when one of them changes.
struct languageTextState_t {
    int language;           // the key: loc_language, loc_textLanguage, loc_isMultiByteLanguage
    int setting;
    int multiByte;
    int text;               // index into language_texts, 0 = the texts of loc_language. With a multi-byte engine language
                            // only the ones in its fonts (english - the engine reads its texts two bytes per character)
    const char* name;       // the text language, else the game language (cl_language, the LANG_ lines of the .str files)
    const char* code;       // "EN", "CZ", ... for the language button of the main menu
    UINT codePage;          // of the fonts of the texts: the one of the text language, else of loc_language
    const char* fontFolder; // of the fonts of the texts (NULL = the western fonts)
};

static const languageTextState_t* language_getTextState()
{
    static languageTextState_t state = { -1, -1, -1, 0, NULL, NULL, 0, NULL };
    int language = language_getCurrent();
    int setting = language_getTextSetting();
    int multiByte = loc_isMultiByteLanguage;
    if (state.language == language && state.setting == setting && state.multiByte == multiByte)
        return &state;

    state.language = language;
    state.setting = setting;
    state.multiByte = multiByte;
    state.text = multiByte && language_texts[setting].codePage != 0 ? 0 : setting;

    const languageText_t* text = &language_texts[state.text];
    const languageGame_t* game = language_getGame(language);
    bool textFonts = text->codePage != 0; // the fonts of the text language, not the ones of loc_language
    state.name = state.text ? text->name : language_getName(language);
    state.code = state.text ? text->code : game->code;
    state.codePage = textFonts ? text->codePage : game->codePage;
    state.fontFolder = language_getFontFolder(textFonts ? text->fontFolder : game->fontFolder, state.codePage);
    return &state;
}

// Text language (index into language_texts), 0 = the texts of loc_language
static int language_getText()
{
    return language_getTextState()->text;
}

/** Language of the texts the player sees ("english", "czech", "hungarian", ...) */
const char* language_getTextName()
{
    return language_getTextState()->name;
}

// Code of the language of the texts ("EN", "CZ", ...), for the language button of the main menu
static const char* language_getTextCode()
{
    return language_getTextState()->code;
}

/** Code page of the fonts of the texts (cp1250, cp1252, ...) */
unsigned int language_getTextCodePage()
{
    return language_getTextState()->codePage;
}

/** Folder of the fonts of the texts ("fonts/<folder>/<font>"), NULL = the western fonts of the game */
const char* language_getTextFontFolder()
{
    return language_getTextState()->fontFolder;
}



// ======================================================================================================
// loc_language and loc_textLanguage
// ======================================================================================================

// Names of the languages for the enum dvar loc_language (g_languages order), NULL terminated
static const char* language_enumNames[LANGUAGE_COUNT + 1];

// Registers loc_language, loc_forceEnglish (not in CoD2x), loc_translate, loc_warnings and loc_warningsAsErrors
// (loc_language as an int 0 - 14, Dvar_RegisterInt inlined) and sets loc_isMultiByteLanguage.
// 004ab110    int32_t SEH_InitLanguage()
static int SEH_InitLanguage()
{
    // CoD2x: loc_language as an enum with the names of the languages - "loc_language czech" works, the console shows
    // the list. The value is the same index (Dvar_GetInt, Dvar_SetIntByName and the code read the integer), and a
    // number still works ("seta loc_language 14", Dvar_StringToEnum). It must be the first registration - the int
    // registrations after it (here, vid_restart) do not change the type of a registered dvar (Dvar_Reregister changes
    // only a dvar created by +set / the config).
    // 0 is "auto" - the language of the localized IWDs of the install (language_resolveAuto), english texts with
    // loc_textLanguage english.
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        language_enumNames[i] = g_languages[i].name;
    language_enumNames[0] = "auto";
    language_enumNames[LANGUAGE_COUNT] = NULL;
    Dvar_RegisterEnum("loc_language", language_enumNames, 0, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_LATCH | DVAR_CHANGEABLE_RESET));

    // CoD2x text language (before the config, like loc_language; latched - the .str files and the fonts are loaded
    // again by vid_restart)
    for (int i = 0; i < LANGUAGE_TEXT_COUNT; i++)
        language_textNames[i] = language_texts[i].name;
    language_textNames[LANGUAGE_TEXT_COUNT] = NULL;
    loc_textLanguage = Dvar_RegisterEnum("loc_textLanguage", language_textNames, 0, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_LATCH));
    // CoD2x: End

    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), 0x004ab110, 0);
    return ret;
}

static void language_resolveAuto();

// Sets a latched dvar now (loc_language, loc_textLanguage - a latched value would wait for a vid_restart)
static void language_setNow(dvar_t* dvar, int value)
{
    dvar->value.integer = value;
    dvar->latchedValue.integer = value;
    dvar->modified = true;
}

// Applies the latched value of a dvar now (the engine applies it only when the dvar is registered again: vid_restart,
// SEH_UpdateLanguageInfo)
static void language_applyLatched(dvar_t* dvar)
{
    if (dvar->value.integer != dvar->latchedValue.integer) {
        dvar->value = dvar->latchedValue;
        dvar->modified = true;
    }
}

#define LANGUAGE_TEXT_ENGLISH 1 // loc_textLanguage english

// loc_forceEnglish is not registered (language_registerForceEnglish) - loc_textLanguage english replaces it. A
// "seta loc_forceEnglish 1" of a vanilla config (or +set on the command line) creates it as a string dvar: once after the
// config it becomes loc_textLanguage english, and the dvar is not written into the config again.
static void language_convertForceEnglish()
{
    dvar_t* dvar = Dvar_GetDvarByName("loc_forceEnglish");
    if (!dvar || !loc_textLanguage)
        return;
    dvar->flags = (enum dvarFlags_e)(dvar->flags & ~DVAR_ARCHIVE);
    bool on = dvar->type == DVAR_TYPE_STRING ? atoi(dvar->value.string) != 0 : dvar->value.boolean;
    if (!on)
        return;
    language_setNow(loc_textLanguage, LANGUAGE_TEXT_ENGLISH);
    Com_Printf("loc_forceEnglish 1 is loc_textLanguage english\n");
}

// Dvar_RegisterBool("loc_forceEnglish") of SEH_InitLanguage: not registered, loc_forceEnglish stays NULL. The other uses
// are patched out (SEH_UpdateLanguageInfo registers it again, SEH_VerifyLanguageSelection passes it to SE_LoadLanguage).
static dvar_t* language_registerForceEnglish(const char* name, int value, int flags)
{
    (void)name; (void)value; (void)flags;
    return NULL;
}

// Sets which languages have localized assets (g_languages[].hasAssets, the languages of the options menu), then
// SEH_VerifyLanguageSelection loads the .str files of loc_language (SE_LoadLanguage), or of the first language that
// has assets. Called after the file system starts and by vid_restart (loc_language is latched, it changes there).
// 004ab1e0    int32_t SEH_UpdateLanguageInfo()
static int SEH_UpdateLanguageInfo()
{
    // CoD2x: loc_textLanguage set since the last call (loc_language is registered again by the original, which applies
    // its latched value); "auto" is the language of the install; the fallback for the language, which may have changed
    // (vid_restart) - before the .str files are loaded
    if (loc_textLanguage)
        language_applyLatched(loc_textLanguage);
    language_resolveAuto();
    language_assets_applyFallback();
    // CoD2x: End

    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), 0x004ab1e0, 0);

    // CoD2x: text language (after the original, it sets loc_isMultiByteLanguage)
    static int textPrinted = 0;
    int text = language_getText();
    const char* fontFolder = language_getTextFontFolder();
    if (text && text != textPrinted)
        Com_Printf("Texts: %s (fonts %s)\n", language_texts[text].name, fontFolder ? fontFolder : "western");
    else if (!text && language_getTextSetting() && loc_isMultiByteLanguage)
        Com_Printf("^3Text language %s is not used with the multi-byte language %s\n", language_texts[language_getTextSetting()].name, language_getCurrentName());
    textPrinted = text;

    // The language of the texts for the server (loc_language and loc_textLanguage are latched, they change only here)
    if (cl_language && strcmp(cl_language->value.string, language_getTextName()) != 0)
        Dvar_SetString(cl_language, language_getTextName());
    if (ui_textLanguageCode && strcmp(ui_textLanguageCode->value.string, language_getTextCode()) != 0)
        Dvar_SetString(ui_textLanguageCode, language_getTextCode());
    // CoD2x: End

    // CoD2x: the fallback search paths are marked with the current language, english has the assets too
    if (language_assets_hasFallback())
        g_languages[0].hasAssets = 1;
    // CoD2x: End

    return ret;
}


// Language of the player. Vanilla chooses it in FS_InitFilesystem, before the config is executed: the default english,
// or the first language with localized assets (a polish install has only localized_polish IWDs). The value of the config
// waits for a vid_restart (loc_language is latched), so the language of a player is the one of his localized IWDs.
// CoD2x: loc_language 0 ("auto", the default and the value of the vanilla configs) is that automatic language - counted
// only from the localized assets of the install, not from the CoD2x IWD (it makes english available everywhere, a
// polish install would start in english). Any other value is a language chosen by the player (an install with more
// languages), applied after the config is executed; a language the install does not have is "auto". English texts on a
// localized install: loc_textLanguage english, the other languages: loc_textLanguage too.
// While the game runs, loc_language is the real language (the engine reads it), the config gets "auto" back.

static bool language_auto = true;   // loc_language is "auto"
static int language_resolved = -1;  // the language set for "auto"
static int language_install = 0;    // the language "auto" resolves to (the menu needs it also when not auto)
static int language_installCount = 0; // number of languages with localized assets in the install


// The automatic language, like vanilla: english, else the first language with localized assets in the install.
// count: the number of languages with localized assets.
static int language_getInstallLanguage(int* count)
{
    int language = -1;
    *count = 0;
    for (int i = 0; i < LANGUAGE_COUNT; i++) {
        if (language_assets_hasOwnAssets(i)) {
            (*count)++;
            if (language < 0)
                language = i;
        }
    }
    return language < 0 ? 0 : language; // nothing localized in the install: english of the CoD2x IWD
}

// True if the dvar is set on the command line ("+set loc_language czech")
static bool language_isSetOnCommandLine(const char* name)
{
    // A whole word of the command line ("+set loc_language czech"), not a part of a path or another name
    const char* cmd = GetCommandLineA();
    int len = (int)strlen(name);
    for (const char* p = cmd; p && *p; p++) {
        if (p > cmd && p[-1] == ' ' && I_strnicmp(p, name, len) == 0 && (p[len] == ' ' || p[len] == '\0'))
            return true;
    }
    return false;
}

// Before the language is used (SEH_UpdateLanguageInfo): "auto" becomes the language of the install
static void language_resolveAuto()
{
    if (!loc_language)
        return;
    language_assets_restoreFallback();

    language_install = language_getInstallLanguage(&language_installCount);

    int value = loc_language->value.integer;
    // A language the install does not have (no localized IWDs of it): "auto"
    if (value != 0 && !language_assets_hasOwnAssets(value)) {
        Com_Printf("^3Language %s has no localized IWDs in the install, the language of the install is used (other texts: loc_textLanguage)\n", language_getName(value));
        value = 0;
    }
    if (value == 0 || (language_auto && value == language_resolved)) {
        bool changed = !language_auto || language_resolved < 0;
        language_auto = true;
        language_resolved = language_install;
        language_setNow(loc_language, language_resolved);
        if (changed)
            Com_Printf("Language: %s (auto - localized IWDs of the game)\n", language_getCurrentName());
    } else if (language_auto) {
        language_auto = false;
        Com_Printf("Language: %s\n", language_getCurrentName());
    }
}

// Com_Init, after the config: the language and the text language of the config (latched until now), unless set on the
// command line; a loc_forceEnglish 1 of a vanilla config becomes loc_textLanguage english
static int language_applyConfig()
{
    language_convertForceEnglish();

    if (loc_language) {
        if (language_isSetOnCommandLine("loc_language"))
            loc_language->latchedValue = loc_language->value;
        else
            language_applyLatched(loc_language);
    }
    if (loc_textLanguage && language_isSetOnCommandLine("loc_textLanguage"))
        loc_textLanguage->latchedValue = loc_textLanguage->value;
    return SEH_UpdateLanguageInfo();
}

// Writes the archived dvars into the config - "auto" is written as "auto", not as the language it is now
// 0043a3d0    void Dvar_WriteVariables(int32_t f)
static void Dvar_WriteVariables(int f)
{
    // CoD2x: loc_language "auto"
    // The latched value is written (a value waiting for vid_restart is saved)
    int latched = loc_language ? loc_language->latchedValue.integer : 0;
    if (loc_language && language_auto && latched == loc_language->value.integer)
        loc_language->latchedValue.integer = 0;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0043a3d0, 1, PUSH(f));

    // CoD2x: loc_language "auto"
    if (loc_language)
        loc_language->latchedValue.integer = latched;
    // CoD2x: End
}



// ======================================================================================================
// Options menu
// ======================================================================================================

// Options menu (ui/options_game.menu of iw_CoD2x_02, the vanilla one shows the language only with developer 1):
//   - onOpen "uiScript getLanguage": ui_language = loc_language
//   - the list ui_language: "uiScript verifyLanguage" skips the languages without assets, ui_languagechanged shows
//     the button "Apply language change"
//   - the restart popup (ui/language_restart.menu) "uiScript updateLanguage": loc_language = ui_language, vid_restart
// CoD2x: 0 in the list is "As installed" (loc_language auto - it holds the resolved language while the game runs). The
// row "Text Language" (ui_textLanguage = loc_textLanguage: 0 = the texts of the language, 1 = English, 2.. = the other
// text languages) and the font style (ui_fontStyle - cl_fontStyle) are applied with the language
// (latched, applied by the vid_restart of updateLanguage). The language can be selected only on an install with more
// localized languages and with the texts of the language (ui_languageSelectable); else it is grey, shows the language of
// the install (ui_languageInstalled) and is applied as auto - with other texts it would change only the voices.
// ui_fontStyleAvailable selects the list of the font style by the sets that have the fonts of the texts: 1 = CoD4 and
// Arial (western languages), 2 = Arial only (czech, polish, russian, hungarian), 0 = none (asian - grey "Original", the
// fonts of the game are used).

// ui_language of the current settings: 0 for "auto" (not the resolved language), else loc_language
static int language_getMenuValue()
{
    return language_auto ? 0 : loc_language->value.integer;
}

// Value of loc_language for the menu (getLanguage: ui_language = loc_language), see language_getMenuValue.
// Sets ui_textLanguage and ui_fontStyle too.
// Hooked Dvar_GetInt("loc_language") call of UI_RunMenuScript (getLanguage)
static int language_getMenuLanguage(const char* name)
{
    (void)name;
    Dvar_SetIntByName("ui_textLanguage", language_getTextSetting());
    Dvar_SetIntByName("ui_fontStyle", font_getStyle());
    return language_getMenuValue();
}

// Shows the button "Apply language change" (ui_languagechanged) if the menu differs from the current settings. Vanilla
// compares ui_language with loc_language only: "As installed" while auto would differ from the resolved language, the
// resolved language would not. For "auto", "As installed" and the resolved language are the same.
// 00534780    void UI_VerifyLanguage()
static void UI_VerifyLanguage()
{
    // Call the original function
    ASM_CALL(RETURN_VOID, 0x00534780, 0);

    // CoD2x: "auto", the text language and the font style
    if (!loc_language)
        return;
    int textLanguage = Dvar_GetInt("ui_textLanguage");
    if (textLanguage < 0 || textLanguage >= LANGUAGE_TEXT_COUNT) {
        textLanguage = 0;
        Dvar_SetIntByName("ui_textLanguage", textLanguage);
    }
    // The language: selectable only on an install with more languages and with the texts of the language, else grey
    // with the language of the install
    bool selectable = language_installCount > 1 && textLanguage == 0;
    Dvar_SetIntByName("ui_languageSelectable", selectable ? 1 : 0);
    Dvar_SetIntByName("ui_languageInstalled", language_install);
    int selected = Dvar_GetInt("ui_language"); // after the original, which skipped the languages without assets
    if (!selectable)
        selected = 0; // "As installed" (ui_language is kept for "Same as language")
    int current = language_getMenuValue();
    bool languageChanged = selected != current;
    if (current == 0 && selected == loc_language->value.integer)
        languageChanged = false; // auto: the resolved language is the same as "As installed"
    bool textChanged = textLanguage != language_getTextSetting();

    // The font styles of the texts: the fonts of the text language, else of the selected language
    const languageGame_t* game = language_getGame(selected == 0 ? language_install : selected);
    const char* fontFolder = language_getFontFolder(game->fontFolder, game->codePage);
    if (language_texts[textLanguage].codePage != 0)
        fontFolder = language_getFontFolder(language_texts[textLanguage].fontFolder, language_texts[textLanguage].codePage);
    bool hasFonts[FONT_STYLE_COUNT];
    for (int i = 0; i < FONT_STYLE_COUNT; i++)
        hasFonts[i] = font_hasStyle(i, fontFolder);
    int available = hasFonts[FONT_STYLE_COD4] ? 1 : hasFonts[FONT_STYLE_ARIAL] ? 2 : 0;
    Dvar_SetIntByName("ui_fontStyleAvailable", available);
    // A set without the fonts of the language would show the fonts of the game: "Original" (applied with the language)
    int fontStyle = Dvar_GetInt("ui_fontStyle");
    if (fontStyle < 0 || fontStyle >= FONT_STYLE_COUNT || (available != 0 && !hasFonts[fontStyle])) {
        fontStyle = FONT_STYLE_ORIGINAL;
        Dvar_SetIntByName("ui_fontStyle", fontStyle);
    }
    bool fontStyleChanged = fontStyle != font_getStyle();

    Dvar_SetIntByName("ui_languagechanged", (languageChanged || textChanged || fontStyleChanged) ? 1 : 0);
    // CoD2x: End
}

// updateLanguage: loc_language = ui_language, loc_textLanguage = ui_textLanguage (latched, applied
// by the vid_restart after it), cl_fontStyle = ui_fontStyle
// Hooked Dvar_SetIntByName("loc_language", ui_language) call of UI_RunMenuScript (updateLanguage)
static dvar_t* language_setFromMenu(const char* name, int value)
{
    int textLanguage = Dvar_GetInt("ui_textLanguage");
    if (loc_textLanguage)
        Dvar_SetInt(loc_textLanguage, textLanguage >= 0 && textLanguage < LANGUAGE_TEXT_COUNT ? textLanguage : 0);
    // Not selectable (one language, other texts - the language would change only the voices): the language of the install
    if (textLanguage || language_installCount <= 1)
        value = 0;

    // The font style is registered by the vid_restart after this
    font_setStyleFromMenu(Dvar_GetInt("ui_fontStyle"));
    // "As installed" or the resolved language while auto: stays auto (language_resolveAuto)
    return Dvar_SetIntByName(name, value);
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called every frame on frame start. */
void language_frame() {
    language_share_frame();
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void language_init() {
    // Sent to the server in the userinfo, read by GSC player getLanguage()
    cl_language = Dvar_RegisterString("cl_language", language_getTextName(),(enum dvarFlags_e)(DVAR_USERINFO | DVAR_ROM));

    // The language button of the main menu (ui_mp/main.menu of iw_CoD2x_02): "EN", the popup language_select sets
    // loc_textLanguage and restarts the video
    ui_textLanguageCode = Dvar_RegisterString("ui_textLanguageCode", language_getTextCode(), DVAR_ROM);

    language_share_init();
}

/** Called before the entry point is called. Used to patch the memory. */
void language_patch() {
    // loc_language as an enum with the names of the languages
    patch_call(0x004257e9, (unsigned int)SEH_InitLanguage); // FS_InitFilesystem

    // loc_forceEnglish is not registered and not used (loc_textLanguage english)
    patch_call(0x004ab164, (unsigned int)language_registerForceEnglish); // SEH_InitLanguage
    patch_copy(0x004ab222, (void*)"\x33\xff\xeb\x12", 4);   // SEH_UpdateLanguageInfo: "xor edi, edi; jmp 0x4ab238" over
    patch_nop(0x004ab240, 3);                               // its Dvar_RegisterBool, "add esp, 0xc" of it
    patch_copy(0x004ab4bb, (void*)"\x33\xc9", 2);           // SEH_VerifyLanguageSelection: SE_LoadLanguage(forceEnglish 0)
    patch_nop(0x004ab4bd, 8);                               // "xor ecx, ecx" instead of reading loc_forceEnglish
    patch_call(0x0040d962, (unsigned int)SEH_UpdateLanguageInfo); // vid_restart
    patch_call(0x00425827, (unsigned int)SEH_UpdateLanguageInfo); // FS_InitFilesystem
    patch_call(0x0042598f, (unsigned int)SEH_UpdateLanguageInfo); // FS_Restart
    patch_call(0x00432271, (unsigned int)SEH_UpdateLanguageInfo); // sub_432210

    // loc_language "auto" (0): the language of the localized IWDs of the install; a chosen one from the config
    patch_call(0x004345f0, (unsigned int)language_applyConfig);    // Com_Init, after the config
    patch_call(0x00434acd, (unsigned int)Dvar_WriteVariables);     // Com_WriteConfigToFile

    // Options menu: "As installed" (loc_language auto), "Text Language" (loc_textLanguage), "Font Style"
    // (cl_fontStyle)
    patch_call(0x00535f26, (unsigned int)language_getMenuLanguage); // UI_RunMenuScript - getLanguage
    patch_call(0x00535f3c, (unsigned int)UI_VerifyLanguage);        // UI_RunMenuScript - getLanguage, verifyLanguage
    patch_call(0x00535f89, (unsigned int)language_setFromMenu);     // UI_RunMenuScript - updateLanguage
    patch_call(0x00535f91, (unsigned int)UI_VerifyLanguage);        // UI_RunMenuScript - updateLanguage

    language_str_patch();
    language_assets_patch();
}
