/*
 * Scoreboard defined by the scripts (CoD2x), the server side. The client draws it in mss32/scoreboard.cpp, the format of the data is in
 * scoreboard_format.h.
 *
 *   scoreboardReset();
 *   scoreboardAddColumnNick();
 *   level.sbKills = scoreboardAddColumnText("kills");
 *   level.sbKills.heading = "Kills";                                   // fields of a column: gsc_scoreboard_readColumn()
 *   scoreboardSetSort("kills desc, name asc");
 *
 *   self scoreboardSetColumnValue(level.sbKills, self.pers["kills"]);
 *
 * CoD2x is only between the script and the screens of the players: everything that is in the table was put there by the script, also the players
 * that left (scoreboardAddRow). Only the names and pings (scoreboardAddColumnNick, scoreboardAddColumnPing) are of the game.
 *
 * The teams, their headings and scores, who is in them and who is a mate of whom are not of the scoreboard: gsc_teams.cpp. The player colors
 * neither: playercolor.cpp.
 *
 * The first column turns it on: the players see this scoreboard instead of the one of the game. The mods without these functions keep the
 * original one. The definition and the values are set again by the scripts of every map and round (after every map_restart).
 *
 * The table is sent to all clients when it has changed (server_data.cpp), no matter if somebody has the scoreboard open. So it can be opened at
 * once and demos have it. What a player must not see is not sent to him.
 */

#include "gsc_scoreboard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "shared.h"
#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_script.h"
#include "cod2_server.h"
#include "data_format.h"
#include "gsc_context_menu.h"
#include "gsc_player.h"
#include "gsc_struct.h"
#include "gsc_teams.h"
#include "scoreboard_format.h"
#include "server.h"
#include "server_data.h"
#include "teams_format.h"


#define GSC_SCOREBOARD_INTERVAL         1000    // ms between two tables
#define GSC_SCOREBOARD_INTERVAL_MIN     200     // ... after a click of a player or a changed icon, the first one is sent at once
#define GSC_SCOREBOARD_VALUE_MAX        255     // bytes of a value

struct gscScoreboardColumn_t {
    unsigned int id = 0;                // the structure of the script (gsc_struct.h)
    std::string name;
    bool icon = false;
    char source = 0;                    // CoD2x fills in what the script did not set: n = name, p = ping of the player
    char visibility = 'a';              // a = all, t = mates of the player, e = enemies of the player
    bool autohide = false;
    int cell = -1;                      // number of the column whose place it is drawn in, -1 = its own
};

struct gscScoreboardValue_t {
    std::string text;
    bool isNumber = false;
    double number = 0;
    char visibility = 'a';              // for whom it is, as of a column but seesAll and the end of the map do not change it
    std::string color;                  // of an icon, rrggbb, "" = none
    int size = SCOREBOARD_ICON_SIZE_FULL;       // of an icon, thousandths
};

// Values of the columns, one player or one row made by the script
typedef std::vector<gscScoreboardValue_t> gscScoreboardValues_t;

// A background of the rows, it is drawn behind the columns
struct gscScoreboardBackground_t {
    unsigned int id = 0;                // the structure of the script
    std::string name;
    char visibility = 'a';              // as of a column
};

struct gscScoreboardBackgroundValue_t {
    std::string color;                  // rrggbb, "" = the row does not have the background
    char visibility = 'a';              // for whom it is, as of a value
    int alpha = -1;                     // thousandths, -1 = the one of the background
    bool operator==(const gscScoreboardBackgroundValue_t& other) const
    {
        return color == other.color && visibility == other.visibility && alpha == other.alpha;
    }
};

// Values of the backgrounds, one player or one row made by the script
typedef std::vector<gscScoreboardBackgroundValue_t> gscScoreboardBackgroundValues_t;

struct gscScoreboardScriptRow_t {
    unsigned int id = 0;                // the structure of the script
    std::string team;                   // its name, the team can be removed
    gscScoreboardValues_t values;
    gscScoreboardBackgroundValues_t backgrounds;
};

// A row of the table
struct gscScoreboardRow_t {
    int clientNum = -1;                 // -1 = made by the script
    int team = 0;                       // gsc_teams.h
    std::string teamName;               // of a row made by the script
    const gscScoreboardValues_t* values = NULL;
    const gscScoreboardBackgroundValues_t* backgrounds = NULL;
};

// For whom the table is
struct gscScoreboardViewer_t {
    int clientNum = -1;
    int team = 0;                       // gsc_teams.h
    // The one whose mates and enemies decide about the visibility of the values: himself, for a spectator the player he follows, -1 = nobody (a
    // spectator who follows nobody and the other teams with seesAll)
    int valuesClientNum = -1;
    int valuesTeam = -1;
};

// A section of the text under the players
struct gscScoreboardFooter_t {
    unsigned int id = 0;                // the structure of the script
    std::string name;
    std::string text;                   // "" = not shown, it only keeps its place
};

// Set by the scripts of every map / round
static struct {
    std::vector<gscScoreboardColumn_t> columns;
    std::vector<gscScoreboardBackground_t> backgrounds;
    std::string sort;
    std::string order = "score";
    std::vector<gscScoreboardFooter_t> footers;
    std::string contextMenu;
    int tabWidth = SCOREBOARD_WIDTH_DEFAULT;
    int intermissionWidth = SCOREBOARD_WIDTH_DEFAULT;
    int playersFont = SCOREBOARD_FONT_PLAYERS;      // thousandths
    int headingsFont = SCOREBOARD_FONT_HEADINGS;
    int teamsFont = SCOREBOARD_FONT_TEAMS;
    int footerFont = SCOREBOARD_FONT_FOOTER;
    bool active() const { return !columns.empty(); }
} gsc_scoreboard_def;

static gscScoreboardValues_t gsc_scoreboard_players[MAX_CLIENTS];               // empty = the player is not in the table
static gscScoreboardBackgroundValues_t gsc_scoreboard_playerBackgrounds[MAX_CLIENTS];
static std::vector<gscScoreboardScriptRow_t> gsc_scoreboard_rows;

// Progress of the match, kept over map_restart(true) as game["..."] of the scripts
static struct {
    bool shown = false;                 // set again by the scripts of every round
    int halfRounds = 0;
    std::vector<std::string> events;
    std::vector<std::string> icons;
    std::string teams[2] = { "allies", "axis" };    // names of the teams number 1 and 2 at the start of the match
    bool swapped = false;               // allies and axis have changed the sides
} gsc_scoreboard_progress;

// Saved scoreboard of a previous map. They stay until the script removes them or the server is shut down.
struct gscScoreboardSnapshot_t {
    int id = 0;                         // scoreboard_format.h
    int slot = 0;                       // its channel is SERVER_DATA_SCOREBOARD_SNAPSHOT + slot
    std::string name;
    std::string label;                  // of the button
    std::vector<std::string> texts;     // SERVER_DATA_SCOREBOARD_SNAPSHOT, they differ by the visibility of the values. The first one: only for all.
    struct player_t { int clientNum, tag; std::string hwid; size_t text; };
    std::vector<player_t> players;      // who was there and his text
};
static std::vector<gscScoreboardSnapshot_t> gsc_scoreboard_snapshots;
static_assert(SERVER_DATA_SCOREBOARD_SNAPSHOT_LAST - SERVER_DATA_SCOREBOARD_SNAPSHOT + 1 == SCOREBOARD_SNAPSHOTS_MAX);

static int gsc_scoreboard_snapshotChanges = 1;      // changed by every save and removal
static int gsc_scoreboard_snapshotSent[MAX_CLIENTS];    // the changes the client has the texts of, 0 = none

static int gsc_scoreboard_lastTime = 0;             // svs_time of the last table, 0 = send it now
static int gsc_scoreboard_restartTime = 0;          // server_data_isRestarting(), 0 = none, or the scripts have another definition now
static bool gsc_scoreboard_urgent = false;          // something the players wait for has changed, do not wait for the whole interval


// ------------------------------------------------------------------------------------------------------------------------------ parameters

/** Optional string parameter in lowercase: "" when it is left out or undefined. */
static std::string gsc_scoreboard_getOption(unsigned int param)
{
    return gsc_struct_getOption(gsc_struct_getParamValue(param));
}

static std::string gsc_scoreboard_getText(unsigned int param)
{
    return gsc_struct_getText(gsc_struct_getParamValue(param));
}

