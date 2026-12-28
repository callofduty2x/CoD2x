/*
 * Context menus defined by the scripts, the server side. The client draws them in mss32/context_menu.cpp, the format of the data is in
 * context_menu_format.h.
 *
 *   item = contextMenuAddItem("player", "admin");              // the fields: gsc_context_menu_readItem()
 *   item.text = "Admin";
 *   item.state = "hidden";
 *   item = contextMenuAddItem("player", "admin/kick");         // an item of the submenu "admin"
 *   item.text = "Kick {name}";                                 // {name} = value of the clicked player, a column of the scoreboard
 *   item.icon = "icon_kick";
 *   contextMenuAddItem("player", "-");                         // separator
 *   scoreboardSetContextMenu("player");                        // a click on a player in the scoreboard opens it
 *
 *   self contextMenuSetState("player", "admin", "enabled");             // only for this player
 *   self contextMenuSetState("player", "mark", "disabled", target);     // ... and only when he clicked the target
 *
 * A clicked item is the menu response "contextmenu:player:admin/kick:5" (5 = entity number of the clicked player). CoD2x does not check the
 * rights: a client can send any response and the states only say what is shown, the script has to check everything again.
 */

#include "gsc_context_menu.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "shared.h"
#include "cod2_dvars.h"
#include "cod2_server.h"
#include "context_menu_format.h"
#include "data_format.h"
#include "gsc_player.h"
#include "gsc_struct.h"
#include "server_data.h"


struct gscContextMenuItem_t {
    unsigned int id = 0;                // the structure of the script (gsc_struct.h)
    std::string menu, path;
};

// State of an item for one player
struct gscContextMenuState_t {
    std::string menu, path;
    char state = 'e';
    int target = -1;                    // clicked player, -1 = all of them
};

static std::vector<gscContextMenuItem_t> gsc_context_menu_items;
static std::vector<gscContextMenuState_t> gsc_context_menu_states[MAX_CLIENTS];
static int gsc_context_menu_tags[MAX_CLIENTS];              // number of the player in the slot
static int gsc_context_menu_restartTime = 0;                // server_data_isRestarting(), 0 = none, or the scripts have other menus now


/** Removes the states of a player that match(state) is true for. */
template <typename Match>
static void gsc_context_menu_removeStates(std::vector<gscContextMenuState_t>* states, Match match)
{
    states->erase(std::remove_if(states->begin(), states->end(), match), states->end());
}

/** Removes the items of the menu and their states, NULL = of all menus. */
static void gsc_context_menu_remove(const std::string* menu)
{
    std::vector<gscContextMenuItem_t> kept;
    for (const gscContextMenuItem_t& item : gsc_context_menu_items) {
        if (!menu || item.menu == *menu)
            gsc_struct_release(item.id);
        else
            kept.push_back(item);
    }
    gsc_context_menu_items = kept;
    for (std::vector<gscContextMenuState_t>& states : gsc_context_menu_states)
        gsc_context_menu_removeStates(&states, [&](const gscContextMenuState_t& state) { return !menu || state.menu == *menu; });
}

/** Item of the menu, NULL = there is none. The letter case of the path does not matter. */
static const gscContextMenuItem_t* gsc_context_menu_findItem(const std::string& menu, const std::string& path)
{
    for (const gscContextMenuItem_t& item : gsc_context_menu_items) {
        if (item.menu == menu && !Q_stricmp(item.path.c_str(), path.c_str()))
            return &item;
    }
    return NULL;
}

/** Letter of the state for the format, 0 = unknown. */
static char gsc_context_menu_getState(const std::string& state)
{
    return state == "enabled" || state == "disabled" || state == "hidden" || state == "info" ? state[0] : 0;
}

/** A path is a part of the menu response: letters, digits, "_", one "/" divides the submenu. "-" is a separator. The client checks it too. */
bool gsc_context_menu_isPath(const std::string& path)
{
    std::vector<std::string> parts = data_format_split(path, '/');
    if (parts.size() > 2)
        return false;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i + 1 == parts.size() && parts[i] == "-")
            continue;
        if (!gsc_struct_isName(parts[i]))
            return false;
    }
    return true;
}

/** contextMenuReset([<menu>]): removes the items of the menu (of all menus) and their states. */
void gsc_context_menu_reset()
{
    std::string menu = gsc_struct_getText(gsc_struct_getParamValue(0));
    gsc_context_menu_remove(Scr_GetNumParam() ? &menu : NULL);
}

/**
 * contextMenuAddItem(<menu>, <item>): adds an item under the last one, returns its structure. The item "admin/kick" is in the submenu of the item
 * "admin", "-" and "admin/-" are separators.
 */
