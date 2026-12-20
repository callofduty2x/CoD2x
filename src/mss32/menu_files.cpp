/*
 * The files of the main menu are always the ones of CoD2x, then the ones of the original game.
 *
 * Vanilla: a menu file is the first file with its name in the search path - the mod folder (fs_game), then the IWDs of
 * main from the last name to the first one. A mod or an IWD downloaded from a server (zzz_mod.iwd, ~~~mod.iwd) with
 * ui_mp/main.menu, ui_mp/menus.txt, the Options or a header they include replaces the menus of the game, also after
 * the player leaves the server.
 *
 * CoD2x: while UI_Init loads the menus of the main menu (the list ui_mp/menus.txt: the main menu, Options, Join Server,
 * Demos, Mods, the popups), the list, every menu file of it and every file they #include are read only from the CoD2x
 * IWDs and then from the IWDs of the original game. Only these reads are changed: the images and materials of the menus
 * and the menus of a match (ui_mp/ingame.txt, ui_mp/hud.txt, ui_mp/scriptmenus) are read as before, a mod can change
 * them.
 * Debug builds also read loose files of the folder main, to edit the menus without packing them.
 *
 * How: for the time of the read fs_searchpaths is a list of the allowed search paths. Another thread that opens a file
 * in that moment sees the same list - it has every IWD of the game, only a file of a mod would not be found.
 */

#include "menu_files.h"

#include "shared.h"
#include "../shared/cod2_file.h"
#include "../shared/iwd.h"

#define MENU_FILES_MAX_PATHS 256

static bool menu_files_loadingMainMenu = false;     // UI_Init loads the list ui_mp/menus.txt
static searchpath_t* menu_files_savedPaths = NULL;  // fs_searchpaths of the game while the allowed list is used
static searchpath_t menu_files_paths[MENU_FILES_MAX_PATHS];


/** Copies the search paths of the kind into the allowed list, in their order. Returns the new count. */
static int menu_files_addPaths(int count, int kind) {
    for (searchpath_t* sp = menu_files_savedPaths; sp && count < MENU_FILES_MAX_PATHS; sp = sp->next) {
        int spKind = IWD_KIND_OTHER;
        if (sp->iwd)
            spKind = iwd_getKind(sp->iwd);
        #if DEBUG
        else if (sp->dir && FS_FilenameCompare(sp->dir->gamedir, "main") == 0)
            spKind = IWD_KIND_COD2X; // loose files of main, before the IWDs like in the game
        #endif
        if (spKind != kind)
            continue;
        menu_files_paths[count] = *sp;
        menu_files_paths[count].next = NULL;
        if (count > 0)
            menu_files_paths[count - 1].next = &menu_files_paths[count];
        count++;
    }
    return count;
}

/** Files are read only from the CoD2x IWDs and then from the IWDs of the original game, until menu_files_restorePaths. */
static void menu_files_limitPaths() {
    if (menu_files_savedPaths || !fs_searchpaths)
        return;
    menu_files_savedPaths = fs_searchpaths;

    int count = menu_files_addPaths(0, IWD_KIND_COD2X);
    count = menu_files_addPaths(count, IWD_KIND_STOCK);
    if (count == 0) {
        menu_files_savedPaths = NULL; // no IWD of the game is loaded, nothing to limit to
        return;
    }
    fs_searchpaths = menu_files_paths;
}

static void menu_files_restorePaths() {
    if (!menu_files_savedPaths)
        return;
    fs_searchpaths = menu_files_savedPaths;
    menu_files_savedPaths = NULL;
}


// 00546350    MenuList* UI_LoadMenus(char* menuFile, int32_t imageTrack)
// Hooked in UI_Init: the list of the menus of the main menu, "ui_mp/menus.txt".
static void* UI_LoadMenus(const char* menuFile, int32_t imageTrack) {
    // CoD2x: the files of the main menu are not read from mods
    menu_files_loadingMainMenu = true;
    // CoD2x: End

    // Call the original function
    void* ret;
    ASM_CALL(RETURN(ret), 0x00546350, 2, PUSH(menuFile), PUSH(imageTrack));

    menu_files_loadingMainMenu = false;
    return ret;
}

// 00422700    int32_t FS_FOpenFileRead(char* qpath, int32_t* file @ ebx, int32_t uniqueFILE, int32_t thread)
// Hooked in UI_LoadMenus: opens the list of the menus.
static int UI_LoadMenus_FS_FOpenFileRead(const char* qpath, int32_t* file, int32_t uniqueFILE, int32_t thread) {
    if (menu_files_loadingMainMenu)
        menu_files_limitPaths();

    // Call the original function
    int ret = FS_FOpenFileRead(qpath, file, uniqueFILE, thread);

    menu_files_restorePaths();
    return ret;
}

static int UI_LoadMenus_FS_FOpenFileRead_Win32(const char* qpath, int32_t uniqueFILE, int32_t thread) {
    int32_t* file;
    ASM( movr, file, "ebx" );

    return UI_LoadMenus_FS_FOpenFileRead(qpath, file, uniqueFILE, thread);
}

// 00443030    script_t* LoadScriptFile(char* filename)
// Reads a file of the menu parser: a menu file (PC_LoadSourceHandle) or a file it includes (#include).
static void* LoadScriptFile(const char* filename) {
    if (menu_files_loadingMainMenu)
        menu_files_limitPaths();

    // Call the original function
    void* ret;
    ASM_CALL(RETURN(ret), 0x00443030, 1, PUSH(filename));

    menu_files_restorePaths();
    return ret;
}


/** Called every frame on frame start. */
void menu_files_frame() {
    // An error while a file was read (Com_Error jumps out of the hooks) must not leave the allowed list in use
    menu_files_restorePaths();
    menu_files_loadingMainMenu = false;
}

/** Called before the entry point is called. Used to patch the memory. */
void menu_files_patch() {
    patch_call(0x0053810e, (unsigned int)UI_LoadMenus);                         // in UI_Init: "ui_mp/menus.txt"
    patch_call(0x00546383, (unsigned int)UI_LoadMenus_FS_FOpenFileRead_Win32);  // in UI_LoadMenus: the list file
    patch_call(0x004414c7, (unsigned int)LoadScriptFile);                       // in PC_LoadSource (004414c0): a menu file
    patch_call(0x0043e8a6, (unsigned int)LoadScriptFile);                       // in PC_Directive_include (0043e830): #include "file"
    patch_call(0x0043e9c9, (unsigned int)LoadScriptFile);                       // in PC_Directive_include: #include <file>
}
