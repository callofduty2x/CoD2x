/*
 * Config editor in the Options menu (Game - Config, ui_mp/cod2x_options_config.menu of iw_CoD2x_02): the lines of
 * config_mp.cfg as they are in the file, with the ones that nobody uses in red - and a button that removes them. The Config
 * Cleaner of the website (cod2x.me/zpam/config.html) in the game.
 *
 * What is removed
 * The game loads every cvar of the config and writes it back, also the ones it does not know: cvars of mods, of old
 * versions of CoD2x, typing errors. They stay in the config forever (and take a place of the 1280 cvars). A cvar is
 * unknown when it is not registered (DVAR_EXTERNAL) and it is not in the lists of config_editor_cvars.cpp: all the cvars of
 * the original game, also the ones registered later, and the logins of the jump mods. The scripts of the player stay too:
 * a cvar that a key, another line that stays or another script runs by vstr (bind F9 "vstr fps1", seta fps1 "com_maxfps
 * 125; bind F9 vstr fps2"). The player can keep an unknown line, or remove a line of a mod or a script (until the game is
 * closed).
 *
 * Clean Config
 * Copies the config, writes it without the marked lines and takes DVAR_ARCHIVE from their cvars - else the game would write
 * them again with the next change of a setting. It works also with com_writeConfig 0. The values stay until the restart.
 *
 * Edit
 * Every line is edited as its text. A set, seta or bind is also run in the game, and what the old line did is taken back when
 * it was of another cvar or key. The game does not know the comments and other commands: they are only in the file and are
 * lost when the game writes it.
 *
 * Views (ui_configView): all lines, the ones that will be removed, the cvars of the game that are not in the config.
 *
 * The file is read again when it is changed: the game writes it after every change of a saved cvar.
 *
 * Commands
 * The buttons run "config_editor <action>". A server can run commands on the client too, so they work only while the menu
 * is open, and the ones of a popup only while the popup is open.
 */

#include "config_editor.h"
#include "config_editor_internal.h"

#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "shared.h"
#include "drawing.h"
#include "menu_binds.h"
#include "menu_feeder.h"
#include "menu_helper.h"
#include "ownerdraw.h"
#include "server_browser.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_menu.h"

#define CONFIG_MENU             "options_game_config"
#define CONFIG_MENU_EDIT        "cod2x_config_edit"
#define CONFIG_MENU_CONFIRM     "cod2x_config_confirm"
#define CONFIG_MENU_MESSAGE     "cod2x_config_message"

#define CONFIG_LINE_MAX         250     // bytes the edit field of the line can hold (its maxChars)
#define CONFIG_CHECK_MS         500     // how often the file is checked for changes

enum configView_e {     // the numbers are in cod2x_options_config.menu
    CONFIG_VIEW_ALL,
    CONFIG_VIEW_REMOVED,
    CONFIG_VIEW_MISSING,
    CONFIG_VIEW_COUNT
};

enum configColumn_e {
    CONFIG_COLUMN_NUMBER,
    CONFIG_COLUMN_MARK,     // "-" for a line that will be removed: not only the color says it
    CONFIG_COLUMN_TEXT,
    CONFIG_COLUMN_COUNT
};

struct configInfo_t {
    const char* reference;  // of the text what the line is
    float color[4];
};

static dvar_t* ui_configView;           // configView_e, its button is lit
static dvar_t* ui_configFilterText;     // the search field
static dvar_t* ui_configViewAll;        // texts of the buttons, with the counts
static dvar_t* ui_configViewRemoved;
static dvar_t* ui_configViewMissing;
static dvar_t* ui_configPath;           // which file it is
static dvar_t* ui_configToggle;         // Keep or Remove
static dvar_t* ui_configLine;           // the popup Edit: text of the line

static std::string config_editor_content;           // the file as it was read
static std::vector<configLine_t> config_editor_lines;
static std::vector<configLine_t> config_editor_missing;
static std::vector<int> config_editor_rows;         // of the view: indexes of config_editor_lines (config_editor_missing)
static int config_editor_selected = -1;             // index of the selected one

static std::map<std::string, bool, configLess_t> config_editor_choices; // cvar: true = remove, set by the player

static configLine_t config_editor_edited;           // the popup Edit: the line before the change and its index
static int config_editor_editedIndex = 0;
static std::string config_editor_popupText;
static std::string config_editor_popupName;


// ======================================================================================================
// Lines
// ======================================================================================================