/** Index of the column given as the parameter, -1 = not a column (any more). */
static int gsc_scoreboard_getColumnParam(unsigned int param)
{
    unsigned int id = gsc_struct_getParam(param);
    if (!id) {
        Scr_ParamError(param, "not a column of the scoreboard, use the structure from scoreboardAddColumnText(), ...");
        return -1;
    }
    for (size_t i = 0; i < gsc_scoreboard_def.columns.size(); i++) {
        if (gsc_scoreboard_def.columns[i].id == id)
            return (int)i;
    }
    // A thread that still has a column from the time before scoreboardReset()
    gsc_struct_warn("scoreboard: a value of a column that was removed by scoreboardReset()");
    return -1;
}

/**
 * Index of the background given as the parameter, -1 = not a background (any more). It is only printed: scoreboardAddBackground returns undefined
 * when there are too many of them.
 */
static int gsc_scoreboard_getBackgroundParam(unsigned int param)
{
    unsigned int id = gsc_struct_getParam(param);
    for (size_t i = 0; id && i < gsc_scoreboard_def.backgrounds.size(); i++) {
        if (gsc_scoreboard_def.backgrounds[i].id == id)
            return (int)i;
    }
    gsc_struct_warn(id ? "scoreboard: a value of a background that was removed by scoreboardReset()" :
        "scoreboard: not a background of the rows, use the structure from scoreboardAddBackground()");
    return -1;
}

/** Reads a number as thousandths, false when it is not a number from min to max (thousandths). A float is not exact, so a bit out of it is allowed. */
static bool gsc_scoreboard_readThousandths(const VariableValue& value, int min, int max, int* thousandths)
{
    double number;
    if (!gsc_struct_getNumber(value, &number) || number * 1000.0 < min - 0.5 || number * 1000.0 > max + 0.5)
        return false;
    *thousandths = std::clamp((int)(number * 1000.0 + 0.5), min, max);
    return true;
}

/** Reads "all", "team" or "enemy" as its first letter, else it is kept and false is returned. */
static bool gsc_scoreboard_readVisibility(const VariableValue& value, char* visibility)
{
    std::string option;
    if (!gsc_struct_readOption(value, { "all", "team", "enemy" }, &option))
        return false;
    *visibility = option[0];
    return true;
}

/** The value without the color codes. */
static std::string gsc_scoreboard_stripCodes(const std::string& text)
{
    char stripped[GSC_SCOREBOARD_VALUE_MAX + 1];
    strip_text_codes(text.c_str(), stripped, sizeof(stripped));
    return stripped;
}

/** The text cut to the longest value, a UTF-8 letter is not divided. */
static std::string gsc_scoreboard_cutValue(const std::string& text)
{
    if (text.size() <= GSC_SCOREBOARD_VALUE_MAX)
        return text;
    char cut[GSC_SCOREBOARD_VALUE_MAX + 1];
    memcpy(cut, text.data(), GSC_SCOREBOARD_VALUE_MAX);
    cut[GSC_SCOREBOARD_VALUE_MAX] = '\0';
    shared_removeCutUtf8(cut);
    return cut;
}

/**
 * The optional parameters behind a value (gsc_scoreboard_playerSetColumnValue): color, visibility and size. A wrong one is printed as the wrong
 * fields of a column are, the default is used then.
 */
static void gsc_scoreboard_readValueOptions(gscScoreboardValue_t* value, const gscScoreboardColumn_t& column, unsigned int param)
{
    VariableValue color = gsc_struct_getParamValue(param), visibility = gsc_struct_getParamValue(param + 1), size = gsc_struct_getParamValue(param + 2);
    auto check = [&](bool ok, const char* what, const VariableValue& source) {
        if (!ok && !column.icon && &source != &visibility)
            gsc_struct_warn(va("scoreboard: a value of the column \"%.100s\" has a %s, only an icon can have it", column.name.c_str(), what));
        else if (!ok)
            gsc_struct_warn(va("scoreboard: a value of the column \"%.100s\" has a wrong %s '%.100s'", column.name.c_str(), what, gsc_struct_getText(source).c_str()));
    };
    if (color.type != VAR_UNDEFINED)
        check(column.icon && gsc_struct_readColor(color, &value->color), "color", color);
    if (visibility.type != VAR_UNDEFINED)
        check(gsc_scoreboard_readVisibility(visibility, &value->visibility), "visibility", visibility);
    if (size.type != VAR_UNDEFINED)
        check(column.icon && gsc_scoreboard_readThousandths(size, SCOREBOARD_ICON_SIZE_MIN, SCOREBOARD_ICON_SIZE_FULL, &value->size), "size", size);
}

/** Sets the value of the column from the parameter and the options behind it, undefined = empty. */
static void gsc_scoreboard_setValue(gscScoreboardValues_t* values, int column, unsigned int param)
{
    VariableValue source = gsc_struct_getParamValue(param);
    gscScoreboardValue_t value;
    gsc_scoreboard_readValueOptions(&value, gsc_scoreboard_def.columns[column], param + 1);
    value.text = gsc_scoreboard_cutValue(gsc_struct_getText(source));
    value.isNumber = gsc_struct_getNumber(source, &value.number);
    if (!value.isNumber && value.text.find('^') != std::string::npos)       // "^310.5" is sorted as the number too
        value.isNumber = gsc_struct_parseNumber(gsc_scoreboard_stripCodes(value.text).c_str(), &value.number);

    if (values->size() < gsc_scoreboard_def.columns.size())
        values->resize(gsc_scoreboard_def.columns.size());
    gscScoreboardValue_t& target = (*values)[column];
    bool same = target.text == value.text && target.visibility == value.visibility && target.color == value.color && target.size == value.size;
    if (gsc_scoreboard_def.columns[column].icon && !same)
        gsc_scoreboard_urgent = true;
    target = value;
}

/** Sets the value of the background from the parameters: color, visibility and alpha. undefined or a wrong color = the row does not have it. */
static void gsc_scoreboard_setBackground(gscScoreboardBackgroundValues_t* values, int background, unsigned int param)
{
    VariableValue color = gsc_struct_getParamValue(param), visibility = gsc_struct_getParamValue(param + 1), alpha = gsc_struct_getParamValue(param + 2);
    auto check = [&](bool ok, const char* what, const VariableValue& source) {
        if (!ok)
            gsc_struct_warn(va("scoreboard: a value of the background \"%.100s\" has a wrong %s '%.100s'", gsc_scoreboard_def.backgrounds[background].name.c_str(),
                what, gsc_struct_getText(source).c_str()));
    };
    gscScoreboardBackgroundValue_t value;
    if (color.type != VAR_UNDEFINED)
        check(gsc_struct_readColor(color, &value.color), "color", color);
    if (visibility.type != VAR_UNDEFINED)
        check(gsc_scoreboard_readVisibility(visibility, &value.visibility), "visibility", visibility);
    if (alpha.type != VAR_UNDEFINED)
        check(gsc_scoreboard_readThousandths(alpha, 0, 1000, &value.alpha), "alpha", alpha);

    if (values->size() < gsc_scoreboard_def.backgrounds.size())
        values->resize(gsc_scoreboard_def.backgrounds.size());
    if (!((*values)[background] == value))
        gsc_scoreboard_urgent = true;
    (*values)[background] = value;
}


// ------------------------------------------------------------------------------------------------------------------------------ definition

/** scoreboardReset(): no columns, values, rows and settings, as after the start of the scripts. The progress of the match is kept. */
void gsc_scoreboard_reset()
{
    for (const gscScoreboardColumn_t& column : gsc_scoreboard_def.columns)
        gsc_struct_release(column.id);
    for (const gscScoreboardBackground_t& background : gsc_scoreboard_def.backgrounds)
        gsc_struct_release(background.id);
    for (const gscScoreboardScriptRow_t& row : gsc_scoreboard_rows)
        gsc_struct_release(row.id);
    for (const gscScoreboardFooter_t& footer : gsc_scoreboard_def.footers)
        gsc_struct_release(footer.id);
    gsc_scoreboard_def = {};
    gsc_scoreboard_rows.clear();
    for (int i = 0; i < MAX_CLIENTS; i++) {
        gsc_scoreboard_players[i].clear();
        gsc_scoreboard_playerBackgrounds[i].clear();
    }
    gsc_scoreboard_progress.shown = false;
}

