/*
 * The new menuDef keyword soundloopdvar: a soundloop with the volume of a dvar.
 *
 *   menuDef
 *   {
 *       name        main
 *       //soundloop     "music_mainmenu_mp"
 *       soundloopdvar   "music_mainmenu_mp", "snd_volumeMainMenu"     // CoD2x: 0 = not played (the comma is optional)
 *       ...
 *
 * Vanilla: a menu with "soundloop <alias>" plays its looping alias when it is opened (Menus_Open 0053e4e0) and again in
 * every frame it is drawn (Menu_PaintAll 00542740, Menu_Paint 00542550) - all with UI_PlayLocalSoundAliasByName (004159b0),
 * inlined in Menus_Open and in the second loop of Menu_PaintAll (the open menus, the main menu). A looping alias that already
 * plays is not started again, the sound system only marks it as still wanted in this frame and sets the volume of its channel
 * from the alias again (0044d180); SND_UpdateLoopingSounds (0044e720) stops a looping sound nobody marked. So the soundloop
 * plays while the menu is drawn and ends when it is closed.
 *
 * CoD2x: soundloopdvar sets the soundloop of the menu like soundloop does (MenuParse_soundLoop 00543fd0: menuDef_t::soundName)
 * and keeps the alias with its dvar. All three copies of UI_PlayLocalSoundAliasByName pick the alias with
 * Com_PickSoundAliasFromList: an alias of soundloopdvar is played with the volume of the alias times the value of the dvar - as a
 * copy of the alias with the volume range scaled (the copy keeps the name pointer, so the playing loop is still the same sound
 * for 0044d180). Value 0 = the alias is not picked, nothing is played and the playing loop is stopped. A change of the dvar
 * applies at once. A dvar that does not exist = 1.
 *
 * CoD2x registers snd_volumeMainMenu (0 .. 1, default 0 = no music) for the music of ui_mp/main.menu.
 */

#include "menu_soundloopdvar.h"

#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "menu_keyword.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_menu.h"
#include "../shared/cod2_player.h"
#include "../shared/cod2_shared.h"


#define MENU_SOUNDLOOPDVAR_MAX      16
#define MENU_SOUNDLOOPDVAR_NAME     64

// A soundloopdvar of the menu files: the alias and the dvar of its volume
struct menu_soundloopdvar_t {
    char alias[MENU_SOUNDLOOPDVAR_NAME];
    char dvar[MENU_SOUNDLOOPDVAR_NAME];
    snd_alias_t scaledAlias;        // the alias with the volume of the dvar - a playing channel points to it
};
static menu_soundloopdvar_t menu_soundloopdvars[MENU_SOUNDLOOPDVAR_MAX];

static dvar_t* snd_volumeMainMenu = NULL;   // 0 .. 1, the volume of the music of the main menu (soundloopdvar of ui_mp/main.menu)


/** The soundloopdvar of an alias, NULL if it has none. */
static menu_soundloopdvar_t* menu_soundloopdvar_find(const char* alias)
{
    for (int i = 0; i < MENU_SOUNDLOOPDVAR_MAX; i++) {
        if (menu_soundloopdvars[i].alias[0] && Q_stricmp(menu_soundloopdvars[i].alias, alias) == 0)
            return &menu_soundloopdvars[i];
    }
    return NULL;
}

/** Adds the soundloopdvar of an alias, or changes its dvar (the same alias in another menu = the dvar of the last one). */
static void menu_soundloopdvar_add(const char* alias, const char* dvar)
{
    menu_soundloopdvar_t* soundloopdvar = menu_soundloopdvar_find(alias);
    for (int i = 0; soundloopdvar == NULL && i < MENU_SOUNDLOOPDVAR_MAX; i++) {
        if (menu_soundloopdvars[i].alias[0] == '\0')
            soundloopdvar = &menu_soundloopdvars[i];
    }
    if (soundloopdvar == NULL) {
        Com_Printf("^3Warning: too many aliases of soundloopdvar, \"%s\" is played without its dvar\n", alias);
        return;
    }
    strncpy(soundloopdvar->alias, alias, sizeof(soundloopdvar->alias) - 1);
    soundloopdvar->alias[sizeof(soundloopdvar->alias) - 1] = '\0';
    strncpy(soundloopdvar->dvar, dvar, sizeof(soundloopdvar->dvar) - 1);
    soundloopdvar->dvar[sizeof(soundloopdvar->dvar) - 1] = '\0';
}

