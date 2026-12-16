/*
 * New keywords of menuDef in the menu files.
 *
 * Vanilla: the keywords of menuDef are in the fixed table menuParseKeywords (005dd1c0, ends with a NULL keyword).
 * Menu_SetupKeywordHash (005442b0) links them into menuParseKeywordHash - 512 lists by KeywordHash_Key, chained by
 * keywordHash_t::next - when the menus of a display context are set up (UI_Init, CG_Init, Menu_Setup). Menu_Parse (00545e80)
 * looks every keyword of a menuDef up there (case insensitive) and calls its function with the menu and the file handle;
 * an unknown keyword is an error ("unknown menu keyword").
 *
 * CoD2x: the keywords added by menu_keyword_add are linked into menuParseKeywordHash after every build, so Menu_Parse finds
 * them like the keywords of the game. Their functions read their values with PC_ReadTokenHandle.
 */

#include "menu_keyword.h"

#include "shared.h"
#include "../shared/cod2_common.h"


static keywordHash_t* menu_keyword_keywords[MENU_KEYWORD_MAX];
static int menu_keyword_count = 0;


/** Adds a keyword of menuDef. Call it in a *_patch() function - before the menus are loaded; the keyword must stay in memory. */
void menu_keyword_add(keywordHash_t* keyword)
{
    if (menu_keyword_count >= MENU_KEYWORD_MAX) {
        Com_Error(ERR_FATAL, "menu_keyword_add: too many keywords (%s)", keyword->keyword);
        return;
    }
    menu_keyword_keywords[menu_keyword_count++] = keyword;
}


// 005442b0    void Menu_SetupKeywordHash()
static void Menu_SetupKeywordHash()
{
    // Call the original function
    ASM_CALL(RETURN_VOID, 0x005442b0);

    // CoD2x: the keywords of CoD2x - linked into their lists of the hash that was just built
    for (int i = 0; i < menu_keyword_count; i++) {
        keywordHash_t* keyword = menu_keyword_keywords[i];
        int key = KeywordHash_Key(keyword->keyword);
        keyword->next = menuParseKeywordHash[key];
        menuParseKeywordHash[key] = keyword;
    }
    // CoD2x: End
}


/** Called before the entry point is called. Used to patch the memory. */
void menu_keyword_patch()
{
    patch_call(0x004c1148, (unsigned int)Menu_SetupKeywordHash);    // CG_Init (004c0dd0, inlined Menu_Setup)
    patch_call(0x00538032, (unsigned int)Menu_SetupKeywordHash);    // UI_Init (00537fb0, inlined Menu_Setup)
    patch_call(0x00539b83, (unsigned int)Menu_SetupKeywordHash);    // Menu_Setup (00539b70)
}