void gsc_context_menu_addItem()
{
    gscContextMenuItem_t item;
    item.menu = Scr_GetString(0);
    item.path = Scr_GetString(1);
    if (item.menu.find('/') != std::string::npos || !gsc_context_menu_isPath(item.menu)) {
        Scr_ParamError(0, va("invalid name of a menu '%.100s', use letters, digits and '_'", item.menu.c_str()));
        return;
    }
    if (!gsc_context_menu_isPath(item.path)) {
        Scr_ParamError(1, va("invalid item '%.100s', use letters, digits and '_', \"parent/item\" or \"-\"", item.path.c_str()));
        return;
    }
    if (gsc_context_menu_items.size() >= CONTEXT_MENU_ITEMS_MAX) {
        Scr_Error(va("at most %d items of the context menus", CONTEXT_MENU_ITEMS_MAX));
        return;
    }
    if (item.path.back() != '-' && gsc_context_menu_findItem(item.menu, item.path)) {
        Scr_ParamError(1, va("the menu already has an item '%.100s'", item.path.c_str()));
        return;
    }
    item.id = gsc_struct_create();
    gsc_context_menu_items.push_back(item);
}

/** Entity number of the player given as the parameter: the player, or his number. -1 = something else. */
static int gsc_context_menu_getPlayer(unsigned int param)
{
    VariableValue value = gsc_struct_getParamValue(param);
    int number = -1;
    if (value.type == VAR_INTEGER) {
        number = value.u.intValue;
    } else if (value.type == VAR_POINTER) {
        const scrVariable_t* object = &scrVarGlob[value.u.pointerValue];
        if ((object->status & VAR_MASK) == VAR_ENTITY && object->status >> 8 == 0)
            number = object->u.o.size;
    }
    return number >= 0 && number < MAX_CLIENTS ? number : -1;
}

/**
 * player contextMenuSetState(<menu>, <item>, <state> [, <target>]): the player sees the item in this state instead of the one of the item.
 * state: "enabled", "disabled" (gray), "hidden", "info" (a text that can not be clicked), undefined = as the item.
 * target: only when he clicked this player, it goes before the state without a target.
 */
void gsc_context_menu_playerSetState(scr_entref_t ref)
{
    if (!gsc_player_check(ref))
        return;
    gscContextMenuState_t state;
    state.menu = Scr_GetString(0);
    state.path = Scr_GetString(1);

    const gscContextMenuItem_t* item = gsc_context_menu_findItem(state.menu, state.path);
    if (!item) {
        Scr_ParamError(1, va("the menu '%.100s' does not have an item '%.100s'", state.menu.c_str(), state.path.c_str()));
        return;
    }
    state.path = item->path;

    std::string option = gsc_struct_getOption(gsc_struct_getParamValue(2));
    state.state = gsc_context_menu_getState(option);
    if (!state.state && !option.empty()) {
        Scr_ParamError(2, va("unknown state '%.100s', use \"enabled\", \"disabled\", \"hidden\" or \"info\"", option.c_str()));
        return;
    }
    if (gsc_struct_getParamValue(3).type != VAR_UNDEFINED) {
        state.target = gsc_context_menu_getPlayer(3);
        if (state.target < 0) {
            Scr_ParamError(3, "the target is not a player");
            return;
        }
    }

    std::vector<gscContextMenuState_t>& states = gsc_context_menu_states[ref.entnum];
    gsc_context_menu_removeStates(&states, [&](const gscContextMenuState_t& other) {
        return other.menu == state.menu && other.path == state.path && other.target == state.target;
    });
    if (!state.state)
        return;
    if (states.size() >= CONTEXT_MENU_STATES_MAX) {
        Scr_Error(va("at most %d states of the context menus for one player", CONTEXT_MENU_STATES_MAX));
        return;
    }
    states.push_back(state);
}


// ------------------------------------------------------------------------------------------------------------------------------ data

/**
 * Fields of the structure of an item into its record of the definition:
 *   text     string or &"KEY", {name} is the value of the column "name" of the scoreboard for the clicked player
 *   icon     name of the material, "^1name" = in the color of the code
 *   who      "all" (default), "team" = on mates, "enemy" = on enemies, "spectator" = shown to the viewers of a team with
 *            seesAll (gsc_teams.cpp)
 *   state    "enabled" (default), "disabled", "hidden", "info", see contextMenuSetState
 */
static std::string gsc_context_menu_readItem(const gscContextMenuItem_t& item)
{
    std::string text, icon, who = "all", state = "enabled";
    for (const gscStructField_t& field : gsc_struct_getFields(item.id)) {
        bool ok = true;
        if (field.name == "text") {
            text = gsc_struct_getText(field.value);
        } else if (field.name == "icon") {
            icon = gsc_struct_getText(field.value);
        } else if (field.name == "who") {
            ok = gsc_struct_readOption(field.value, { "all", "team", "enemy", "spectator" }, &who);
        } else if (field.name == "state") {
            ok = gsc_struct_readOption(field.value, { "enabled", "disabled", "hidden", "info" }, &state);
        } else {
            gsc_struct_warn(va("context menu: the item \"%.100s\" has an unknown field .%.100s", item.path.c_str(), field.name.c_str()));
        }
        if (!ok)
            gsc_struct_warn(va("context menu: the item \"%.100s\" has a wrong value .%s = '%.100s'", item.path.c_str(), field.name.c_str(),
                gsc_struct_getText(field.value).c_str()));
    }
    return "|i," + data_format_escape(item.path) + "," + data_format_escape(text) + "," + data_format_escape(icon) + va(",%c,%c", who[0], state[0]);
}