/** False (with a script error) when a new column or background can not have the name. what = "column" / "background", all = the ones there are. */
template <typename Item>
static bool gsc_scoreboard_checkName(const std::string& name, const char* what, const std::vector<Item>& all)
{
    if (name.empty() || name.find_first_of(" ,{}") != std::string::npos) {
        Scr_ParamError(0, va("invalid name of a %s '%.100s'", what, name.c_str()));
        return false;
    }
    if (std::any_of(all.begin(), all.end(), [&](const Item& other) { return other.name == name; })) {
        Scr_ParamError(0, va("the scoreboard already has a %s '%.100s', scoreboardReset() removes the old ones", what, name.c_str()));
        return false;
    }
    return true;
}

/** defaultName: when the parameter is left out. */
static void gsc_scoreboard_addColumn(bool icon, char source = 0, const char* defaultName = "")
{
    gscScoreboardColumn_t column;
    column.name = gsc_scoreboard_getOption(0);
    if (column.name.empty())
        column.name = defaultName;
    column.icon = icon;
    column.source = source;
    if (!gsc_scoreboard_checkName(column.name, "column", gsc_scoreboard_def.columns))
        return;
    if (gsc_scoreboard_def.columns.size() >= SCOREBOARD_COLUMNS_MAX) {
        Scr_Error(va("at most %d columns of the scoreboard", SCOREBOARD_COLUMNS_MAX));
        return;
    }
    column.id = gsc_struct_create();
    gsc_scoreboard_def.columns.push_back(column);
}

/**
 * scoreboardAddColumnText(<name>): adds a column behind the last one, returns its structure (the fields: gsc_scoreboard_readColumn). The name is
 * for scoreboardSetSort and for the texts of the context menu ("{name}").
 */
void gsc_scoreboard_addColumnText()
{
    gsc_scoreboard_addColumn(false);
}

/** scoreboardAddColumnIcon(<name>): the same, the values are names of materials. "^1name" = in the color of the code. */
void gsc_scoreboard_addColumnIcon()
{
    gsc_scoreboard_addColumn(true);
}

/**
 * scoreboardAddColumnNick([<name>]): a text column with the names of the players, the script does not have to set them. Its name is "name" when it
 * is left out, the default width is "auto" and the align "left". A value the script sets goes before the name of the player.
 */
void gsc_scoreboard_addColumnNick()
{
    gsc_scoreboard_addColumn(false, 'n', "name");
}

/** scoreboardAddColumnPing([<name>]): the same with the ping, nothing while the player is connecting. Its name is "ping" when it is left out. */
void gsc_scoreboard_addColumnPing()
{
    gsc_scoreboard_addColumn(false, 'p', "ping");
}

/**
 * scoreboardAddBackground(<name>): adds a background of the rows over the ones added before, returns its structure (the fields:
 * gsc_scoreboard_readBackground). It has no place in the table, its values (scoreboardSetBackground, scoreboardSetRowBackground) are drawn behind
 * the columns. One more than the maximum is only printed and returns undefined.
 */
void gsc_scoreboard_addBackground()
{
    gscScoreboardBackground_t background;
    background.name = gsc_scoreboard_getOption(0);
    if (!gsc_scoreboard_checkName(background.name, "background", gsc_scoreboard_def.backgrounds))
        return;
    if (gsc_scoreboard_def.backgrounds.size() >= SCOREBOARD_BACKGROUNDS_MAX) {
        gsc_struct_warn(va("scoreboard: at most %d backgrounds of the rows, \"%.100s\" was not added", SCOREBOARD_BACKGROUNDS_MAX, background.name.c_str()));
        return;
    }
    background.id = gsc_struct_create();
    gsc_scoreboard_def.backgrounds.push_back(background);
}

/** scoreboardSetSort("kills desc, name asc"): order of the rows by the columns, "desc" when it is left out. Default: by the client number. */
void gsc_scoreboard_setSort()
{
    gsc_scoreboard_def.sort = gsc_scoreboard_getOption(0);
}

/**
 * scoreboardSetTeamOrder("score" | "own" | "fixed"): order of the teams with the same field .order (gsc_teams.cpp):
 *   score    the higher score first (default), the teams without a score behind them
 *   own      the team of the viewer first, the others as "score"
 *   fixed    as they were added, the team that started the match as allies stays first also after the half time
 */
void gsc_scoreboard_setTeamOrder()
{
    std::string order = gsc_scoreboard_getOption(0);
    if (order != "own" && order != "score" && order != "fixed") {
        Scr_ParamError(0, va("unknown order '%.100s', use \"own\", \"score\" or \"fixed\"", order.c_str()));
        return;
    }
    gsc_scoreboard_def.order = order;
}

/**
 * scoreboardSetWidth(<units of the 640x480 screen> [, "tab" | "intermission"]): 382 = as the scoreboard of the game. Both when the second parameter
 * is left out. In a menu it is as wide as the menu item.
 */
void gsc_scoreboard_setWidth()
{
    int width = std::clamp(Scr_GetInt(0), SCOREBOARD_WIDTH_MIN, SCOREBOARD_WIDTH_MAX);
    std::string target = gsc_scoreboard_getOption(1);
    if (!target.empty() && target != "tab" && target != "intermission") {
        Scr_ParamError(1, va("unknown target '%.100s', use \"tab\" or \"intermission\", in a menu it is as wide as the menu item", target.c_str()));
        return;
    }
    if (target != "intermission")
        gsc_scoreboard_def.tabWidth = width;
    if (target != "tab")
        gsc_scoreboard_def.intermissionWidth = width;
}

/** Reads a font size as thousandths, false when it is not a number in the allowed range. */
static bool gsc_scoreboard_readFontSize(const VariableValue& value, int* size)
{
    return gsc_scoreboard_readThousandths(value, SCOREBOARD_FONT_MIN, SCOREBOARD_FONT_MAX, size);
}

/**
 * scoreboardSetFontSize(<part>, <size>): the rows and lines of the part are as high as the letters need, also the icons in them.
 *   players      values of the columns, default 0.22. The field .fontSize of a column goes first.
 *   headings     headings of the columns, default 0.21. The field .headingFontSize of a column goes first.
 *   teams        headings of the teams, default 0.31
 *   footer       text under the players, default 0.2
 */
void gsc_scoreboard_setFontSize()
{
    std::string part = gsc_scoreboard_getOption(0);
    int* size = part == "players" ? &gsc_scoreboard_def.playersFont : part == "headings" ? &gsc_scoreboard_def.headingsFont :
        part == "teams" ? &gsc_scoreboard_def.teamsFont : part == "footer" ? &gsc_scoreboard_def.footerFont : NULL;
    if (!size)
        Scr_ParamError(0, va("unknown part '%.100s', use \"players\", \"headings\", \"teams\" or \"footer\"", part.c_str()));
    else if (!gsc_scoreboard_readFontSize(gsc_struct_getParamValue(1), size))
        Scr_ParamError(1, "the font size is a number from 0.05 to 1");
}

/**
 * scoreboardSetFooter(<name>, <markdown>): a section of the text under the players (string or &"KEY"), returns its structure with the fields
 * .showTab, .showMenu and .showIntermission (gsc_scoreboard_readTarget). The sections are in the order they were set for the first time.
 * undefined or "" removes the text, a new one is at the same place and has the same structure until scoreboardReset().
 */
void gsc_scoreboard_setFooter()
{
    std::string name = gsc_scoreboard_getOption(0), text = gsc_scoreboard_getText(1);
    if (name.empty()) {
        Scr_ParamError(0, "the section of the footer has no name");
        return;
    }
    std::vector<gscScoreboardFooter_t>& footers = gsc_scoreboard_def.footers;
    size_t index = std::find_if(footers.begin(), footers.end(), [&](const gscScoreboardFooter_t& footer) { return footer.name == name; }) - footers.begin();
    if (index == footers.size()) {
        if (index >= SCOREBOARD_FOOTERS_MAX) {
            Scr_Error(va("at most %d sections of the footer", SCOREBOARD_FOOTERS_MAX));
            return;
        }
        footers.push_back({ gsc_struct_create(), name, text });
        return;
    }
    footers[index].text = text;
    gsc_struct_return(footers[index].id);
}

/** scoreboardSetContextMenu(<menu>): the context menu (contextMenuAddItem) of a player clicked in a menu with the scoreboard, "" = none. */
void gsc_scoreboard_setContextMenu()
{
    gsc_scoreboard_def.contextMenu = gsc_scoreboard_getText(0);
}


// ------------------------------------------------------------------------------------------------------------------------------ values