/** True if Clean Config removes the line. */
static bool config_editor_isRemoved(const configLine_t& line)
{
    if (line.type != CONFIG_LINE_UNKNOWN && line.type != CONFIG_LINE_MOD && line.type != CONFIG_LINE_SCRIPT)
        return false;
    auto choice = config_editor_choices.find(line.cvar);
    return choice != config_editor_choices.end() ? choice->second : line.type == CONFIG_LINE_UNKNOWN;
}

static int config_editor_countRemoved()
{
    return (int)std::count_if(config_editor_lines.begin(), config_editor_lines.end(), config_editor_isRemoved);
}

/** The lines of the current view. */
static const std::vector<configLine_t>& config_editor_getViewLines()
{
    return ui_configView->value.integer == CONFIG_VIEW_MISSING ? config_editor_missing : config_editor_lines;
}

/** The selected line, NULL if there is none. */
static const configLine_t* config_editor_getSelected()
{
    const std::vector<configLine_t>& lines = config_editor_getViewLines();
    bool isShown = std::find(config_editor_rows.begin(), config_editor_rows.end(), config_editor_selected) != config_editor_rows.end();
    return isShown && config_editor_selected < (int)lines.size() ? &lines[config_editor_selected] : NULL;
}

/** What the line is and the color of its row. */
static const configInfo_t& config_editor_getInfo(const configLine_t& line)
{
    static const configInfo_t removed = { "COD2X_CONFIG_INFO_REMOVED", { 1.0f, 0.38f, 0.33f, 1.0f } };  // red
    static const configInfo_t game = { "COD2X_CONFIG_INFO_GAME", { 1.0f, 1.0f, 1.0f, 1.0f } };          // white
    static const configInfo_t mod = { "COD2X_CONFIG_INFO_MOD", { 0.6f, 0.95f, 0.55f, 1.0f } };          // green
    static const configInfo_t script = { "COD2X_CONFIG_INFO_SCRIPT", { 0.55f, 0.9f, 0.9f, 1.0f } };     // cyan
    static const configInfo_t kept = { "COD2X_CONFIG_INFO_KEPT", { 1.0f, 0.8f, 0.3f, 1.0f } };          // yellow
    static const configInfo_t bind = { "COD2X_CONFIG_INFO_BIND", { 0.6f, 0.8f, 1.0f, 1.0f } };          // blue
    static const configInfo_t missing = { "COD2X_CONFIG_INFO_MISSING", { 0.62f, 0.62f, 0.62f, 1.0f } }; // gray
    static const configInfo_t other = { "COD2X_CONFIG_INFO_OTHER", { 0.62f, 0.62f, 0.62f, 1.0f } };     // gray

    if (config_editor_isRemoved(line))
        return removed;
    switch (line.type) {
        case CONFIG_LINE_GAME:      return game;
        case CONFIG_LINE_MOD:       return mod;
        case CONFIG_LINE_SCRIPT:    return script;
        case CONFIG_LINE_UNKNOWN:   return kept;
        case CONFIG_LINE_BIND:      return bind;
        case CONFIG_LINE_MISSING:   return missing;
        default:                    return other;
    }
}


// ======================================================================================================
// Menu
// ======================================================================================================

static itemDef_t* config_editor_getList()
{
    return menu_helper_getList(CONFIG_MENU, FEEDER_CONFIG);
}

/** Sets the text of a button. Only a new one: every set of a cvar is written to the console log. */
static void config_editor_setText(dvar_t* dvar, const std::string& text)
{
    if (text != dvar->value.string)
        Dvar_SetString(dvar, text.c_str());
}

static std::string config_editor_getViewText(const char* reference, size_t count)
{
    return std::string(UI_SafeTranslateString(reference)) + " (" + std::to_string(count) + ")";
}

/** Makes the rows of the view with the search text. The selected line stays selected, or the one in its row. */
static void config_editor_updateRows()
{
    std::vector<int> oldRows;
    oldRows.swap(config_editor_rows);

    wchar_t filter[SERVER_BROWSER_TEXT_MAX];
    server_browser_normalize(ui_configFilterText->value.string, filter, SERVER_BROWSER_TEXT_MAX);
    const std::vector<configLine_t>& lines = config_editor_getViewLines();
    for (size_t i = 0; i < lines.size(); i++) {
        if (ui_configView->value.integer == CONFIG_VIEW_REMOVED && !config_editor_isRemoved(lines[i]))
            continue;
        if (filter[0] == L'\0' || server_browser_contains(lines[i].text.c_str(), filter))
            config_editor_rows.push_back((int)i);
    }
    config_editor_selected = menu_helper_keepSelected(config_editor_getList(), oldRows, config_editor_rows, config_editor_selected);

    config_editor_setText(ui_configViewAll, config_editor_getViewText("COD2X_CONFIG_VIEW_ALL", config_editor_lines.size()));
    config_editor_setText(ui_configViewRemoved, config_editor_getViewText("COD2X_CONFIG_VIEW_REMOVED", config_editor_countRemoved()));
    config_editor_setText(ui_configViewMissing, config_editor_getViewText("COD2X_CONFIG_VIEW_MISSING", config_editor_missing.size()));
}

