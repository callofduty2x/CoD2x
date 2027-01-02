/*
 * Choose version: the player installs another version of CoD2x, an older or a newer one. The button Choose version of the
 * versions dialog (menu "cod2x_versions" in ui_mp/auto_update.menu) opens the list of the versions, the selected one is
 * installed like an update: its mss32.dll is downloaded, replaces the running one and the game restarts.
 *
 * The versions are in the response with the release notes (ownerdraw_release_notes.cpp): the ones with "downloadUrl".
 * The master server gives it only to versions that are not force-updated. The installed version is in the list too, it can
 * not be chosen. Without another one the button is not shown (ui_versionSelectAvailable).
 *
 * The buttons run "version_select <action>". A server can run commands on the client too, so they work only while their menu
 * is open, and the address of the DLL is in no cvar.
 */

#include "version_select.h"

#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "menu_feeder.h"
#include "menu_helper.h"
#include "ownerdraw.h"
#include "ownerdraw_release_notes.h"
#include "registry.h"
#include "updater.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_menu.h"

#define VERSION_SELECT_MENU_VERSIONS "cod2x_versions"
#define VERSION_SELECT_MENU          "cod2x_version_select"
#define VERSION_SELECT_MENU_CONFIRM  "cod2x_version_confirm"

enum versionSelectColumn_e {
    VERSION_SELECT_COLUMN_VERSION,
    VERSION_SELECT_COLUMN_DATE,
    VERSION_SELECT_COLUMN_COUNT
};

static dvar_t* ui_versionSelectAvailable;                   // the versions dialog shows the button
static dvar_t* ui_versionSelectInstalled;                   // the selected row is the installed version, Install is hidden
static std::vector<versionSelect_t> version_select_versions;
static versionSelect_t version_select_chosen;               // the one of the question


/** True for the version that runs now, it has no address. */
static bool version_select_isInstalled(const versionSelect_t& version)
{
    return version.url.empty();
}

/** True for a test version ("1.4.7.1-test.3"). */
static bool version_select_isTest(const versionSelect_t& version)
{
    return version.version.find("-test") != std::string::npos;
}

/** Sets the versions the master server offers and the installed one, newest first. */
void version_select_setVersions(const std::vector<versionSelect_t>& versions)
{
    version_select_versions = versions;

    // A build that is not released yet is not known by the master server
    size_t pos = 0;
    while (pos < versions.size() && version_compare(versions[pos].version.c_str(), APP_VERSION) > 0)
        pos++;
    if (pos == versions.size() || !version_select_isInstalled(versions[pos]))
        version_select_versions.insert(version_select_versions.begin() + pos, { APP_VERSION, "", "" });

    Dvar_SetBool(ui_versionSelectAvailable, version_select_versions.size() > 1);
}

int version_select_getRowCount()
{
    return (int)version_select_versions.size();
}

/** Text of a column of the list, called by UI_FeederItemText. The installed version has the color it has in the release notes. */
const char* version_select_itemText(itemDef_t* item, int column, int index)
{
    static std::string text; // drawn after the return
    const listBoxDef_t* listBox = item ? (const listBoxDef_t*)item->listBoxData : NULL;
    if (!listBox || column < 0 || column >= VERSION_SELECT_COLUMN_COUNT || column >= listBox->numColumns || index < 0 || index >= version_select_getRowCount())
        return NULL;
    const versionSelect_t& version = version_select_versions[index];

    static const float textColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const float installedColor[4] = { 0.98f, 0.827f, 0.58f, 1.0f }; // GLOBAL_FOCUSED_COLOR
    memcpy(item->window.foreColor, version_select_isInstalled(version) ? installedColor : textColor, sizeof(item->window.foreColor));

    text = column == VERSION_SELECT_COLUMN_VERSION ? version.version : version.date;
    menu_helper_fitColumn(text, item, column);
    return text.c_str();
}

/** True when servers with the installed version do not let in clients with the older version: the third number is lower. */
static bool version_select_isRefused(const std::string& version)
{
    int protocol = 0;
    sscanf(version.c_str(), "%*d.%*d.%d", &protocol);
    return protocol < APP_VERSION_PROTOCOL && version_compare(version.c_str(), APP_VERSION) < 0;
}