/**
 * player scoreboardSetColumnValue(<column>, <value> [, <color> [, <visibility> [, <size>]]]): the value stays until it is set again, the player
 * leaves or the scripts start again. undefined = empty. A player without any value set by the script is not in the table.
 *   color        (r, g, b) of an icon, undefined = none: white or the color of the code "^1name"
 *   visibility   "all" (default), "team" = only his mates see the value, "enemy" = only his enemies, also at the end of the map. The others see an
 *                empty cell, a spectator sees what the player he follows does, a team with seesAll only the values for all. The visibility
 *                of the column must allow it too.
 *   size         0.1 - 1 of the size of an icon in the column (default 1), it stays in the middle of the cell
 */
void gsc_scoreboard_playerSetColumnValue(scr_entref_t ref)
{
    if (!gsc_player_check(ref))
        return;
    int column = gsc_scoreboard_getColumnParam(0);
    if (column >= 0)
        gsc_scoreboard_setValue(&gsc_scoreboard_players[ref.entnum], column, 1);
}

/**
 * player scoreboardSetBackground(<background>, <color> [, <visibility> [, <alpha>]]): the row of the player has the background until it is set
 * again, the player leaves or the scripts start again.
 *   color        (r, g, b), undefined = the row does not have it
 *   visibility   as of scoreboardSetColumnValue, the visibility of the background must allow it too
 *   alpha        0 - 1, the one of the background when it is left out
 */
void gsc_scoreboard_playerSetBackground(scr_entref_t ref)
{
    if (!gsc_player_check(ref))
        return;
    int background = gsc_scoreboard_getBackgroundParam(0);
    if (background >= 0)
        gsc_scoreboard_setBackground(&gsc_scoreboard_playerBackgrounds[ref.entnum], background, 1);
}

/**
 * scoreboardAddRow(<team>): a row that is not a connected player, returns its structure. Fields:
 *   team = "axis"         moves it to another team
 */
void gsc_scoreboard_addRow()
{
    gscScoreboardScriptRow_t row;
    row.team = gsc_teams_getParam(0);
    if (row.team.empty())
        return;
    if (gsc_scoreboard_rows.size() >= SCOREBOARD_SCRIPT_ROWS_MAX) {
        Scr_Error(va("at most %d rows of the scoreboard", SCOREBOARD_SCRIPT_ROWS_MAX));
        return;
    }
    row.id = gsc_struct_create();
    gsc_scoreboard_rows.push_back(row);
}

/** Index of the row given as the first parameter, -1 = not a row (any more). */
static int gsc_scoreboard_getRowParam()
{
    unsigned int id = gsc_struct_getParam(0);
    if (!id) {
        Scr_ParamError(0, "not a row of the scoreboard, use the structure from scoreboardAddRow()");
        return -1;
    }
    for (size_t i = 0; i < gsc_scoreboard_rows.size(); i++) {
        if (gsc_scoreboard_rows[i].id == id)
            return (int)i;
    }
    gsc_struct_warn("scoreboard: a row that was already removed");
    return -1;
}

/** scoreboardSetRowValue(<row>, <column>, <value> [, <color> [, <visibility> [, <size>]]]): the same for a row made by the script. */
void gsc_scoreboard_setRowValue()
{
    int row = gsc_scoreboard_getRowParam();
    int column = row >= 0 ? gsc_scoreboard_getColumnParam(1) : -1;
    if (column >= 0)
        gsc_scoreboard_setValue(&gsc_scoreboard_rows[row].values, column, 2);
}

/** scoreboardSetRowBackground(<row>, <background>, <color> [, <visibility> [, <alpha>]]): scoreboardSetBackground for a row made by the script. */
void gsc_scoreboard_setRowBackground()
{
    int row = gsc_scoreboard_getRowParam();
    int background = row >= 0 ? gsc_scoreboard_getBackgroundParam(1) : -1;
    if (background >= 0)
        gsc_scoreboard_setBackground(&gsc_scoreboard_rows[row].backgrounds, background, 2);
}

/** scoreboardRemoveRow(<row>) */
void gsc_scoreboard_removeRow()
{
    int row = gsc_scoreboard_getRowParam();
    if (row < 0)
        return;
    gsc_struct_release(gsc_scoreboard_rows[row].id);
    gsc_scoreboard_rows.erase(gsc_scoreboard_rows.begin() + row);
}


// ------------------------------------------------------------------------------------------------------------------------------ progress

/** Name of the team that has the number (1 / 2) now. Only allies and axis are sides that are changed at the half time. */
static const std::string& gsc_scoreboard_getProgressTeam(int number)
{
    const std::string* teams = gsc_scoreboard_progress.teams;
    bool sides = (teams[0] == "allies" && teams[1] == "axis") || (teams[0] == "axis" && teams[1] == "allies");
    return teams[sides && gsc_scoreboard_progress.swapped ? 2 - number : number - 1];
}

/**
 * scoreboardShowProgress(<rounds of a half> [, <team>, <team>]): shows the row with the rounds of the match, 0 = the row grows with the rounds.
 * The teams it is about are "allies" and "axis" when they are left out.
 */
void gsc_scoreboard_showProgress()
{
    int halfRounds = std::clamp(Scr_GetInt(0), 0, SCOREBOARD_HALF_ROUNDS_MAX);
    std::string teams[2] = { "allies", "axis" };
    if (Scr_GetNumParam() > 1) {
        for (int i = 0; i < 2; i++) {
            teams[i] = gsc_teams_getParam(1 + i);
            if (teams[i].empty())
                return;
        }
        if (teams[0] == teams[1]) {
            Scr_ParamError(2, "the progress of the match needs two different teams");
            return;
        }
    }
    gsc_scoreboard_progress.shown = true;
    gsc_scoreboard_progress.halfRounds = halfRounds;
    gsc_scoreboard_progress.teams[0] = teams[0];
    gsc_scoreboard_progress.teams[1] = teams[1];
}

/**
 * scoreboardAddProgress("win", <team> | "draw" [, <icon>])      a played round, the team is one of the two from scoreboardShowProgress
 * scoreboardAddProgress("halftime")                            allies and axis swap the sides (called before or after the scripts do it)
 * scoreboardAddProgress("overtime", <rounds of a half>)
 * scoreboardAddProgress("timeout", <team> [, <icon>])
 */
void gsc_scoreboard_addProgress()
{
    std::string type = gsc_scoreboard_getOption(0);
    std::string event;

    if (type == "win" || type == "timeout") {
        std::string team = gsc_scoreboard_getOption(1);
        int number = 0;     // a draw
        if (team == gsc_scoreboard_getProgressTeam(1)) {
            number = 1;
        } else if (team == gsc_scoreboard_getProgressTeam(2)) {
            number = 2;
        } else if (team != "draw" || type == "timeout") {
            Scr_ParamError(1, va("the progress of the match is about \"%.100s\" and \"%.100s\", not about '%.100s'", gsc_scoreboard_getProgressTeam(1).c_str(),
                gsc_scoreboard_getProgressTeam(2).c_str(), team.c_str()));
            return;
        }
        event = type == "timeout" ? "T" : "";
        event += (char)('0' + number);

        std::string icon = gsc_scoreboard_getOption(2);
        if (!icon.empty()) {
            std::vector<std::string>& icons = gsc_scoreboard_progress.icons;
            size_t index = std::find(icons.begin(), icons.end(), icon) - icons.begin();
            if (index == icons.size() && index < SCOREBOARD_EVENT_ICONS_MAX)
                icons.push_back(icon);
            if (index < icons.size())
                event += (char)('a' + index);
        }
    } else if (type == "halftime") {
        event = "H";
        gsc_scoreboard_progress.swapped = !gsc_scoreboard_progress.swapped;
    } else if (type == "overtime") {
        event = va("O%d", std::clamp(Scr_GetInt(1), 0, SCOREBOARD_HALF_ROUNDS_MAX));
    } else {
        Scr_ParamError(0, va("unknown event '%.100s', use \"win\", \"halftime\", \"overtime\" or \"timeout\"", type.c_str()));
        return;
    }

    if (gsc_scoreboard_progress.events.size() < SCOREBOARD_EVENTS_MAX)
        gsc_scoreboard_progress.events.push_back(event);
}

/** scoreboardClearProgress(): the match starts again (after a ready-up, ...). */
void gsc_scoreboard_clearProgress()
{
    gsc_scoreboard_progress.events.clear();
    gsc_scoreboard_progress.icons.clear();
    gsc_scoreboard_progress.swapped = false;
}