/** Reads the config. isForced: makes the lines again also when the file is the same (a map registered more cvars). */
static void config_editor_load(bool isForced)
{
    std::string content = config_editor_readFile();
    if (!isForced && content == config_editor_content)
        return;
    config_editor_content = content;
    config_editor_lines = config_editor_parse(content);
    config_editor_missing = config_editor_findMissing(config_editor_lines);
    config_editor_updateRows();
}

static void config_editor_setView(int view)
{
    if (view < 0 || view >= CONFIG_VIEW_COUNT || view == ui_configView->value.integer)
        return;
    // The lines have the same indexes in the first two views, the missing cvars are another list
    if (view == CONFIG_VIEW_MISSING || ui_configView->value.integer == CONFIG_VIEW_MISSING) {
        config_editor_selected = -1;
        config_editor_rows.clear();
    }
    Dvar_SetInt(ui_configView, view);
    config_editor_updateRows();
}

int config_editor_getRowCount()
{
    return (int)config_editor_rows.size();
}

// Text of a column of the list, called by UI_FeederItemText. The list box draws the text in the color of the item, it reads
// it after the return: the color of the row is set here.
const char* config_editor_itemText(itemDef_t* item, int column, int index)
{
    static std::string text; // drawn after the return
    text_setLiteral(false);
    const listBoxDef_t* listBox = item ? (const listBoxDef_t*)item->listBoxData : NULL;
    if (!listBox || column < 0 || column >= CONFIG_COLUMN_COUNT || column >= listBox->numColumns || index < 0 || index >= (int)config_editor_rows.size())
        return NULL;

    const std::vector<configLine_t>& lines = config_editor_getViewLines();
    int number = config_editor_rows[index];
    if (number >= (int)lines.size())
        return NULL;
    const configLine_t& line = lines[number];

    static const float numberColor[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    const float* color = column == CONFIG_COLUMN_NUMBER ? numberColor : config_editor_getInfo(line).color;
    memcpy(item->window.foreColor, color, sizeof(item->window.foreColor));

    if (column == CONFIG_COLUMN_NUMBER) {
        text = line.type == CONFIG_LINE_MISSING ? "" : std::to_string(number + 1);
    } else if (column == CONFIG_COLUMN_MARK) {
        text = config_editor_isRemoved(line) ? "-" : "";
    } else {
        text = line.text;
        std::replace(text.begin(), text.end(), '\t', ' ');
        // The codes in the line are its characters. Until the next text or the end of the list (menu_feeder.cpp)
        text_setLiteral(true);
        menu_helper_fitColumn(text, item, column);
    }
    return text.c_str();
}

/** ownerdraw 413: what the selected line is, in the color of the row. */
void config_editor_drawInfo(const ownerDraw_t& draw)
{
    const configLine_t* line = config_editor_getSelected();
    if (!line)
        return;
    const configInfo_t& info = config_editor_getInfo(*line);
    float lineHeight = (float)UI_TextHeight(UI_GetFontHandle(draw.item->textFont, draw.scale), draw.scale) + 4.0f;
    menu_helper_drawText(draw, UI_SafeTranslateString(info.reference), draw.x, draw.y + lineHeight, draw.w, info.color, false, false);
}

// ownerdraw 414: text of the questions and messages with a name or a line under it
void config_editor_drawPopup(const ownerDraw_t& draw)
{
    menu_helper_drawPopupText(draw, config_editor_popupText, config_editor_popupName);
}

static void config_editor_showPopup(const char* popup, const char* reference, const std::string& name)
{
    config_editor_popupText = UI_SafeTranslateString(reference);
    config_editor_popupName = name;
    menu_helper_runScript(CONFIG_MENU, (std::string("open ") + popup).c_str());
}

/** The line can not be changed here: a message with what it is. */
static void config_editor_showInfo(const configLine_t& line)
{
    config_editor_showPopup(CONFIG_MENU_MESSAGE, config_editor_getInfo(line).reference, line.text);
}


// ======================================================================================================
// Changes
// ======================================================================================================

/** Keeps a line that would be removed, or the opposite. */
static void config_editor_toggle()
{
    const configLine_t* line = config_editor_getSelected();
    if (!line)
        return;
    if (line->type != CONFIG_LINE_UNKNOWN && line->type != CONFIG_LINE_MOD && line->type != CONFIG_LINE_SCRIPT) {
        config_editor_showInfo(*line);
        return;
    }
    config_editor_choices[line->cvar] = !config_editor_isRemoved(*line);
    config_editor_updateRows();
}

/** Opens the popup with the text of the selected line, of a cvar that is not in the config with its new line. */
static void config_editor_openEdit()
{
    const configLine_t* line = config_editor_getSelected();
    if (!line)
        return;
    config_editor_edited = *line;
    config_editor_editedIndex = config_editor_selected;
    if (line->type == CONFIG_LINE_MISSING)
        config_editor_edited.text = config_editor_makeLine(line->command, line->cvar, line->value).text;
    if (config_editor_edited.text.size() > CONFIG_LINE_MAX) {
        config_editor_showPopup(CONFIG_MENU_MESSAGE, "COD2X_CONFIG_ERROR_LONG", line->text);
        return;
    }
    Dvar_SetString(ui_configLine, config_editor_edited.text.c_str());
    menu_helper_runScript(CONFIG_MENU, "open " CONFIG_MENU_EDIT);
    menu_helper_editField(CONFIG_MENU_EDIT);
}

/** The game does not write the cvar into the config anymore. One the game knows is always written. */
static void config_editor_stopSaving(const std::string& cvar)
{
    dvar_t* dvar = Dvar_GetDvarByName(cvar.c_str());
    if (dvar && (dvar->flags & DVAR_EXTERNAL))
        dvar->flags = (enum dvarFlags_e)(dvar->flags & ~DVAR_ARCHIVE);
}

/** True for the same value, also when it is written in another way ("1.0" and "1"). */
static bool config_editor_isSameValue(const std::string& a, const std::string& b)
{
    char* endA;
    char* endB;
    double numberA = strtod(a.c_str(), &endA);
    double numberB = strtod(b.c_str(), &endB);
    bool areNumbers = !a.empty() && !b.empty() && *endA == '\0' && *endB == '\0';
    return areNumbers ? (float)numberA == (float)numberB : _stricmp(a.c_str(), b.c_str()) == 0;
}

static std::string config_editor_getCvarValue(const std::string& cvar)
{
    dvar_t* dvar = Dvar_GetDvarByName(cvar.c_str());
    return dvar ? Dvar_ValueToString(dvar, dvar->latchedValue) : "";
}

/** True if the name is one of a key, like bind accepts it. */
static bool config_editor_isKeyName(const std::string& name)
{
    for (int key = 0; key < KEY_COUNT; key++) {
        if (_stricmp(Key_KeynumToString(key, 0), name.c_str()) == 0)
            return true;
    }
    return name.size() == 1;
}

/**
 * Runs the changed line in the game: the game writes the config from its cvars and binds, so a change only in the file would
 * be lost. Other commands (exec, quit) are not run. False if the game refused it, the console has the reason.
 */
static bool config_editor_runLine(const configLine_t& line)
{
    if (line.type == CONFIG_LINE_BIND) {
        Cmd_ExecuteString(line.text.c_str());
        return config_editor_isKeyName(line.key);
    }
    if (line.cvar.empty())
        return true;
    std::string oldValue = config_editor_getCvarValue(line.cvar);
    Cmd_ExecuteString(line.text.c_str());
    // Out of the limits, read only or a cheat
    std::string newValue = config_editor_getCvarValue(line.cvar);
    return newValue != oldValue || config_editor_isSameValue(newValue, line.value);
}

/** Takes back what the old line did, if the new one is of another key or cvar. */
static void config_editor_undoLine(const configLine_t& oldLine, const configLine_t& newLine)
{
    if (!oldLine.key.empty() && _stricmp(oldLine.key.c_str(), newLine.key.c_str()) != 0)
        Cmd_ExecuteString(("unbind \"" + oldLine.key + "\"").c_str());
    if (!oldLine.cvar.empty() && _stricmp(oldLine.cvar.c_str(), newLine.cvar.c_str()) != 0)
        config_editor_stopSaving(oldLine.cvar);
}

/** Index of the edited line in the file, which the game could write again while the popup was open. -1 = it has no line. */
static int config_editor_findEdited()
{
    const configLine_t& edited = config_editor_edited;
    const std::vector<configLine_t>& lines = config_editor_lines;
    int index = config_editor_editedIndex;
    if (edited.type != CONFIG_LINE_MISSING && index < (int)lines.size() && lines[index].raw == edited.raw)
        return index;
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i].raw == edited.raw ||
            (!edited.cvar.empty() && _stricmp(lines[i].cvar.c_str(), edited.cvar.c_str()) == 0) ||
            (!edited.key.empty() && _stricmp(lines[i].key.c_str(), edited.key.c_str()) == 0))
            return (int)i;
    }
    return -1;
}

