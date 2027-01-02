/*
 * Film tweaks per map: a map can have its own values of r_filmTweak* (a dark map brighter, a snow map with less contrast).
 *
 * Sets
 * There is the default set and a set for every map the player saved one for. The cvars r_filmTweak* always have the values
 * of the edited set: the one the map of the client uses (its own one, or the default one - also in the main menu), and
 * while the menu of the film tweaks is open the selected row of its list. So the pass, the sliders of the options, the
 * console and the warning (filmtweak.cpp) work with the cvars as before:
 *   - the map changes, the menu is closed: the cvars get the values of the set of the map
 *   - a row of the list is selected: the cvars get its values, the picture shows them
 *   - a cvar changes (a slider, the console): the new value is stored into the edited set
 * r_filmTweakEnable is not a part of a set, it turns all of them off.
 * Example: default contrast 1.0. On mp_toujane "Save for this map", then contrast 1.4 - mp_toujane has 1.4, the default
 * stays 1.0. On mp_carentan the cvar is 1.0 again, back on mp_toujane 1.4.
 *
 * Config
 * The sets are saved in the config of the player (config_mp.cfg), so a copied config has them. No own file. A map is one
 * cvar with the names of the values in it, a value that is missing has the default of its cvar:
 *   seta r_filmTweakMap_mp_toujane "contrast 1.4 brightness 0.05 gamma 1 saturation 1 skySaturation 1 color 1 1 1 darkTint 1 1 1 lightTint 1 1 1"
 *   seta r_filmTweakDefault "contrast 1 brightness 0 ..."
 * r_filmTweakMap_<map> is not registered: the config makes it as a text cvar (DVAR_EXTERNAL) and the game writes it back
 * because of DVAR_ARCHIVE, also the original game and an older CoD2x. Not 9 cvars a map: the game has 1280 cvars at most.
 * r_filmTweakDefault is the default set. It is needed because the config saves r_filmTweak* with the values of the set in
 * use, which can be the ones of a map. It is empty while no map has a set - the default set are the cvars r_filmTweak*
 * then, as before.
 * The cvars of the sets are read at the start and again when something else changes them (exec of a config with them,
 * the console), so such sets are used and not lost by the next save.
 *
 * Menu
 * Options - Graphics - Filmtweaks has the list of the sets (FEEDER_FILMTWEAK_MAPS, menu_feeder.cpp), the one the map uses
 * is green. When it is opened the set the map uses is selected, a line under the sliders says which set is
 * edited (ui_filmTweakMapEditing). The buttons run "filmtweak_maps <action>". A server can run commands on the client too,
 * so they work only while the menu is open.
 */

#include "filmtweak_maps.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>

#include "shared.h"
#include "filmtweak.h"
#include "menu_feeder.h"
#include "menu_helper.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_math.h"
#include "../shared/cod2_menu.h"

#define FILMTWEAK_MAPS_MENU         "options_graphics_filmtweaks"
#define FILMTWEAK_MAPS_CVAR         "r_filmTweakMap_"   // + the map: the cvar of the set of a map
#define FILMTWEAK_MAPS_MAX          64          // sets of maps at most, each one is a cvar (the game has 1280 at most)
#define FILMTWEAK_MAPS_SAVE_DELAY   500         // ms after the last change the cvars are written (a slider is dragged)
#define FILMTWEAK_MAPS_VALUES       14

enum filmtweakMapsColumn_e {
    FILMTWEAK_MAPS_COLUMN_MAP,
    FILMTWEAK_MAPS_COLUMN_CONTRAST,
    FILMTWEAK_MAPS_COLUMN_BRIGHTNESS,
    FILMTWEAK_MAPS_COLUMN_GAMMA,
    FILMTWEAK_MAPS_COLUMN_SATURATION,
    FILMTWEAK_MAPS_COLUMN_COUNT
};