// ------------------------------------------------------------------------------------------------------------------------------ table

/** Fields of a row made by the script. */
static gscScoreboardRow_t gsc_scoreboard_readRow(const gscScoreboardScriptRow_t& source)
{
    gscScoreboardRow_t row;
    row.teamName = source.team;
    row.values = &source.values;
    row.backgrounds = &source.backgrounds;
    for (const gscStructField_t& field : gsc_struct_getFields(source.id)) {
        if (field.name == "team") {
            row.teamName = gsc_struct_getOption(field.value);       // checked below
            continue;
        }
        gsc_struct_warn(va("scoreboard: a row has a wrong field or value .%.100s = '%.100s'", field.name.c_str(), gsc_struct_getText(field.value).c_str()));
    }
    row.team = gsc_teams_find(row.teamName);
    if (row.team < 0) {
        gsc_struct_warn(va("scoreboard: a row is in the unknown or removed team '%.100s', it is in \"none\" now", row.teamName.c_str()));
        row.teamName = "none";
        row.team = gsc_teams_find(row.teamName);
    }
    return row;
}

/** < 0 when a is before b in the ascending order: numbers, texts without the color codes, nothing. */
static int gsc_scoreboard_compare(const gscScoreboardValue_t& a, const gscScoreboardValue_t& b)
{
    if (a.isNumber && b.isNumber)
        return a.number < b.number ? -1 : a.number > b.number ? 1 : 0;
    if (a.isNumber != b.isNumber)
        return a.isNumber ? -1 : 1;
    return Q_stricmp(gsc_scoreboard_stripCodes(a.text).c_str(), gsc_scoreboard_stripCodes(b.text).c_str());
}

static void gsc_scoreboard_sortRows(std::vector<gscScoreboardRow_t>* rows)
{
    struct key_t { size_t column; bool descending; };
    std::vector<key_t> keys;
    for (const std::string& part : data_format_split(gsc_scoreboard_def.sort, ',')) {
        char name[64] = "", direction[16] = "desc";
        if (sscanf(part.c_str(), "%63s %15s", name, direction) < 1)
            continue;
        const std::vector<gscScoreboardColumn_t>& columns = gsc_scoreboard_def.columns;
        size_t index = std::find_if(columns.begin(), columns.end(), [&](const gscScoreboardColumn_t& column) { return column.name == name; }) - columns.begin();
        if (index == columns.size() || (strcmp(direction, "asc") && strcmp(direction, "desc")))
            gsc_struct_warn(va("scoreboardSetSort: '%s %s' is not a column with \"asc\" or \"desc\"", name, direction));
        else
            keys.push_back({ index, strcmp(direction, "desc") == 0 });
    }

    static const gscScoreboardValue_t none;
    std::stable_sort(rows->begin(), rows->end(), [&](const gscScoreboardRow_t& a, const gscScoreboardRow_t& b) {
        for (const key_t& key : keys) {
            const gscScoreboardValue_t& valueA = key.column < a.values->size() ? (*a.values)[key.column] : none;
            const gscScoreboardValue_t& valueB = key.column < b.values->size() ? (*b.values)[key.column] : none;
            if (valueA.text.empty() != valueB.text.empty())         // without a value always at the end
                return valueB.text.empty();
            int order = gsc_scoreboard_compare(valueA, valueB);
            if (order)
                return key.descending ? order > 0 : order < 0;
        }
        return false;
    });
}

/** Values of the player: the ones of the script, the name and the ping where it did not set any. */
static gscScoreboardValues_t gsc_scoreboard_getPlayerValues(int clientNum, const gclient_t* client)
{
    gscScoreboardValues_t values = gsc_scoreboard_players[clientNum];
    values.resize(gsc_scoreboard_def.columns.size());
    for (size_t i = 0; i < values.size(); i++) {
        char source = gsc_scoreboard_def.columns[i].source;
        if (!source || !values[i].text.empty())
            continue;
        if (source == 'n') {
            values[i].text = client->name;
        } else if (int ping = server_getPing(clientNum); ping >= 0) {
            values[i].text = va("%d", ping);
            values[i].isNumber = true;
            values[i].number = ping;
        }
    }
    return values;
}

static std::vector<gscScoreboardRow_t> gsc_scoreboard_makeRows()
{
    static gscScoreboardValues_t playerValues[MAX_CLIENTS];     // the rows point to them
    std::vector<gscScoreboardRow_t> rows;
    for (int i = 0; i < sv_maxclients->value.integer; i++) {    // svs_clients has only this many
        const gclient_t* client = g_entities[i].client;
        if (svs_clients[i].state < CS_CONNECTED || !client || client->connected == 0 || gsc_scoreboard_players[i].empty())
            continue;
        gscScoreboardRow_t row;
        row.clientNum = i;
        row.team = gsc_teams_getOfPlayer(i);
        playerValues[i] = gsc_scoreboard_getPlayerValues(i, client);
        row.values = &playerValues[i];
        row.backgrounds = &gsc_scoreboard_playerBackgrounds[i];
        rows.push_back(row);
    }
    for (const gscScoreboardScriptRow_t& row : gsc_scoreboard_rows)
        rows.push_back(gsc_scoreboard_readRow(row));
    gsc_scoreboard_sortRows(&rows);
    return rows;
}

/** The value in the data. */
static std::string gsc_scoreboard_makeValue(const gscScoreboardValue_t& value)
{
    std::string text = data_format_escape(value.text);
    if (value.size != SCOREBOARD_ICON_SIZE_FULL || !value.color.empty())
        text += va("/%d/", value.size) + value.color;
    return text;
}

static gscScoreboardViewer_t gsc_scoreboard_getViewer(int clientNum)
{
    gscScoreboardViewer_t viewer;
    viewer.clientNum = clientNum;
    viewer.team = gsc_teams_getOfPlayer(clientNum);
    int viewed = gsc_teams_getViewed(clientNum);
    if (!gsc_teams_seesAll(viewer.team) || (viewed != clientNum && gsc_teams_getName(viewer.team) == "spectator")) {
        viewer.valuesClientNum = viewed;
        viewer.valuesTeam = gsc_teams_getOfPlayer(viewed);
    }
    return viewer;
}

/**
 * Data of the table for the viewer. The visibility of a column (or a background) hides information from the enemies: everything = he sees all of
 * them (end of the map), as the viewers of a team with seesAll do. The visibility of a value says for whom it is, nothing changes that.
 * snapshot = without the client numbers, there can be another player in the slot when somebody looks at it.
 */
static std::string gsc_scoreboard_makeData(const std::vector<gscScoreboardRow_t>& rows, const gscScoreboardViewer_t& viewer, bool everything,
    bool snapshot = false)
{
    bool seesAll = gsc_teams_seesAll(viewer.team);
    everything = everything || seesAll;
    std::string data;

    auto isMate = [](const gscScoreboardRow_t& row, int team, int clientNum) {
        return gsc_teams_isMateTeam(team, row.team) || (row.clientNum >= 0 && row.clientNum == clientNum);
    };
    auto allows = [](char visibility, bool mate, bool enemy) { return visibility == 'a' || (visibility == 't' ? mate : enemy); };

    for (const gscScoreboardRow_t& row : rows) {
        bool canBeEnemy = !gsc_teams_seesAll(row.team);             // spectators and streamers play against nobody
        bool mate = isMate(row, viewer.team, viewer.clientNum);
        bool enemy = !mate && canBeEnemy;
        bool valuesMate = viewer.valuesTeam >= 0 && isMate(row, viewer.valuesTeam, viewer.valuesClientNum);
        bool valuesEnemy = viewer.valuesTeam >= 0 && !valuesMate && canBeEnemy;
        // The same rules for the values of the columns and of the backgrounds
        auto isForViewer = [&](char visibility) { return allows(visibility, valuesMate, valuesEnemy); };
        auto isShown = [&](char visibility) { return everything || allows(visibility, mate, enemy); };

        if (!data.empty())
            data += '|';
        if (snapshot) {
            data += va("-1.%d,,", row.clientNum >= 0) + gsc_teams_getName(row.team);
        } else {
            data += va("%d.%d,", row.clientNum, row.clientNum < 0 ? 0 : gsc_context_menu_getTag(row.clientNum));
            if (row.clientNum >= 0)
                data += seesAll ? 's' : mate ? 't' : enemy ? 'e' : 'o';
            data += "," + row.teamName;
        }

        std::string backgrounds;
        for (size_t i = 0; i < gsc_scoreboard_def.backgrounds.size() && i < row.backgrounds->size(); i++) {
            const gscScoreboardBackgroundValue_t& value = (*row.backgrounds)[i];
            if (i)
                backgrounds += ':';
            if (!value.color.empty() && isForViewer(value.visibility) && isShown(gsc_scoreboard_def.backgrounds[i].visibility))
                backgrounds += value.color + (value.alpha >= 0 ? va(".%d", value.alpha) : "");
        }
        backgrounds.erase(backgrounds.find_last_not_of(':') + 1);       // the empty ones at the end are not sent
        data += "," + backgrounds + ",";

        for (size_t i = 0; i < gsc_scoreboard_def.columns.size(); i++) {
            const gscScoreboardColumn_t& column = gsc_scoreboard_def.columns[i];
            if (i)
                data += ':';
            if (i >= row.values->size() || (*row.values)[i].text.empty())
                continue;
            const gscScoreboardValue_t& value = (*row.values)[i];
            if (!isForViewer(value.visibility))
                continue;
            if (isShown(column.visibility))
                data += gsc_scoreboard_makeValue(value);
            else if (!column.icon && !column.autohide)
                data += '-';
        }
    }
    return data;
}