/** Draws the question. */
void version_select_drawPopup(const ownerDraw_t& draw)
{
    std::string text = "Install this version and restart the game?";
    if (version_select_isTest(version_select_chosen))
        text += " It is a test version, it can have bugs.";
    if (version_select_isRefused(version_select_chosen.version))
        text += " You will not be able to join servers with CoD2x 1.4." TOSTRING(APP_VERSION_PROTOCOL) ".";
    menu_helper_drawPopupText(draw, text, "CoD2x " + version_select_chosen.version);
}

/** The selected version, NULL when the list is not open. */
static const versionSelect_t* version_select_getSelected()
{
    itemDef_t* list = menu_helper_getList(VERSION_SELECT_MENU, FEEDER_VERSIONS);
    if (!list || list->cursorPos < 0 || list->cursorPos >= version_select_getRowCount())
        return NULL;
    return &version_select_versions[list->cursorPos];
}

/** Opens the list, the newest version that is not installed is selected. */
static void version_select_open()
{
    menu_helper_runScript(VERSION_SELECT_MENU_VERSIONS, "open " VERSION_SELECT_MENU);
    itemDef_t* list = menu_helper_getList(VERSION_SELECT_MENU, FEEDER_VERSIONS);
    if (!list || version_select_getRowCount() < 2)
        return; // nothing to choose from, the button is hidden
    menu_helper_selectRow(list, version_select_isInstalled(version_select_versions[0]) ? 1 : 0, version_select_getRowCount());
}

/** Asks whether to install the selected version. */
static void version_select_ask()
{
    const versionSelect_t* selected = version_select_getSelected();
    if (!selected || version_select_isInstalled(*selected))
        return;
    version_select_chosen = *selected;
    menu_helper_runScript(VERSION_SELECT_MENU, "open " VERSION_SELECT_MENU_CONFIRM);
}

/** Installs the chosen version and restarts the game. Blocks until it is downloaded, ends in Com_Error when it fails. */
static void version_select_install()
{
    Com_Printf("CoD2x: Change of the version %s -> %s\n", APP_VERSION, version_select_chosen.version.c_str());
    updater_install(version_select_chosen.url.c_str(), version_select_chosen.version.c_str(), ownerdraw_release_notes_getTestUrl().empty());

    // The player wanted it: an older version does not warn that it was downgraded
    registry_setVersion(version_select_chosen.version.c_str());
    updater_restartGame();
}

static void version_select_command()
{
    std::string action = Cmd_Argv(1);

    if (action == "open" && menu_helper_getOpenMenu(VERSION_SELECT_MENU_VERSIONS)) {
        version_select_open();
    } else if (action == "ask" && menu_helper_getOpenMenu(VERSION_SELECT_MENU)) {
        version_select_ask();
    } else if (action == "yes" && menu_helper_getOpenMenu(VERSION_SELECT_MENU_CONFIRM)) {
        menu_helper_runScript(VERSION_SELECT_MENU_CONFIRM, "close " VERSION_SELECT_MENU_CONFIRM);
        version_select_install();
    } else {
        Com_Printf("version_select: used by the menu with the CoD2x versions\n");
    }
}

/** Key of the open menu: the list gets the keys wherever the cursor is. */
bool version_select_handleKey(menuDef_t* menu, int key, int down)
{
    if (!down || !menu || !menu->window.name || _stricmp(menu->window.name, VERSION_SELECT_MENU) != 0)
        return false;

    itemDef_t* list = menu_helper_getList(VERSION_SELECT_MENU, FEEDER_VERSIONS);
    if (!list)
        return false;
    if (menu_helper_handleListKey(list, key, version_select_getRowCount()))
        return true;
    // Also when a button has the focus: it is Cancel after Install was hidden (the installed version was selected)
    if (key == K_ENTER || key == K_KP_ENTER) {
        Cbuf_AddText("version_select ask\n");
        return true;
    }
    return false;
}

/** Called every frame on frame start. */
void version_select_frame()
{
    if (const versionSelect_t* selected = version_select_getSelected())
        Dvar_SetBool(ui_versionSelectInstalled, version_select_isInstalled(*selected));
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void version_select_init()
{
    ui_versionSelectAvailable = Dvar_RegisterBool("ui_versionSelectAvailable", false, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_versionSelectInstalled = Dvar_RegisterBool("ui_versionSelectInstalled", false, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    Dvar_SetBool(ui_versionSelectAvailable, false); // hot reload: the versions are not known
    Cmd_AddCommand("version_select", version_select_command);
}