// The values of a set, in the order of filmtweak_maps_names
union filmtweak_maps_values_t {
    struct {
        float contrast, brightness, gamma, saturation, skySaturation;
        float color[3], darkTint[3], lightTint[3];
    };
    float values[FILMTWEAK_MAPS_VALUES];
};
static_assert(sizeof(filmtweak_maps_values_t) == FILMTWEAK_MAPS_VALUES * sizeof(float), "filmtweak_maps_values_t");

struct filmtweak_maps_set_t {
    std::string map;    // "" = the default set, always the first one
    filmtweak_maps_values_t values;
};

// The names of the values in the cvar of a set: the name, the first value and the count of the values
static const struct { const char* name; int first; int count; } filmtweak_maps_names[] = {
    { "contrast", 0, 1 }, { "brightness", 1, 1 }, { "gamma", 2, 1 }, { "saturation", 3, 1 }, { "skySaturation", 4, 1 },
    { "color", 5, 3 }, { "darkTint", 8, 3 }, { "lightTint", 11, 3 },
};

static dvar_t* r_filmTweakDefault;          // the default set while a map has its own one, else ""
static dvar_t* ui_filmTweakMapCanSave;      // 1 = the client is on a map without its own set (the button Save for this map)
static dvar_t* ui_filmTweakMapEditing;      // the line of the menu: "You are editing the values of the map: mp_toujane"
static dvar_t* ui_filmTweakMapCanDelete;    // 1 = the selected row is a set of a map (the button Delete)

static std::vector<filmtweak_maps_set_t> filmtweak_maps_sets;  // the default set, then the maps by the name
static bool filmtweak_maps_loaded = false;
static std::vector<dvar_t*> filmtweak_maps_cvars;   // the cvars of the sets, their flag modified = changed by something else
static int filmtweak_maps_dvarCount = 0;        // dvar_count when they were searched, another one = there can be a new one
static std::string filmtweak_maps_defaultText;  // r_filmTweakDefault as it was read or written the last time
static std::string filmtweak_maps_map;          // the map the client is on, "" for none
static std::string filmtweak_maps_usedMap;      // the map of the set the map of the client uses, "" = the default set
static std::string filmtweak_maps_editedMap;    // the map of the set the cvars have the values of, "" = the default set
static std::string filmtweak_maps_selectedMap;  // the selected row of the list
static int filmtweak_maps_saveTime = 0;         // com_frameTime the cvars are written at, 0 = nothing to write


// ======================================================================================================
// Sets
// ======================================================================================================

/** The values of the cvars. */
static filmtweak_maps_values_t filmtweak_maps_getCvars()
{
    filmtweak_maps_values_t v;
    v.contrast = r_filmTweakContrast->value.decimal;
    v.brightness = r_filmTweakBrightness->value.decimal;
    v.gamma = r_filmTweakGamma->value.decimal;
    v.saturation = r_filmTweakSaturation->value.decimal;
    v.skySaturation = r_filmTweakSkySaturation->value.decimal;
    memcpy(v.color, r_filmTweakColor->value.vec3, sizeof(v.color));
    memcpy(v.darkTint, r_filmTweakDarkTint->value.vec3, sizeof(v.darkTint));
    memcpy(v.lightTint, r_filmTweakLightTint->value.vec3, sizeof(v.lightTint));
    return v;
}

static void filmtweak_maps_setCvars(const filmtweak_maps_values_t& v)
{
    Dvar_SetFloat(r_filmTweakContrast, v.contrast);
    Dvar_SetFloat(r_filmTweakBrightness, v.brightness);
    Dvar_SetFloat(r_filmTweakGamma, v.gamma);
    Dvar_SetFloat(r_filmTweakSaturation, v.saturation);
    Dvar_SetFloat(r_filmTweakSkySaturation, v.skySaturation);
    Dvar_SetVec3(r_filmTweakColor, v.color[0], v.color[1], v.color[2]);
    Dvar_SetVec3(r_filmTweakDarkTint, v.darkTint[0], v.darkTint[1], v.darkTint[2]);
    Dvar_SetVec3(r_filmTweakLightTint, v.lightTint[0], v.lightTint[1], v.lightTint[2]);
}