static void gsc_scoreboard_setData(int clientNum, const std::string& data)
{
    if (!server_data_setForClient(clientNum, SERVER_DATA_SCOREBOARD_TABLE, data))
        gsc_struct_warn("scoreboard: the values are too long to be sent, the players keep the last table");
}

static void gsc_scoreboard_updateTable()
{
    std::vector<gscScoreboardRow_t> rows = gsc_scoreboard_makeRows();

    // The same data for all players of a team, and for the ones of them at the end of the map
    std::string teamData[TEAMS_MAX][2];
    for (int i = 0; i < sv_maxclients->value.integer; i++) {
        const client_t* svClient = &svs_clients[i];
        const gclient_t* client = g_entities[i].client;
        if (svClient->state != CS_ACTIVE) {
            gsc_scoreboard_setData(i, "");              // he starts without a table, not with the one of the last map
            continue;
        }
        if (svClient->bIsTestClient || !client)
            continue;

        gscScoreboardViewer_t viewer = gsc_scoreboard_getViewer(i);
        bool intermission = client->sessionState == SESS_STATE_INTERMISSION;
        // Different in the team: the own row in a solo team, the values for a spectator by the player he follows
        if (gsc_teams_seesAll(viewer.team) ? viewer.valuesClientNum >= 0 : gsc_teams_isSolo(viewer.team)) {
            gsc_scoreboard_setData(i, gsc_scoreboard_makeData(rows, viewer, intermission));
            continue;
        }
        std::string& data = teamData[viewer.team][intermission];
        if (data.empty())
            data = gsc_scoreboard_makeData(rows, viewer, intermission);
        gsc_scoreboard_setData(i, data);
    }
}


// ------------------------------------------------------------------------------------------------------------------------------ definition for the clients

/**
 * Fields of a column, a background or a section of the footer that say where it is shown, all are true when they are not set:
 *   showTab            the scoreboard opened with TAB
 *   showMenu           the scoreboard in a menu
 *   showIntermission   the end of the map
 * False when it is another field. targets = letters of the targets (scoreboard_format.h), the ones that are off are removed.
 */
static bool gsc_scoreboard_readTarget(const gscStructField_t& field, std::string* targets)
{
    static const char* const names[SCOREBOARD_TARGET_COUNT] = { "showtab", "showmenu", "showintermission" };
    for (int i = 0; i < SCOREBOARD_TARGET_COUNT; i++) {
        if (field.name != names[i])
            continue;
        if (!gsc_struct_getBool(field.value))
            targets->erase(targets->find(SCOREBOARD_TARGET_LETTERS[i]), 1);
        return true;
    }
    return false;
}

/**
 * Number of the column whose place the column is drawn in, -1 = the value of the field is wrong. It has to be of the same kind, added before this one
 * and to have its own place (its fields were already read).
 */
static int gsc_scoreboard_findCell(const gscScoreboardColumn_t& column, const VariableValue& value)
{
    const std::vector<gscScoreboardColumn_t>& columns = gsc_scoreboard_def.columns;
    for (size_t i = 0; i < columns.size() && columns[i].id != column.id; i++) {
        if (value.type == VAR_POINTER && value.u.pointerValue == columns[i].id)
            return columns[i].icon == column.icon && columns[i].cell < 0 ? (int)i : -1;
    }
    return -1;
}

/**
 * Fields of the structure of a column into its record of the definition:
 *   width            units of the 640x480 screen, "auto" = the rest of the scoreboard (more such columns share it). Default 40, an icon 13, the
 *                    nick "auto".
 *   align            "left" (default of the nick), "center" (default), "right"
 *   margin           0 - 20 units (default 4) from the edge of the column to its values and heading, on the side of the align. Not used for "center".
 *   heading          string or &"KEY"
 *   headingRow       1 (default) or 2 = lower, so the wide headings of narrow columns do not cover each other
 *   headingFontSize  size of the letters of the heading, default: scoreboardSetFontSize("headings", ...)
 *   fontSize         size of the letters of the values, only a text column, default: scoreboardSetFontSize("players", ...)
 *   line             true = a vertical line from the heading down to the first player
 *   visibility       "all" (default), "team" = only the mates of the player see it, the others "-" until the end of the map, "enemy" = only his
 *                    enemies. The viewers of a team with seesAll see it always and are nobody's enemies (gsc_teams.cpp).
 *   autohide         true = the column is not there while it is empty (for the viewer)
 *   showTab, showMenu, showIntermission    false = not there (gsc_scoreboard_readTarget). Nowhere: its values are only for the context menu.
 *   cell             another column: this one is drawn in its place, a row shows the first value the viewer may see (gsc_scoreboard_findCell). The
 *                    client uses the width, align, margin, headings, fontSize and line of the other column.
 */
static std::string gsc_scoreboard_readColumn(gscScoreboardColumn_t* column)
{
    int width = column->icon ? 13 : column->source == 'n' ? 0 : 40, headingRow = 1;
    int headingSize = gsc_scoreboard_def.headingsFont, size = gsc_scoreboard_def.playersFont;
    std::string align = column->source == 'n' ? "left" : "center", heading, targets = SCOREBOARD_TARGET_LETTERS;
    bool line = false;
    int margin = SCOREBOARD_COLUMN_MARGIN;
    column->visibility = 'a';
    column->autohide = false;
    column->cell = -1;

    for (const gscStructField_t& field : gsc_struct_getFields(column->id, true)) {
        if (field.name == "cell") {
            column->cell = gsc_scoreboard_findCell(*column, field.value);
            if (column->cell < 0)
                gsc_struct_warn(va("scoreboard: the column \"%.100s\" has a wrong value .cell, it must be a column of the same kind that was added before it "
                    "and has no .cell", column->name.c_str()));
            continue;
        }
        if (field.value.type == VAR_UNDEFINED)
            continue;

        double number = 0.0;
        bool isNumber = gsc_struct_getNumber(field.value, &number);
        std::string option = gsc_struct_getOption(field.value);
        bool ok = true;

        if (field.name == "width") {
            ok = isNumber || option == "auto";
            if (ok)
                width = isNumber ? (int)(std::clamp(number, 1.0, (double)SCOREBOARD_WIDTH_MAX) + 0.5) : 0;
        } else if (field.name == "align") {
            ok = gsc_struct_readOption(field.value, { "left", "center", "right" }, &align);
        } else if (field.name == "margin") {
            ok = gsc_scoreboard_readThousandths(field.value, 0, SCOREBOARD_COLUMN_MARGIN_MAX, &margin);
        } else if (field.name == "heading") {
            heading = gsc_struct_getText(field.value);
        } else if (field.name == "headingrow") {
            ok = isNumber && (number == 1.0 || number == 2.0);
            headingRow = number == 2.0 ? 2 : 1;
        } else if (field.name == "headingfontsize") {
            ok = gsc_scoreboard_readFontSize(field.value, &headingSize);
        } else if (field.name == "fontsize" && !column->icon) {
            ok = gsc_scoreboard_readFontSize(field.value, &size);
        } else if (field.name == "visibility") {
            ok = gsc_scoreboard_readVisibility(field.value, &column->visibility);
        } else if (field.name == "line") {
            line = gsc_struct_getBool(field.value);
        } else if (field.name == "autohide") {
            column->autohide = gsc_struct_getBool(field.value);
        } else if (!gsc_scoreboard_readTarget(field, &targets)) {
            gsc_struct_warn(va("scoreboard: the column \"%.100s\" has an unknown field .%.100s", column->name.c_str(), field.name.c_str()));
        }
        if (!ok)
            gsc_struct_warn(va("scoreboard: the column \"%.100s\" has a wrong value .%s = '%.100s'", column->name.c_str(), field.name.c_str(), option.c_str()));
    }

    std::string record = "|c," + data_format_escape(column->name) + va(",%c,%d,%c,", column->icon ? 'i' : 't', width, align[0]);
    record += data_format_escape(heading) + va(",%d,%d,%d,", headingRow, headingSize, size) + targets + ",";
    if (line)
        record += 'l';
    if (column->autohide)
        record += 'a';
    if (column->cell >= 0)
        record += va(",%d", column->cell);
    if (margin != SCOREBOARD_COLUMN_MARGIN)
        record += va("%s,%d", column->cell < 0 ? "," : "", margin);
    return record;
}