/** The volume of a soundloopdvar: the value of its dvar (float, int, bool or a number in a string), 1 if the dvar does not exist. */
static float menu_soundloopdvar_getVolume(const menu_soundloopdvar_t* soundloopdvar)
{
    dvar_t* dvar = Dvar_GetDvarByName(soundloopdvar->dvar);
    if (dvar == NULL)
        return 1.0f;
    switch (dvar->type) {
        case DVAR_TYPE_FLOAT:   return dvar->value.decimal;
        case DVAR_TYPE_INT:     return (float)dvar->value.integer;
        case DVAR_TYPE_BOOL:    return dvar->value.boolean ? 1.0f : 0.0f;
        case DVAR_TYPE_STRING:  return dvar->value.string ? (float)atof(dvar->value.string) : 1.0f;
        default:                return 1.0f;
    }
}


/**
 * soundloopdvar "<alias>", "<dvar>" of a menuDef: the soundloop of the menu (like soundloop) with the volume of the dvar.
 * Called by Menu_Parse like the keywords of the game (menu_keyword.cpp).
 */
static int menu_soundloopdvar_parse(menuDef_t* menu, int handle)
{
    pc_token_t alias;
    pc_token_t dvar;
    if (!PC_ReadTokenHandle(handle, &alias))
        return 0;
    if (!PC_ReadTokenHandle(handle, &dvar))
        return 0;
    if (strcmp(dvar.string, ",") == 0 && !PC_ReadTokenHandle(handle, &dvar))  // the comma is optional
        return 0;

    // An empty alias leaves the menu without a soundloop, like MenuParse_soundLoop
    if (alias.string[0] == '\0')
        return 1;

    menu->soundName = String_Alloc(alias.string);
    menu_soundloopdvar_add(alias.string, dvar.string);
    return 1;
}

static keywordHash_t menu_soundloopdvar_keyword = { "soundloopdvar", menu_soundloopdvar_parse, NULL };


// 0042e6b0    void* Com_PickSoundAliasFromList(void* aliasList @ edi)
static snd_alias_t* Com_PickSoundAliasFromList(snd_alias_list_t* aliasList)
{
    // CoD2x: the volume of an alias of soundloopdvar, 0 = not played
    menu_soundloopdvar_t* soundloopdvar = (aliasList && aliasList->aliasName) ? menu_soundloopdvar_find(aliasList->aliasName) : NULL;
    float volume = soundloopdvar ? menu_soundloopdvar_getVolume(soundloopdvar) : 1.0f;
    if (volume <= 0.0f)
        return NULL;
    // CoD2x: End

    // Call the original function
    snd_alias_t* alias;
    ASM_CALL(RETURN(alias), 0x0042e6b0, 0, EDI(aliasList));

    // CoD2x: the alias with the volume range scaled, copied again in every frame (the aliases are loaded again with the
    // sounds - snd_restart, a map)
    if (soundloopdvar && alias && volume != 1.0f) {
        soundloopdvar->scaledAlias = *alias;
        soundloopdvar->scaledAlias.volMin = alias->volMin * volume;
        soundloopdvar->scaledAlias.volMax = alias->volMax * volume;
        alias = &soundloopdvar->scaledAlias;
    }
    // CoD2x: End

    return alias;
}

static snd_alias_t* Com_PickSoundAliasFromList_Win32()
{
    snd_alias_list_t* aliasList;
    ASM( movr, aliasList, "edi" );

    return Com_PickSoundAliasFromList(aliasList);
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void menu_soundloopdvar_init()
{
    snd_volumeMainMenu = Dvar_RegisterFloat("snd_volumeMainMenu", 0.0f, 0.0f, 1.0f, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
}

/** Called before the entry point is called. Used to patch the memory. */
void menu_soundloopdvar_patch()
{
    menu_keyword_add(&menu_soundloopdvar_keyword);

    patch_call(0x004159c0, (unsigned int)Com_PickSoundAliasFromList_Win32);  // UI_PlayLocalSoundAliasByName (004159b0) - the soundloop of Menu_Paint and the first loop of Menu_PaintAll
    patch_call(0x0053e598, (unsigned int)Com_PickSoundAliasFromList_Win32);  // Menus_Open (0053e4e0, inlined UI_PlayLocalSoundAliasByName) - the soundloop when the menu is opened
    patch_call(0x00542ae3, (unsigned int)Com_PickSoundAliasFromList_Win32);  // Menu_PaintAll (00542740, inlined UI_PlayLocalSoundAliasByName) - the soundloop of the open menus
}