/** The defaults of the cvars. */
static filmtweak_maps_values_t filmtweak_maps_getDefaults()
{
    filmtweak_maps_values_t v;
    v.contrast = r_filmTweakContrast->defaultValue.decimal;
    v.brightness = r_filmTweakBrightness->defaultValue.decimal;
    v.gamma = r_filmTweakGamma->defaultValue.decimal;
    v.saturation = r_filmTweakSaturation->defaultValue.decimal;
    v.skySaturation = r_filmTweakSkySaturation->defaultValue.decimal;
    memcpy(v.color, r_filmTweakColor->defaultValue.vec3, sizeof(v.color));
    memcpy(v.darkTint, r_filmTweakDarkTint->defaultValue.vec3, sizeof(v.darkTint));
    memcpy(v.lightTint, r_filmTweakLightTint->defaultValue.vec3, sizeof(v.lightTint));
    return v;
}

/** The values inside of the limits of their cvars (a config changed by hand). */
static void filmtweak_maps_clamp(filmtweak_maps_values_t* v)
{
    v->contrast = fclamp(v->contrast, 0.0f, 4.0f);
    v->brightness = fclamp(v->brightness, -1.0f, 1.0f);
    v->gamma = fclamp(v->gamma, 0.5f, 2.0f);
    for (int i = 3; i < FILMTWEAK_MAPS_VALUES; i++)     // the saturations and the colors
        v->values[i] = fclamp(v->values[i], 0.0f, 2.0f);
}

static bool filmtweak_maps_isEqual(const filmtweak_maps_values_t& a, const filmtweak_maps_values_t& b)
{
    return memcmp(a.values, b.values, sizeof(a.values)) == 0;
}

/** The set of the map ("" = the default set), NULL if the map has none. */
static filmtweak_maps_set_t* filmtweak_maps_find(const std::string& map)
{
    for (auto& set : filmtweak_maps_sets) {
        if (set.map == map)
            return &set;
    }
    return NULL;
}

/** Adds the set of the map or replaces its values; the maps stay sorted by the name behind the default set. */
static void filmtweak_maps_store(const std::string& map, const filmtweak_maps_values_t& values)
{
    filmtweak_maps_set_t* set = filmtweak_maps_find(map);
    if (set) {
        set->values = values;
        return;
    }
    auto place = filmtweak_maps_sets.begin();
    while (place != filmtweak_maps_sets.end() && (place->map.empty() || place->map < map))
        ++place;
    filmtweak_maps_sets.insert(place, { map, values });
}

/** The set of the map ("" = the default set, also when the map has none) is the edited one: the cvars get its values. */
static void filmtweak_maps_edit(const std::string& map)
{
    const filmtweak_maps_set_t* set = filmtweak_maps_find(map);
    filmtweak_maps_editedMap = set ? map : "";
    filmtweak_maps_setCvars(set ? set->values : filmtweak_maps_sets[0].values);
}

/** True for a name of a map that can be a part of the name of a cvar in a config. */
static bool filmtweak_maps_isName(const std::string& map)
{
    if (map.empty() || map.size() > 48)
        return false;
    for (char c : map) {
        if (!isalnum((unsigned char)c) && c != '_' && c != '-' && c != '.')
            return false;
    }
    return true;
}

/** The map the client is on ("mp_toujane" of "maps/mp/mp_toujane.bsp") in lower case, "" for none. */
static std::string filmtweak_maps_getMap()
{
    if (clientState != CLIENT_STATE_ACTIVE)
        return "";
    char path[sizeof(cgs.mapname) + 1] = {};
    memcpy(path, cgs.mapname, sizeof(cgs.mapname));

    const char* name = strrchr(path, '/');
    std::string map = name ? name + 1 : path;
    size_t extension = map.rfind('.');
    if (extension != std::string::npos)
        map.resize(extension);
    for (char& c : map)
        c = (char)tolower((unsigned char)c);
    return filmtweak_maps_isName(map) ? map : "";
}