/**
 * Fields of the structure of a background into its record of the definition:
 *   style            "full" (default) = the whole row, "gradient" = fades out from the left edge of the row
 *   length           of the gradient, 0.1 - 1 of the width of the row, default 0.5
 *   alpha            0 - 1, default 0.3. A value can have its own one.
 *   visibility       as of a column: "all" (default), "team", "enemy"
 *   showTab, showMenu, showIntermission    false = not there (gsc_scoreboard_readTarget)
 */
static std::string gsc_scoreboard_readBackground(gscScoreboardBackground_t* background)
{
    int length = SCOREBOARD_BACKGROUND_LENGTH, alpha = SCOREBOARD_BACKGROUND_ALPHA;
    std::string style = "full", targets = SCOREBOARD_TARGET_LETTERS;
    background->visibility = 'a';

    for (const gscStructField_t& field : gsc_struct_getFields(background->id)) {
        bool ok = true;
        if (field.name == "style")
            ok = gsc_struct_readOption(field.value, { "full", "gradient" }, &style);
        else if (field.name == "length")
            ok = gsc_scoreboard_readThousandths(field.value, SCOREBOARD_BACKGROUND_LENGTH_MIN, 1000, &length);
        else if (field.name == "alpha")
            ok = gsc_scoreboard_readThousandths(field.value, 0, 1000, &alpha);
        else if (field.name == "visibility")
            ok = gsc_scoreboard_readVisibility(field.value, &background->visibility);
        else if (!gsc_scoreboard_readTarget(field, &targets))
            gsc_struct_warn(va("scoreboard: the background \"%.100s\" has an unknown field .%.100s", background->name.c_str(), field.name.c_str()));
        if (!ok)
            gsc_struct_warn(va("scoreboard: the background \"%.100s\" has a wrong value .%s = '%.100s'", background->name.c_str(), field.name.c_str(),
                gsc_struct_getText(field.value).c_str()));
    }
    return "|b," + data_format_escape(background->name) + va(",%c,%d,%d,", style[0], length, alpha) + targets;
}

/** SERVER_DATA_SCOREBOARD_PROGRESS */
static std::string gsc_scoreboard_makeProgress()
{
    const std::string teams = gsc_scoreboard_getProgressTeam(1) + "," + gsc_scoreboard_getProgressTeam(2);
    if (!gsc_scoreboard_progress.shown)     // only which team has which number, for the "fixed" order of the teams
        return gsc_scoreboard_progress.swapped ? "-1," + teams : "";

    for (int number = 1; number <= 2; number++) {
        if (gsc_teams_find(gsc_scoreboard_getProgressTeam(number)) < 0)
            gsc_struct_warn(va("scoreboard: the progress of the match is about the removed team '%.100s'", gsc_scoreboard_getProgressTeam(number).c_str()));
    }
    std::string text = va("%d,", gsc_scoreboard_progress.halfRounds) + teams + "|";
    for (size_t i = 0; i < gsc_scoreboard_progress.icons.size(); i++)
        text += (i ? "," : "") + data_format_escape(gsc_scoreboard_progress.icons[i]);
    text += '|';
    for (size_t i = 0; i < gsc_scoreboard_progress.events.size(); i++)
        text += (i ? "," : "") + gsc_scoreboard_progress.events[i];
    return text;
}

/** SERVER_DATA_SCOREBOARD_FOOTER, only the sections that are shown somewhere */
static std::string gsc_scoreboard_makeFooter()
{
    std::string text;
    for (const gscScoreboardFooter_t& footer : gsc_scoreboard_def.footers) {
        std::string targets = SCOREBOARD_TARGET_LETTERS;
        for (const gscStructField_t& field : gsc_struct_getFields(footer.id)) {
            if (!gsc_scoreboard_readTarget(field, &targets))
                gsc_struct_warn(va("scoreboard: the footer \"%.100s\" has an unknown field .%.100s", footer.name.c_str(), field.name.c_str()));
        }
        if (!footer.text.empty() && !targets.empty())
            text += (text.empty() ? "" : "|") + data_format_escape(footer.name) + "," + targets + "," + data_format_escape(footer.text);
    }
    return text;
}

/** SERVER_DATA_SCOREBOARD_DEF */
static std::string gsc_scoreboard_makeDef()
{
    std::string def = va("1|w,%d,%d|o,%s|f,%d,%d", gsc_scoreboard_def.tabWidth, gsc_scoreboard_def.intermissionWidth, gsc_scoreboard_def.order.c_str(),
        gsc_scoreboard_def.teamsFont, gsc_scoreboard_def.footerFont);
    if (!gsc_scoreboard_def.contextMenu.empty())
        def += "|m," + data_format_escape(gsc_scoreboard_def.contextMenu);
    for (gscScoreboardColumn_t& column : gsc_scoreboard_def.columns)
        def += gsc_scoreboard_readColumn(&column);
    for (gscScoreboardBackground_t& background : gsc_scoreboard_def.backgrounds)
        def += gsc_scoreboard_readBackground(&background);
    return def;
}

/** True when the definition has changed. The fields of the columns can be changed by the scripts at any time, so they are read in every frame. */
static bool gsc_scoreboard_updateDef()
{
    static std::string lastDef;
    std::string def, progress, footer;

    if (gsc_scoreboard_def.active()) {
        def = gsc_scoreboard_makeDef();
        progress = gsc_scoreboard_makeProgress();
        footer = gsc_scoreboard_makeFooter();
    }

    if (!server_data_set(SERVER_DATA_SCOREBOARD_DEF, def))
        gsc_struct_warn("scoreboard: the definition is too long to be sent, the players keep the last one");
    if (!server_data_set(SERVER_DATA_SCOREBOARD_PROGRESS, progress))
        gsc_struct_warn("scoreboard: the progress of the match is too long to be sent, the players keep the last one");
    if (!server_data_set(SERVER_DATA_SCOREBOARD_FOOTER, footer))
        gsc_struct_warn("scoreboard: the footer is too long to be sent, the players keep the last one");
    if (!gsc_scoreboard_def.active())
        server_data_set(SERVER_DATA_SCOREBOARD_TABLE, "");

    bool changed = def != lastDef;
    lastDef = def;
    return changed;
}


// ------------------------------------------------------------------------------------------------------------------------------ snapshots

static std::string gsc_scoreboard_getHwid(int clientNum)
{
    return Info_ValueForKey(svs_clients[clientNum].userinfo, "cl_hwid2");
}

/**
 * Text of the snapshot for the client: the one of the player he was when it was saved. He can have started the game again since then, so also by
 * his HWID. Who was not there sees only the values for all.
 */
static const std::string& gsc_scoreboard_getSnapshotText(const gscScoreboardSnapshot_t& snapshot, int clientNum)
{
    for (const auto& player : snapshot.players) {
        if (player.clientNum == clientNum && player.tag == gsc_context_menu_getTag(clientNum))
            return snapshot.texts[player.text];
    }
    std::string hwid = gsc_scoreboard_getHwid(clientNum);
    for (const auto& player : snapshot.players) {
        if (!hwid.empty() && player.hwid == hwid)
            return snapshot.texts[player.text];
    }
    return snapshot.texts[0];
}

