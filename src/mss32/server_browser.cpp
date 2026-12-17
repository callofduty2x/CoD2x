/*
 * Search in the server browser (menu Join Server, ui_mp/joinserver.menu of iw_CoD2x_02).
 *
 * The search text is in the cvar ui_browserFilterText. The list shows only servers with the text in the hostname, in the
 * map name ("mp_farmhouse") or in the map name the list shows ("Beltot, France"). Upper / lower case and text codes are
 * ignored. The search is applied after the filters of the game (full, empty, gametype, ...).
 *
 * UI_BuildServerDisplayList adds every server that passed the filters of the game by UI_BinaryServerInsertion - the hook
 * skips the others. When the text changes, the list is built again from the servers the client already knows.
 */

#include "server_browser.h"

#include <ctype.h>
#include <string.h>

#include "shared.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"

#define SERVER_BROWSER_TEXT_MAX     256

static dvar_t* ui_browserFilterText;


/** Copies the text without the text codes (^1, $1, ...) and in lower case. */
static void server_browser_normalize(const char* text, char* out, size_t size)
{
    strip_text_codes(text, out, size);
    for (char* p = out; *p; p++)
        *p = (char)tolower((unsigned char)*p);
}

/** True if the text contains the filter (already normalized). */
static bool server_browser_contains(const char* text, const char* filter)
{
    char normalized[SERVER_BROWSER_TEXT_MAX];
    server_browser_normalize(text, normalized, sizeof(normalized));
    return strstr(normalized, filter) != NULL;
}

/** True if the server of the current list (ui_netSource) matches the search text. */
static bool server_browser_isFound(int num)
{
    char filter[SERVER_BROWSER_TEXT_MAX];
    server_browser_normalize(ui_browserFilterText->value.string, filter, sizeof(filter));
    if (filter[0] == '\0')
        return true;

    const serverInfo_t* server = LAN_GetServerPtr(num, ui_netSource->value.integer);
    if (!server)
        return true;

    return server_browser_contains(server->hostName, filter) ||
           server_browser_contains(server->mapName, filter) ||
           server_browser_contains(UI_GetMapDisplayName(server->mapName), filter);
}


// 005364f0    void UI_BinaryServerInsertion(int32_t num)
static void UI_BinaryServerInsertion(int num)
{
    // CoD2x: only the servers that match the search text
    if (!server_browser_isFound(num))
        return;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x005364f0, 1, PUSH(num));
}


/** Called every frame on frame start. */
void server_browser_frame()
{
    // The search text changed: build the list again. The server browser is only in the main menu
    if (ui_browserFilterText->modified && ui_netSource != NULL && clientState == CLIENT_STATE_DISCONNECTED) {
        ui_browserFilterText->modified = false;
        UI_BuildServerDisplayList(1);
    }
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void server_browser_init()
{
    ui_browserFilterText = Dvar_RegisterString("ui_browserFilterText", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
}

/** Called before the entry point is called. Used to patch the memory. */
void server_browser_patch()
{
    patch_call(0x00536a85, (unsigned int)UI_BinaryServerInsertion); // UI_BuildServerDisplayList
}