// ======================================================================================================
// Config
// ======================================================================================================

/** The text of the cvar of a set: "contrast 1.4 brightness 0.05 ... lightTint 1 1 1". */
static std::string filmtweak_maps_toText(const filmtweak_maps_values_t& v)
{
    std::string text;
    for (const auto& name : filmtweak_maps_names) {
        if (!text.empty())
            text += ' ';
        text += name.name;
        for (int i = 0; i < name.count; i++) {
            char value[32];
            snprintf(value, sizeof(value), " %g", v.values[name.first + i]);
            text += value;
        }
    }
    return text;
}

/** Reads the values of the names in the text into v, the other ones stay. False when the text has no value. */
static bool filmtweak_maps_fromText(const char* text, filmtweak_maps_values_t* v)
{
    bool hasValue = false;
    const char* pos = text;
    while (*pos) {
        while (*pos == ' ' || *pos == '\t')
            pos++;
        const char* start = pos;
        while (*pos && *pos != ' ' && *pos != '\t')
            pos++;
        std::string word(start, pos - start);

        for (const auto& name : filmtweak_maps_names) {
            if (_stricmp(word.c_str(), name.name) != 0)
                continue;
            for (int i = 0; i < name.count; i++) {
                char* end;
                float value = strtof(pos, &end);
                if (end == pos || !isfinite(value))
                    break;      // a number is missing ("nan" and "inf" are numbers of strtof)
                v->values[name.first + i] = value;
                pos = end;
                hasValue = true;
            }
            break;
        }
    }
    return hasValue;
}

/** The map of a cvar of a set in lower case ("mp_toujane" of r_filmTweakMap_mp_toujane), "" for another cvar. */
static std::string filmtweak_maps_getCvarMap(const dvar_t* dvar)
{
    size_t prefix = strlen(FILMTWEAK_MAPS_CVAR);
    if (_strnicmp(dvar->name, FILMTWEAK_MAPS_CVAR, prefix) != 0)
        return "";
    std::string map = dvar->name + prefix;
    for (char& c : map)
        c = (char)tolower((unsigned char)c);
    return map;
}

/** Searches the cvars of the sets in all the cvars of the game: the default one and the ones of the maps. */
static std::vector<dvar_t*> filmtweak_maps_findCvars()
{
    std::vector<dvar_t*> cvars = { r_filmTweakDefault };
    for (dvar_t* dvar = sortedDvars; dvar; dvar = dvar->next) {
        if (dvar->type == DVAR_TYPE_STRING && !filmtweak_maps_getCvarMap(dvar).empty())
            cvars.push_back(dvar);
    }
    return cvars;
}

/** The cvars of the sets are as the sets now: a later change of them is one of something else. */
static void filmtweak_maps_rememberCvars()
{
    filmtweak_maps_cvars = filmtweak_maps_findCvars();
    filmtweak_maps_dvarCount = dvar_count;
    filmtweak_maps_defaultText = r_filmTweakDefault->value.string;
    for (dvar_t* dvar : filmtweak_maps_cvars)
        dvar->modified = false;
}

/** True when something else changed the cvars of the sets (exec of a config, the console). Called every frame, so all
 *  the cvars are searched only when one was created: the game does not set modified of a new cvar. */
static bool filmtweak_maps_areCvarsChanged()
{
    if (filmtweak_maps_dvarCount != dvar_count) {
        filmtweak_maps_dvarCount = dvar_count;
        if (filmtweak_maps_findCvars().size() != filmtweak_maps_cvars.size())
            return true;
    }
    for (const dvar_t* dvar : filmtweak_maps_cvars) {
        if (dvar->modified)
            return true;
    }
    return false;
}

/** Reads the sets of the cvars (the config made them, also one executed later). Without r_filmTweakDefault the default
 *  set stays. It is the values of r_filmTweak* at the start, and when r_filmTweakDefault was emptied: a config without
 *  sets of maps was executed, its r_filmTweak* are the default ones. */