/** Changes the line to the text of the popup, in the game and in the file. Without a text the line is removed. */
static void config_editor_applyEdit()
{
    const configLine_t edited = config_editor_edited;
    std::string text = ui_configLine->value.string;
    text.resize(text.find_last_not_of(" \t") + 1);

    menu_helper_endEdit();
    menu_helper_runScript(CONFIG_MENU_EDIT, "close " CONFIG_MENU_EDIT);

    bool isMissing = edited.type == CONFIG_LINE_MISSING;
    if (isMissing ? text.empty() : text == edited.text)
        return;
    if (text.empty() && edited.type == CONFIG_LINE_GAME) { // the game would write it again
        config_editor_showInfo(edited);
        return;
    }
    const configLine_t newLine = config_editor_parseLine(text + (isMissing ? "\n" : edited.raw.substr(edited.text.size())));
    if (!config_editor_runLine(newLine)) {
        config_editor_showPopup(CONFIG_MENU_MESSAGE, "COD2X_CONFIG_ERROR_VALUE", text);
        return;
    }
    if (!isMissing)
        config_editor_undoLine(edited, newLine);
    Controls_GetConfig(); // the key rows of Controls write back the keys they know

    config_editor_load(false);
    std::vector<configLine_t> lines = config_editor_lines;
    int index = config_editor_findEdited();
    if (index < 0 && !text.empty()) {
        if (!lines.empty() && lines.back().raw.back() != '\n')
            lines.back().raw += "\n";
        index = (int)lines.size();
        lines.push_back(newLine);
    }
    // The other lines of the cvar: the last one would win
    for (configLine_t& line : lines) {
        if (!newLine.cvar.empty() && _stricmp(line.cvar.c_str(), newLine.cvar.c_str()) == 0)
            line = config_editor_makeLine(line.command, line.cvar, config_editor_getCvarValue(newLine.cvar));
    }
    if (index >= 0) {
        if (text.empty())
            lines.erase(lines.begin() + index);
        else
            lines[index] = newLine;
    }
    if (!config_editor_writeLines(lines))
        config_editor_showPopup(CONFIG_MENU_MESSAGE, "COD2X_CONFIG_ERROR_WRITE", config_editor_getPath());
    config_editor_load(true);
}