/** True when the menus have changed. */
static bool gsc_context_menu_updateDef()
{
    static std::string lastDef;
    std::string def;
    // The items of one menu behind each other, the number of an item is its place here (gsc_context_menu_makeStates)
    std::stable_sort(gsc_context_menu_items.begin(), gsc_context_menu_items.end(),
        [](const gscContextMenuItem_t& a, const gscContextMenuItem_t& b) { return a.menu < b.menu; });
    for (size_t i = 0; i < gsc_context_menu_items.size(); i++) {
        const gscContextMenuItem_t& item = gsc_context_menu_items[i];
        if (i == 0)
            def = "1";
        if (i == 0 || item.menu != gsc_context_menu_items[i - 1].menu)
            def += "|m," + item.menu;
        def += gsc_context_menu_readItem(item);
    }
    if (!server_data_set(SERVER_DATA_CONTEXT_MENU_DEF, def))
        gsc_struct_warn("context menu: the definition is too long to be sent, the players keep the last one");
    if (def == lastDef)
        return false;
    lastDef = def;

    for (const gscContextMenuItem_t& item : gsc_context_menu_items) {
        size_t slash = item.path.find('/');
        if (slash != std::string::npos && !gsc_context_menu_findItem(item.menu, item.path.substr(0, slash)))
            gsc_struct_warn(va("context menu: the item \"%.100s\" is not shown, the menu does not have its parent item", item.path.c_str()));
    }
    return true;
}

static std::string gsc_context_menu_makeStates(int clientNum)
{
    std::string data;
    for (const gscContextMenuState_t& state : gsc_context_menu_states[clientNum]) {
        for (size_t i = 0; i < gsc_context_menu_items.size(); i++) {
            const gscContextMenuItem_t& item = gsc_context_menu_items[i];
            if (item.menu != state.menu || item.path != state.path)
                continue;
            if (!data.empty())
                data += ',';
            data += va("%d.%c", (int)i, state.state);
            if (state.target >= 0)
                data += va(".%d", state.target);
        }
    }
    return data;
}

/** Called after every game frame of the server. */
void gsc_context_menu_serverFrame()
{
    if (gsc_context_menu_updateDef())
        gsc_context_menu_restartTime = 0;
    if (server_data_isRestarting(gsc_context_menu_restartTime))
        return;
    for (int i = 0; i < sv_maxclients->value.integer; i++)
        server_data_setForClient(i, SERVER_DATA_CONTEXT_MENU_STATES, gsc_context_menu_makeStates(i));
}

/** Number of the player in the slot: the next player in the slot has another one. */
int gsc_context_menu_getTag(int clientNum)
{
    return gsc_context_menu_tags[clientNum];
}

void gsc_context_menu_onClientDisconnect(int clientNum)
{
    gsc_context_menu_tags[clientNum] = (gsc_context_menu_tags[clientNum] + 1) % 1000;
    gsc_context_menu_states[clientNum].clear();
    for (std::vector<gscContextMenuState_t>& states : gsc_context_menu_states)
        gsc_context_menu_removeStates(&states, [&](const gscContextMenuState_t& state) { return state.target == clientNum; });
}

/** Called before the scripts are freed: complete = new map or restart, false = map_restart(true) that keeps the persistent variables. */
void gsc_context_menu_onScriptShutdown(bool complete)
{
    gsc_context_menu_remove(NULL);
    gsc_context_menu_restartTime = complete ? 0 : svs_time;
}


/** True when the menu response is a clicked item. */
bool gsc_context_menu_isResponse(const char* response)
{
    return strncmp(response, CONTEXT_MENU_RESPONSE, strlen(CONTEXT_MENU_RESPONSE)) == 0;
}

/** Cuts the tag of the clicked player from the response of a clicked item, false = there is already somebody else in his slot. */
bool gsc_context_menu_checkResponse(char* response)
{
    char* target = strrchr(response, ':') + 1;
    char* tag = strchr(target, '.');
    if (!tag)
        return true;
    int clientNum = atoi(target);
    if (clientNum < 0 || clientNum >= MAX_CLIENTS || atoi(tag + 1) != gsc_context_menu_tags[clientNum])
        return false;
    *tag = '\0';
    return true;
}