static void filmtweak_maps_load()
{
    bool isDefaultEmptied = !r_filmTweakDefault->value.string[0] && !filmtweak_maps_defaultText.empty();
    filmtweak_maps_values_t values = filmtweak_maps_sets.empty() || isDefaultEmptied ? filmtweak_maps_getCvars() : filmtweak_maps_sets[0].values;
    filmtweak_maps_fromText(r_filmTweakDefault->value.string, &values);
    filmtweak_maps_clamp(&values);
    filmtweak_maps_sets.clear();
    filmtweak_maps_sets.push_back({ "", values });

    for (const dvar_t* dvar = sortedDvars; dvar; dvar = dvar->next) {
        std::string map = filmtweak_maps_getCvarMap(dvar);
        values = filmtweak_maps_getDefaults();
        if (!filmtweak_maps_isName(map) || dvar->type != DVAR_TYPE_STRING || !filmtweak_maps_fromText(dvar->value.string, &values))
            continue;   // also an empty cvar: a deleted set
        filmtweak_maps_clamp(&values);
        filmtweak_maps_store(map, values);
    }
    filmtweak_maps_rememberCvars();
}

/** Sets a text cvar of the config; "" takes it out of the config (a cvar can not be removed). */
static void filmtweak_maps_setCvar(const std::string& name, const std::string& text)
{
    dvar_t* dvar = Dvar_GetDvarByName(name.c_str());
    if (dvar ? dvar->type != DVAR_TYPE_STRING : text.empty())
        return;
    bool isChanged = false;
    if (!dvar || text != dvar->value.string) {
        Dvar_SetFromStringByName(name.c_str(), text.c_str());   // makes the cvar if it is not there
        dvar = Dvar_GetDvarByName(name.c_str());
        if (!dvar)
            return;
        isChanged = true;
    }
    // A cvar the game did not register is saved only with a value (also an empty one of the config is taken out)
    if (dvar->flags & DVAR_EXTERNAL) {
        int flags = text.empty() ? dvar->flags & ~DVAR_ARCHIVE : dvar->flags | DVAR_ARCHIVE;
        isChanged = isChanged || flags != dvar->flags;
        dvar->flags = (enum dvarFlags_e)flags;
    }
    if (isChanged)
        cvar_modifiedFlags |= DVAR_ARCHIVE;     // the game writes the config
}

/** Writes all sets into their cvars, the game saves them into the config. */
static void filmtweak_maps_save()
{
    // The cvars of the maps that have no set anymore
    std::vector<std::string> removed;
    for (const dvar_t* dvar = sortedDvars; dvar; dvar = dvar->next) {
        std::string map = filmtweak_maps_getCvarMap(dvar);
        if (!map.empty() && !filmtweak_maps_find(map))
            removed.push_back(dvar->name);
    }
    for (const auto& name : removed)
        filmtweak_maps_setCvar(name, "");

    bool hasMaps = filmtweak_maps_sets.size() > 1;
    for (const auto& set : filmtweak_maps_sets) {
        if (set.map.empty())
            filmtweak_maps_setCvar(r_filmTweakDefault->name, hasMaps ? filmtweak_maps_toText(set.values) : "");
        else
            filmtweak_maps_setCvar(FILMTWEAK_MAPS_CVAR + set.map, filmtweak_maps_toText(set.values));
    }
    filmtweak_maps_rememberCvars();
}

/** The cvars are written a moment later, once for the changes until then. */
static void filmtweak_maps_changed()
{
    filmtweak_maps_saveTime = com_frameTime + FILMTWEAK_MAPS_SAVE_DELAY;
}


// ======================================================================================================
// Menu
// ======================================================================================================

int filmtweak_maps_getRowCount()
{
    return (int)filmtweak_maps_sets.size();
}