/** Asks if the marked lines should be removed. */
static void config_editor_openClean()
{
    int count = config_editor_countRemoved();
    if (count == 0) {
        config_editor_showPopup(CONFIG_MENU_MESSAGE, "COD2X_CONFIG_NOTHING", "");
        return;
    }
    config_editor_showPopup(CONFIG_MENU_CONFIRM, "COD2X_CONFIG_CONFIRM", std::to_string(count) + " / " + std::to_string(config_editor_lines.size()));
}

/** Removes the marked lines from the file and stops the game from saving their cvars. */
static void config_editor_clean()
{
    config_editor_load(false); // the game could write it while the question was open

    std::vector<configLine_t> kept, removed;
    for (const configLine_t& line : config_editor_lines)
        (config_editor_isRemoved(line) ? removed : kept).push_back(line);
    if (removed.empty())
        return;

    std::string backup = config_editor_canWrite() ? config_editor_backup() : "";
    if (backup.empty() || !config_editor_writeLines(kept)) {
        config_editor_showPopup(CONFIG_MENU_MESSAGE, "COD2X_CONFIG_ERROR_WRITE", config_editor_getPath());
        return;
    }
    for (const configLine_t& line : removed)
        config_editor_stopSaving(line.cvar);
    Com_Printf("config_editor: %i lines removed from the config, the old one is %s\n", (int)removed.size(), backup.c_str());

    config_editor_setView(CONFIG_VIEW_ALL);
    config_editor_load(true);
    config_editor_showPopup(CONFIG_MENU_MESSAGE, "COD2X_CONFIG_DONE", backup);
}