/** The snapshot that is sent in the slot, NULL = the slot is free. */
static const gscScoreboardSnapshot_t* gsc_scoreboard_getSnapshotInSlot(int slot)
{
    for (const gscScoreboardSnapshot_t& snapshot : gsc_scoreboard_snapshots) {
        if (snapshot.slot == slot)
            return &snapshot;
    }
    return NULL;
}

/**
 * scoreboardSaveSnapshot(<name>, <label>): saves the scoreboard as it is now with all columns, every player gets only the values that are
 * for him (gsc_scoreboard_getSnapshotText). The players can switch to it in a menu with the scoreboard, label = text of the button (string
 * or &"KEY"). The same name again replaces the old one. It stays also after a change of the map, the oldest one is removed when there are
 * too many of them.
 */
void gsc_scoreboard_saveSnapshot()
{
    gscScoreboardSnapshot_t snapshot;
    snapshot.name = gsc_scoreboard_getOption(0);
    snapshot.label = gsc_scoreboard_getText(1);
    if (snapshot.name.empty() || snapshot.label.empty()) {
        Scr_ParamError(snapshot.name.empty() ? 0 : 1, "a snapshot of the scoreboard needs a name and a label");
        return;
    }
    if (!gsc_scoreboard_def.active()) {
        Scr_Error("there is no scoreboard to save, add its columns first");
        return;
    }

    static int lastId = 0;
    snapshot.id = ++lastId;
    const std::string before = std::to_string(snapshot.id) + ";" + gsc_scoreboard_makeDef() + ";" + gsc_scoreboard_makeProgress() + ";"
        + gsc_scoreboard_makeFooter() + ";";
    const std::string after = ";" + gsc_teams_makeSnapshot();
    const std::vector<gscScoreboardRow_t> rows = gsc_scoreboard_makeRows();

    // Number of the text for the viewer, the same ones are there only once
    auto addText = [&](const gscScoreboardViewer_t& viewer) {
        std::string text = before + gsc_scoreboard_makeData(rows, viewer, true, true) + after;
        size_t index = std::find(snapshot.texts.begin(), snapshot.texts.end(), text) - snapshot.texts.begin();
        if (index == snapshot.texts.size())
            snapshot.texts.push_back(text);
        return index;
    };
    addText(gscScoreboardViewer_t());
    for (int i = 0; i < sv_maxclients->value.integer; i++) {
        if (svs_clients[i].state == CS_ACTIVE && !svs_clients[i].bIsTestClient && g_entities[i].client)
            snapshot.players.push_back({ i, gsc_context_menu_getTag(i), gsc_scoreboard_getHwid(i), addText(gsc_scoreboard_getViewer(i)) });
    }
    if (std::any_of(snapshot.texts.begin(), snapshot.texts.end(), [](const std::string& text) { return text.size() > SERVER_DATA_SIZE_MAX; })) {
        gsc_struct_warn(va("scoreboard: the snapshot '%.100s' is too long, it was not saved", snapshot.name.c_str()));
        return;
    }

    gsc_scoreboard_snapshotChanges++;
    std::vector<gscScoreboardSnapshot_t>& all = gsc_scoreboard_snapshots;
    auto old = std::find_if(all.begin(), all.end(), [&](const gscScoreboardSnapshot_t& other) { return other.name == snapshot.name; });
    if (old != all.end()) {
        snapshot.slot = old->slot;
        *old = snapshot;
        return;
    }
    if (all.size() >= SCOREBOARD_SNAPSHOTS_MAX)
        all.erase(all.begin());
    while (gsc_scoreboard_getSnapshotInSlot(snapshot.slot))
        snapshot.slot++;
    all.push_back(snapshot);
}

/** scoreboardRemoveSnapshots(): the match has ended or another one starts. */
void gsc_scoreboard_removeSnapshots()
{
    gsc_scoreboard_snapshots.clear();
    gsc_scoreboard_snapshotChanges++;
}

/** The server was stopped, the next one can be of another mod. */
void gsc_scoreboard_onServerShutdown()
{
    gsc_scoreboard_removeSnapshots();
}

/** The list of the snapshots for all, and every client his texts of all of them, so he can open them at once and a demo has them. */
static void gsc_scoreboard_updateSnapshots()
{
    std::string list;
    for (const gscScoreboardSnapshot_t& snapshot : gsc_scoreboard_snapshots)
        list += va("%s%d,", list.empty() ? "" : "|", snapshot.id) + data_format_escape(snapshot.label);
    if (!server_data_set(SERVER_DATA_SCOREBOARD_SNAPSHOTS, list))
        gsc_struct_warn("scoreboard: the labels of the snapshots are too long to be sent");

    for (int i = 0; i < sv_maxclients->value.integer; i++) {
        if (svs_clients[i].state != CS_ACTIVE)
            gsc_scoreboard_snapshotSent[i] = 0;
        else if (gsc_scoreboard_snapshotSent[i] != gsc_scoreboard_snapshotChanges) {
            gsc_scoreboard_snapshotSent[i] = gsc_scoreboard_snapshotChanges;
            for (int slot = 0; slot < SCOREBOARD_SNAPSHOTS_MAX; slot++) {
                const gscScoreboardSnapshot_t* snapshot = gsc_scoreboard_getSnapshotInSlot(slot);
                server_data_setForClient(i, (serverDataChannel_t)(SERVER_DATA_SCOREBOARD_SNAPSHOT + slot),
                    snapshot ? gsc_scoreboard_getSnapshotText(*snapshot, i) : "");
            }
        }
    }
}


// ------------------------------------------------------------------------------------------------------------------------------ server

/** True at the end of the map: a player is in the intermission. */
static bool gsc_scoreboard_isIntermission()
{
    for (int i = 0; i < sv_maxclients->value.integer; i++) {
        const gclient_t* client = g_entities[i].client;
        if (client && client->connected == 2 && client->sessionState == SESS_STATE_INTERMISSION)
            return true;
    }
    return false;
}

/** The players wait for what the script changes now (they clicked something), it is not sent only after the whole interval. */
void gsc_scoreboard_sendSoon()
{
    gsc_scoreboard_urgent = true;
}

/** Called after every game frame of the server. */
void gsc_scoreboard_serverFrame()
{
    gsc_scoreboard_updateSnapshots();

    // Also after a restart into scripts without a definition (removes the old one)
    if (gsc_scoreboard_updateDef())
        gsc_scoreboard_lastTime = gsc_scoreboard_restartTime = 0;
    if (!gsc_scoreboard_def.active() || server_data_isRestarting(gsc_scoreboard_restartTime))
        return;

    // A spectator who follows another player sees the values for him
    static int lastViewed[MAX_CLIENTS];
    for (int i = 0; i < sv_maxclients->value.integer; i++) {
        int viewed = gsc_teams_getViewed(i);
        if (viewed != lastViewed[i])
            gsc_scoreboard_urgent = true;
        lastViewed[i] = viewed;
    }

    // The end of the map shows the scoreboard with all columns at once. A player in another team must not keep what only the last one may see.
    static bool lastIntermission = false;
    static int lastTeams = 0;
    bool intermission = gsc_scoreboard_isIntermission();
    if (intermission != lastIntermission || gsc_teams_getChanges() != lastTeams)
        gsc_scoreboard_lastTime = 0;
    lastIntermission = intermission;
    lastTeams = gsc_teams_getChanges();

    int interval = gsc_scoreboard_urgent ? GSC_SCOREBOARD_INTERVAL_MIN : GSC_SCOREBOARD_INTERVAL;
    int elapsed = svs_time - gsc_scoreboard_lastTime;
    if (gsc_scoreboard_lastTime && elapsed >= 0 && elapsed < interval)
        return;
    gsc_scoreboard_lastTime = svs_time;
    gsc_scoreboard_urgent = false;
    gsc_scoreboard_updateTable();
}

void gsc_scoreboard_onClientDisconnect(int clientNum)
{
    gsc_scoreboard_players[clientNum].clear();
    gsc_scoreboard_playerBackgrounds[clientNum].clear();
    gsc_scoreboard_snapshotSent[clientNum] = 0;
    gsc_scoreboard_urgent = true;
}

/** Called before the scripts are freed: complete = new map or restart, false = map_restart(true) that keeps the persistent variables. */
void gsc_scoreboard_onScriptShutdown(bool complete)
{
    gsc_scoreboard_reset();
    gsc_scoreboard_lastTime = 0;
    gsc_scoreboard_restartTime = complete ? 0 : svs_time;
    if (complete)
        gsc_scoreboard_progress = {};
}