// Text of a column of the list, called by UI_FeederItemText
const char* filmtweak_maps_itemText(itemDef_t* item, int column, int index)
{
    static std::string text; // drawn after the return
    text_setLiteral(false);
    if (!item || column < 0 || column >= FILMTWEAK_MAPS_COLUMN_COUNT || index < 0 || index >= (int)filmtweak_maps_sets.size())
        return NULL;

    const filmtweak_maps_set_t& set = filmtweak_maps_sets[index];
    if (column == FILMTWEAK_MAPS_COLUMN_MAP) {
        text = set.map.empty() ? UI_SafeTranslateString("MENU_DEFAULT") : set.map;
    } else {
        char value[32];
        snprintf(value, sizeof(value), "%.2f", set.values.values[column - FILMTWEAK_MAPS_COLUMN_CONTRAST]);
        text = value;
    }
    menu_helper_fitColumn(text, item, column);
    // The set in use is green
    if (set.map == filmtweak_maps_usedMap)
        text = "^2" + text;
    return text.c_str();
}

/** The list follows the sets: the selected set stays selected (the default one if it is gone). */
static void filmtweak_maps_updateList(itemDef_t* list)
{
    int count = (int)filmtweak_maps_sets.size();
    int row = 0;
    for (int i = 0; i < count; i++) {
        if (filmtweak_maps_sets[i].map == filmtweak_maps_selectedMap)
            row = i;
    }
    filmtweak_maps_selectedMap = filmtweak_maps_sets[row].map;
    if (list->cursorPos != row) {
        menu_helper_selectRow(list, row, count);
        menu_helper_updateHoveredRow(list, count);
    }
}

/** filmtweak_maps <action>: the buttons of the menu. */
static void filmtweak_maps_command()
{
    std::string action = Cmd_Argv(1);

    if (!filmtweak_maps_loaded || !menu_helper_getOpenMenu(FILMTWEAK_MAPS_MENU)) {
        Com_Printf("filmtweak_maps: used by the menu Options - Graphics - Filmtweaks\n");
        return;
    }

    if (action == "save") {
        // The map of the client gets its own set
        if (filmtweak_maps_map.empty() || filmtweak_maps_find(filmtweak_maps_map))
            return;
        if (filmtweak_maps_sets.size() > FILMTWEAK_MAPS_MAX) {
            Com_Printf("CoD2x: ^3%i maps have own film tweaks, delete one first^7\n", FILMTWEAK_MAPS_MAX);
            return;
        }
        // A copy of the edited set (the selected row), selected and edited from now
        filmtweak_maps_store(filmtweak_maps_map, filmtweak_maps_getCvars());
        filmtweak_maps_usedMap = filmtweak_maps_map;
        filmtweak_maps_selectedMap = filmtweak_maps_map;
        filmtweak_maps_editedMap = filmtweak_maps_map;
        filmtweak_maps_changed();
    } else if (action == "delete") {
        if (filmtweak_maps_selectedMap.empty())
            return;     // the default set
        std::string map = filmtweak_maps_selectedMap;
        filmtweak_maps_sets.erase(std::remove_if(filmtweak_maps_sets.begin(), filmtweak_maps_sets.end(),
            [&](const filmtweak_maps_set_t& set) { return set.map == map; }), filmtweak_maps_sets.end());
        // The set the map of the client uses is selected and edited
        filmtweak_maps_usedMap = filmtweak_maps_find(filmtweak_maps_map) ? filmtweak_maps_map : "";
        filmtweak_maps_selectedMap = filmtweak_maps_usedMap;
        filmtweak_maps_edit(filmtweak_maps_selectedMap);
        filmtweak_maps_changed();
    }
}


// ======================================================================================================
// Module
// ======================================================================================================