// ======================================================================================================
// Module
// ======================================================================================================

// Key of the open menu: the list gets the keys wherever the cursor is
bool config_editor_handleKey(menuDef_t* menu, int key, int down)
{
    if (!down || !menu || !menu->window.name || (key & K_CHAR_FLAG))
        return false;
    const char* name = menu->window.name;
    if (_stricmp(name, CONFIG_MENU_EDIT) == 0) {
        if (!menu_helper_handleEditKey(menu, key))
            return false;
        config_editor_applyEdit();
        return true;
    }
    if (menu_helper_handlePopupKey(menu, key, CONFIG_MENU_CONFIRM, "config_editor yes\n", CONFIG_MENU_MESSAGE))
        return true;

    itemDef_t* list = _stricmp(name, CONFIG_MENU) == 0 ? config_editor_getList() : NULL;
    if (!list || g_editingField) // the search text is written
        return false;
    if (menu_helper_handleListKey(list, key, (int)config_editor_rows.size()))
        return true;
    switch (key) {
        case K_DEL:
            Cbuf_AddText("config_editor toggle\n");
            return true;
        case K_ENTER:
        case K_KP_ENTER:
            if (menu_helper_isButtonFocused(menu))
                return false;
            Cbuf_AddText("config_editor edit\n");
            return true;
    }
    return false;
}

/** config_editor <action>: the buttons of the menu. */
static void config_editor_command()
{
    std::string action = Cmd_Argv(1);

    if (!menu_helper_getOpenMenu(CONFIG_MENU)) {
        Com_Printf("config_editor: used by the menu Options - Game - Config\n");
        return;
    }
    if (action == "view") {
        config_editor_setView(atoi(Cmd_Argv(2)));
    } else if (action == "toggle") {
        config_editor_toggle();
    } else if (action == "edit") {
        config_editor_openEdit();
    } else if (action == "ok") {
        if (menu_helper_getOpenMenu(CONFIG_MENU_EDIT))
            config_editor_applyEdit();
    } else if (action == "folder") {
        config_editor_openFolder();
    } else if (action == "clean") {
        config_editor_openClean();
    } else if (action == "yes") {
        if (!menu_helper_getOpenMenu(CONFIG_MENU_CONFIRM))
            return;
        menu_helper_runScript(CONFIG_MENU_CONFIRM, "close " CONFIG_MENU_CONFIRM);
        config_editor_clean();
    }
}

/** Called every frame on frame start. */
void config_editor_frame()
{
    static itemDef_t* lastList = NULL;
    static int checkTime = 0;
    itemDef_t* list = config_editor_getList();
    bool isOpened = list && list != lastList;
    lastList = list;
    if (!list)
        return;

    // Another row was selected by the mouse or a key
    if (!isOpened && list->cursorPos >= 0 && list->cursorPos < (int)config_editor_rows.size())
        config_editor_selected = config_editor_rows[list->cursorPos];

    if (isOpened || com_frameTime - checkTime > CONFIG_CHECK_MS) {
        checkTime = com_frameTime;
        config_editor_load(isOpened);
    }
    if (ui_configFilterText->modified) {
        ui_configFilterText->modified = false;
        config_editor_updateRows();
    }
    config_editor_setText(ui_configPath, config_editor_getShortPath());
    const configLine_t* line = config_editor_getSelected();
    config_editor_setText(ui_configToggle, UI_SafeTranslateString(line && config_editor_isRemoved(*line) ? "COD2X_CONFIG_KEEP" : "COD2X_CONFIG_REMOVE"));
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void config_editor_init()
{
    ui_configView = Dvar_RegisterInt("ui_configView", CONFIG_VIEW_ALL, 0, CONFIG_VIEW_COUNT - 1, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_configFilterText = Dvar_RegisterString("ui_configFilterText", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_configViewAll = Dvar_RegisterString("ui_configViewAll", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_configViewRemoved = Dvar_RegisterString("ui_configViewRemoved", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_configViewMissing = Dvar_RegisterString("ui_configViewMissing", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_configPath = Dvar_RegisterString("ui_configPath", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_configToggle = Dvar_RegisterString("ui_configToggle", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_configLine = Dvar_RegisterString("ui_configLine", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    Cmd_AddCommand("config_editor", config_editor_command);
}