/** Called every frame on frame start, before the film tweaks use the cvars (filmtweak_frame). */
void filmtweak_maps_frame()
{
    // The sets are read in the first frame (the config was executed), and again when something else changed their cvars:
    // exec of a config, the console. Else the next save would write the old sets over them. The cvars get the values of
    // the edited set as it is now (the default one if it is gone)
    if (!filmtweak_maps_loaded || filmtweak_maps_areCvarsChanged()) {
        filmtweak_maps_loaded = true;
        filmtweak_maps_load();
        filmtweak_maps_edit(filmtweak_maps_editedMap);
    }

    // A cvar was changed (a slider, the console): the value belongs to the edited set
    filmtweak_maps_set_t* edited = filmtweak_maps_find(filmtweak_maps_editedMap);
    filmtweak_maps_values_t cvars = filmtweak_maps_getCvars();
    if (!filmtweak_maps_isEqual(edited->values, cvars)) {
        edited->values = cvars;
        filmtweak_maps_changed();
    }

    // The set the map of the client uses: its own one, or the default one (also without a map)
    std::string map = filmtweak_maps_getMap();
    bool isMapChanged = map != filmtweak_maps_map;
    filmtweak_maps_map = map;
    filmtweak_maps_usedMap = filmtweak_maps_find(map) ? map : "";

    // The selected row. Without the menu, when it was opened and on another map it is the set the map uses
    static itemDef_t* lastList = NULL;
    static int lastRow = 0;     // the selected row of the list at the end of the last frame
    itemDef_t* list = menu_helper_getOpenMenu(FILMTWEAK_MAPS_MENU) ? menu_helper_getList(FILMTWEAK_MAPS_MENU, FEEDER_FILMTWEAK_MAPS) : NULL;
    if (!list || list != lastList || isMapChanged)
        filmtweak_maps_selectedMap = filmtweak_maps_usedMap;
    // Another row was selected by the mouse or a key (not when a button selected a set: the list has the old row then)
    else if (list->cursorPos != lastRow && list->cursorPos >= 0 && list->cursorPos < (int)filmtweak_maps_sets.size())
        filmtweak_maps_selectedMap = filmtweak_maps_sets[list->cursorPos].map;

    // The selected row is the edited one: the cvars have its values, so the picture shows it
    if (filmtweak_maps_selectedMap != filmtweak_maps_editedMap)
        filmtweak_maps_edit(filmtweak_maps_selectedMap);

    if (filmtweak_maps_saveTime && com_frameTime - filmtweak_maps_saveTime >= 0) {
        filmtweak_maps_saveTime = 0;
        filmtweak_maps_save();
    }

    // The menu: the row, what is edited and what the buttons can do
    if (list) {
        filmtweak_maps_updateList(list);
        lastRow = list->cursorPos;

        std::string editing = filmtweak_maps_editedMap.empty() ? UI_SafeTranslateString("COD2X_FILMTWEAK_EDITING_DEFAULT")
            : std::string(UI_SafeTranslateString("COD2X_FILMTWEAK_EDITING_MAP")) + " ^3" + filmtweak_maps_editedMap;
        if (editing != ui_filmTweakMapEditing->value.string)
            Dvar_SetString(ui_filmTweakMapEditing, editing.c_str());

        bool canSave = !filmtweak_maps_map.empty() && !filmtweak_maps_find(filmtweak_maps_map);
        bool canDelete = !filmtweak_maps_selectedMap.empty();
        if (canSave != ui_filmTweakMapCanSave->value.boolean)
            Dvar_SetBool(ui_filmTweakMapCanSave, canSave);
        if (canDelete != ui_filmTweakMapCanDelete->value.boolean)
            Dvar_SetBool(ui_filmTweakMapCanDelete, canDelete);
    }
    lastList = list;
}

/** Called only once on game start after common initialization, after filmtweak_init (the cvars). */
void filmtweak_maps_init()
{
    r_filmTweakDefault = Dvar_RegisterString("r_filmTweakDefault", "", (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    ui_filmTweakMapEditing = Dvar_RegisterString("ui_filmTweakMapEditing", "", (enum dvarFlags_e)0);
    ui_filmTweakMapCanSave = Dvar_RegisterBool("ui_filmTweakMapCanSave", false, (enum dvarFlags_e)0);
    ui_filmTweakMapCanDelete = Dvar_RegisterBool("ui_filmTweakMapCanDelete", false, (enum dvarFlags_e)0);
    Cmd_AddCommand("filmtweak_maps", filmtweak_maps_command);
}
