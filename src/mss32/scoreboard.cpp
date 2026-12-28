/*
 * Scoreboard defined by the scripts of the server (CoD2x): the client side. The server side with the GSC functions is in
 * shared/gsc_scoreboard.cpp, the format of the data in shared/scoreboard_format.h.
 *
 * It is drawn instead of the scoreboard of the game (TAB, end of the map) only when the server sent a definition - the mods without it have
 * the original scoreboard. The same table is drawn by the menu item 506 (ownerdraw_scoreboard.cpp).
 *
 * This file has the data from the server and the hooks, the drawing is in scoreboard_draw.cpp, the console command for the tests in
 * scoreboard_debug.cpp.
 */

#include "scoreboard.h"

#include <stdio.h>
#include <stdlib.h>

#include "shared.h"
#include "client_data.h"
#include "language.h"
#include "scoreboard_internal.h"
#include "teams.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_server.h"


// Parsed when the data from the server change (scoreboard_frame)
scoreboardData_t scoreboard_current;
std::vector<scoreboardSnapshot_t> scoreboard_snapshots;     // of the previous maps, from the oldest one


// ------------------------------------------------------------------------------------------------------------------------------ data

static float scoreboard_parseWidth(const std::vector<std::string>& fields, size_t index)
{
    return (float)std::clamp(atoi(data_format_getField(fields, index).c_str()), SCOREBOARD_WIDTH_MIN, SCOREBOARD_WIDTH_MAX);
}

/** A number the server sent in thousandths, min and max are in them too. */
static float scoreboard_parseThousandths(const std::string& text, int min, int max)
{
    return (float)std::clamp(atoi(text.c_str()), min, max) / 1000.0f;
}

static float scoreboard_parseFontSize(const std::vector<std::string>& fields, size_t index)
{
    return scoreboard_parseThousandths(data_format_getField(fields, index), SCOREBOARD_FONT_MIN, SCOREBOARD_FONT_MAX);
}

/** before = the columns in front of it, only they can have a place for it. */
static scoreboardColumn_t scoreboard_parseColumn(const std::vector<std::string>& fields, const std::vector<scoreboardColumn_t>& before)
{
    auto number = [&](size_t index) { return atoi(data_format_getField(fields, index).c_str()); };
    std::string flags = data_format_getField(fields, 10);
    auto flag = [&](char letter) { return flags.find(letter) != std::string::npos; };

    scoreboardColumn_t column;
    column.name = data_format_getField(fields, 1);
    std::string type = data_format_getField(fields, 2);
    column.icon = type == "i";
    column.width = (float)std::clamp(number(3), 0, SCOREBOARD_WIDTH_MAX);
    std::string align = data_format_getField(fields, 4);
    column.align = align.empty() ? 'c' : align[0];
    column.heading = data_format_getField(fields, 5);
    column.headingRow = number(6) == 2 ? 1 : 0;
    column.headingScale = scoreboard_parseFontSize(fields, 7);
    column.scale = scoreboard_parseFontSize(fields, 8);
    if (column.icon || type == "t")     // a type of a newer server is shown nowhere, the column only keeps its place for the values of the others
        column.targets.letters = data_format_getField(fields, 9);
    column.line = flag('l');
    column.autohide = flag('a');
    int cell = data_format_getField(fields, 11).empty() ? -1 : number(11);
    if (cell >= 0 && cell < (int)before.size() && before[cell].cell < 0 && before[cell].icon == column.icon)
        column.cell = cell;
    std::string margin = data_format_getField(fields, 12);
    if (!margin.empty())
        column.margin = scoreboard_parseThousandths(margin, 0, SCOREBOARD_COLUMN_MARGIN_MAX);
    return column;
}

static scoreboardBackground_t scoreboard_parseBackground(const std::vector<std::string>& fields)
{
    scoreboardBackground_t background;
    background.name = data_format_getField(fields, 1);
    std::string style = data_format_getField(fields, 2);
    background.style = style.empty() ? 0 : style[0];
    background.length = scoreboard_parseThousandths(data_format_getField(fields, 3), SCOREBOARD_BACKGROUND_LENGTH_MIN, 1000);
    background.alpha = scoreboard_parseThousandths(data_format_getField(fields, 4), 0, 1000);
    background.targets.letters = data_format_getField(fields, 5);
    return background;
}

static scoreboardDef_t scoreboard_parseDef(const std::string& text)
{
    scoreboardDef_t def;

    std::vector<std::string> records = data_format_split(text, '|');
    if (records[0] != "1")          // none, or a format of a newer server
        return def;

    for (size_t i = 1; i < records.size(); i++) {
        std::vector<std::string> fields = data_format_split(records[i], ',');
        std::string value = data_format_getField(fields, 1);
        if (fields[0] == "w") {
            def.tabWidth = scoreboard_parseWidth(fields, 1);
            def.intermissionWidth = scoreboard_parseWidth(fields, 2);
        } else if (fields[0] == "o")
            def.order = value;
        else if (fields[0] == "f") {
            def.teamsScale = scoreboard_parseFontSize(fields, 1);
            def.footerScale = scoreboard_parseFontSize(fields, 2);
        } else if (fields[0] == "m")
            def.contextMenu = value;
        else if (fields[0] == "c" && def.columns.size() < SCOREBOARD_COLUMNS_MAX)
            def.columns.push_back(scoreboard_parseColumn(fields, def.columns));
        else if (fields[0] == "b" && def.backgrounds.size() < SCOREBOARD_BACKGROUNDS_MAX)
            def.backgrounds.push_back(scoreboard_parseBackground(fields));
    }
    def.active = !def.columns.empty();
    return def;
}

static scoreboardProgress_t scoreboard_parseProgress(const std::string& text)
{
    scoreboardProgress_t progress;

    std::vector<std::string> parts = data_format_split(text, '|');
    std::vector<std::string> head = data_format_split(parts[0], ',');
    if (head.size() < 3)
        return progress;
    progress.teams[1] = head[1];
    progress.teams[2] = head[2];
    int halfRounds = std::min(atoi(head[0].c_str()), SCOREBOARD_HALF_ROUNDS_MAX);
    if (halfRounds < 0 || parts.size() < 3)
        return progress;

    progress.shown = true;
    for (const std::string& icon : data_format_split(parts[1], ',')) {
        if (progress.icons.size() < SCOREBOARD_EVENT_ICONS_MAX)
            progress.icons.push_back(data_format_getShort(icon));
    }

    std::vector<scoreboardSection_t>& sections = progress.sections;
    sections.resize(1);
    sections[0].halfRounds = halfRounds;

    std::vector<std::string> events = data_format_split(parts[2], ',');
    events.resize(std::min(events.size(), (size_t)SCOREBOARD_EVENTS_MAX));
    for (const std::string& event : events) {
        if (event.empty())
            continue;
        scoreboardSection_t& section = sections.back();
        switch (event[0]) {
            case '0': case '1': case '2': {
                scoreboardRound_t round;
                round.team = event[0] - '0';
                if (event.size() > 1)
                    round.icon = event[1] - 'a';
                section.rounds.push_back(round);
                section.score[round.team]++;
                break;
            }
            case 'T': {
                scoreboardTimeout_t timeout;
                timeout.rounds = (int)section.rounds.size();
                timeout.team = event.size() > 1 && event[1] == '2' ? 2 : 1;
                if (event.size() > 2)
                    timeout.icon = event[2] - 'a';
                section.timeouts.push_back(timeout);
                break;
            }
            case 'H':
                // Both halves of an overtime are in one section
                if (!section.overtime) {
                    scoreboardSection_t next;
                    next.halfRounds = halfRounds;
                    sections.push_back(next);
                }
                break;
            case 'O': {
                scoreboardSection_t next;
                next.overtime = true;
                next.halfRounds = std::clamp(atoi(event.c_str() + 1), 0, SCOREBOARD_HALF_ROUNDS_MAX);
                sections.push_back(next);
                break;
            }
        }
    }
    return progress;
}

static std::vector<scoreboardFooter_t> scoreboard_parseFooters(const std::string& text)
{
    std::vector<scoreboardFooter_t> footers;
    for (const std::string& record : data_format_split(text, '|')) {
        std::vector<std::string> fields = data_format_split(record, ',');
        if (fields.size() < 3 || fields[1].empty() || footers.size() >= SCOREBOARD_FOOTERS_MAX)
            continue;
        scoreboardFooter_t footer;
        footer.name = data_format_getShort(fields[0]);
        footer.targets.letters = data_format_getShort(fields[1]);
        footer.text = data_format_unescape(fields[2]);
        footers.push_back(footer);
    }
    return footers;
}

static scoreboardValue_t scoreboard_parseValue(const std::string& text)
{
    scoreboardValue_t value;
    std::vector<std::string> parts = data_format_split(text, '/');
    value.text = data_format_getShort(parts[0]);
    if (parts.size() < 3)
        return value;
    value.size = scoreboard_parseThousandths(parts[1], SCOREBOARD_ICON_SIZE_MIN, SCOREBOARD_ICON_SIZE_FULL);
    value.hasColor = data_format_parseColor(parts[2], value.color);
    return value;
}

static scoreboardBackgroundValue_t scoreboard_parseBackgroundValue(const std::string& text)
{
    scoreboardBackgroundValue_t value;
    std::vector<std::string> parts = data_format_split(text, '.');
    value.shown = data_format_parseColor(parts[0], value.color);
    if (parts.size() > 1)
        value.alpha = scoreboard_parseThousandths(parts[1], 0, 1000);
    return value;
}

static std::vector<scoreboardRow_t> scoreboard_parseTable(const std::string& text)
{
    std::vector<scoreboardRow_t> rows;
    for (const std::string& record : data_format_split(text, '|')) {
        std::vector<std::string> fields = data_format_split(record, ',');
        if (fields.size() < 5 || rows.size() >= MAX_CLIENTS + SCOREBOARD_SCRIPT_ROWS_MAX)
            continue;
        scoreboardRow_t row;
        sscanf(fields[0].c_str(), "%d.%d", &row.clientNum, &row.tag);
        if (row.clientNum < -1 || row.clientNum >= MAX_CLIENTS)
            continue;
        row.relation = fields[1].empty() ? 0 : fields[1][0];
        row.teamName = fields[2];
        std::vector<std::string> backgrounds = data_format_split(fields[3], ':');
        for (size_t i = 0; i < backgrounds.size() && i < SCOREBOARD_BACKGROUNDS_MAX; i++)
            row.backgrounds[i] = scoreboard_parseBackgroundValue(backgrounds[i]);
        for (const std::string& value : data_format_split(fields[4], ':'))
            row.values.push_back(scoreboard_parseValue(value));
        row.values.resize(SCOREBOARD_COLUMNS_MAX);
        rows.push_back(row);
    }
    return rows;
}

/** The snapshot with the id, NULL = the server does not have it (any more). */
scoreboardSnapshot_t* scoreboard_getSnapshot(int id)
{
    for (scoreboardSnapshot_t& snapshot : scoreboard_snapshots) {
        if (snapshot.id == id)
            return &snapshot;
    }
    return NULL;
}

/** The list of the snapshots, their data are read after it. */
static void scoreboard_parseSnapshots(const std::string& text)
{
    std::vector<scoreboardSnapshot_t> snapshots;
    for (const std::string& record : data_format_split(text, '|')) {
        std::vector<std::string> fields = data_format_split(record, ',');
        int id = atoi(fields[0].c_str());
        if (id <= 0 || snapshots.size() >= SCOREBOARD_SNAPSHOTS_MAX)
            continue;
        snapshots.push_back(scoreboardSnapshot_t());
        snapshots.back().id = id;
        snapshots.back().label = data_format_getField(fields, 1);
    }
    scoreboard_snapshots = snapshots;
}

/** Data of one snapshot, one that is not in the list is not used. */
static void scoreboard_parseSnapshot(const std::string& text)
{
    std::vector<std::string> parts = data_format_split(text, ';');
    scoreboardSnapshot_t* snapshot = scoreboard_getSnapshot(atoi(parts[0].c_str()));
    if (!snapshot || parts.size() < 6)
        return;
    scoreboardData_t& data = snapshot->data;
    data.snapshot = snapshot->id;
    data.def = scoreboard_parseDef(parts[1]);
    data.progress = scoreboard_parseProgress(parts[2]);
    data.footers = scoreboard_parseFooters(parts[3]);
    data.rows = scoreboard_parseTable(parts[4]);
    for (scoreboardRow_t& row : data.rows)
        row.clientNum = -1;         // nothing of it is about the players in the slots now
    data.snapshotTeams = teams_parseList(parts[5]);
    snapshot->received = data.def.active;
}

/** True when the server has its own scoreboard. */
bool scoreboard_isActive()
{
    return scoreboard_current.def.active;
}

/** Name of the context menu of a clicked player, "" = none. */
const std::string& scoreboard_getContextMenu()
{
    return scoreboard_current.def.contextMenu;
}

/** Row of the player in the last table, NULL = he is not there. */
static const scoreboardRow_t* scoreboard_getRow(int clientNum)
{
    for (const scoreboardRow_t& row : scoreboard_current.rows) {
        if (row.clientNum == clientNum && clientNum >= 0)
            return &row;
    }
    return NULL;
}

/** Number of the team the row is in (data.getTeams()), -1 = it is not known yet. */
int scoreboard_getRowTeam(const scoreboardData_t& data, const scoreboardRow_t& row)
{
    return row.clientNum >= 0 ? teams_getOfPlayer(row.clientNum) : teams_find(data.getTeams(), row.teamName);
}

/** What the player is for this one: t = mate or himself, e = enemy, o = spectator, s = this one is a spectator, 0 = nothing of it or he is not in the table. */
char scoreboard_getRelation(int clientNum)
{
    const scoreboardRow_t* row = scoreboard_getRow(clientNum);
    return row ? row->relation : 0;
}

/** Number of the player in the slot, another player in the same slot has another one. -1 = he is not there. */
int scoreboard_getTag(int clientNum)
{
    const scoreboardRow_t* row = scoreboard_getRow(clientNum);
    return row ? row->tag : -1;
}

/** Translated value of the column (also of one that is not shown) for the player, false = there is no such column or player. */
bool scoreboard_getValue(int clientNum, const std::string& name, std::string* value)
{
    const scoreboardRow_t* row = scoreboard_getRow(clientNum);
    const std::vector<scoreboardColumn_t>& columns = scoreboard_current.def.columns;
    for (size_t i = 0; row && i < columns.size(); i++) {
        if (Q_stricmp(columns[i].name.c_str(), name.c_str()))
            continue;
        *value = scoreboard_localize(row->values[i].text);
        return true;
    }
    return false;
}

/** Text of the script, translated. */
std::string scoreboard_localize(const std::string& text)
{
    return language_message_localizeText(text, "scoreboard text");
}

/** Objective of the player as in the original: translated, with the names of the bound keys, a written "\n" is a new line too. */
std::string scoreboard_getObjective()
{
    char text[1024];
    language_message_localizeWithKeys(cg.objectiveText, "scoreboard objective info", text, sizeof(text));

    std::string objective = text;
    for (size_t at = objective.find("\\n"); at != std::string::npos; at = objective.find("\\n", at))
        objective.replace(at, 2, "\n");
    return objective;
}


// ------------------------------------------------------------------------------------------------------------------------------ hooks

// 004d95a0    void CG_DrawScoreboard_Backdrop(float alpha)
static void CG_DrawScoreboard_Backdrop(float alpha)
{
    // CoD2x: The scoreboard of the server, all of it is drawn here
    if (scoreboard_isActive()) {
        scoreboardView_t view;
        bool intermission = scoreboard_draw_isIntermission();
        view.target = intermission ? SCOREBOARD_TARGET_INTERMISSION : SCOREBOARD_TARGET_TAB;
        view.w = intermission ? scoreboard_current.def.intermissionWidth : scoreboard_current.def.tabWidth;
        view.x = 320.0f - view.w * 0.5f;
        view.horzAlign = HORIZONTAL_ALIGN_SUBLEFT;
        view.vertAlign = VERTICAL_ALIGN_SUBTOP;
        view.alpha = alpha;
        view.scroll = cg.scoreboardScroll;
        scoreboard_draw(&view);
        cg.scoreboardScroll = view.scroll;
        cg.scoreboardOverflow = view.overflow;
        return;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004d95a0, 1, PUSH(alpha));
}

// 004da980    void CG_DrawScoreboard_ScoresList(float alpha)
static void CG_DrawScoreboard_ScoresList(float alpha)
{
    // CoD2x: The scoreboard of the server was drawn already
    if (scoreboard_isActive())
        return;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004da980, 1, PUSH(alpha));
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void scoreboard_init()
{
    #if DEBUG
    Cmd_AddCommand("scoreboard", scoreboard_debug_cmdPrint);
    #endif
}

/** Called every frame. */
void scoreboard_frame()
{
    static struct { int def, progress, footer, table, snapshots, snapshot[SCOREBOARD_SNAPSHOTS_MAX]; } changes = {};
    if (client_data_isNew(SERVER_DATA_SCOREBOARD_DEF, &changes.def))
        scoreboard_current.def = scoreboard_parseDef(client_data_get(SERVER_DATA_SCOREBOARD_DEF));
    if (client_data_isNew(SERVER_DATA_SCOREBOARD_PROGRESS, &changes.progress))
        scoreboard_current.progress = scoreboard_parseProgress(client_data_get(SERVER_DATA_SCOREBOARD_PROGRESS));
    if (client_data_isNew(SERVER_DATA_SCOREBOARD_FOOTER, &changes.footer))
        scoreboard_current.footers = scoreboard_parseFooters(client_data_get(SERVER_DATA_SCOREBOARD_FOOTER));
    if (client_data_isNew(SERVER_DATA_SCOREBOARD_TABLE, &changes.table))
        scoreboard_current.rows = scoreboard_parseTable(client_data_get(SERVER_DATA_SCOREBOARD_TABLE));
    // A new list has no data yet, so then all of them are read again
    bool newList = client_data_isNew(SERVER_DATA_SCOREBOARD_SNAPSHOTS, &changes.snapshots);
    if (newList)
        scoreboard_parseSnapshots(client_data_get(SERVER_DATA_SCOREBOARD_SNAPSHOTS));
    for (int i = 0; i < SCOREBOARD_SNAPSHOTS_MAX; i++) {
        serverDataChannel_t channel = (serverDataChannel_t)(SERVER_DATA_SCOREBOARD_SNAPSHOT + i);
        if (client_data_isNew(channel, &changes.snapshot[i]) || newList)
            scoreboard_parseSnapshot(client_data_get(channel));
    }
}

/** Called before the entry point is called. Used to patch the memory. */
void scoreboard_patch()
{
    // CG_DrawScoreboard
    patch_call(0x004dac6a, (unsigned int)CG_DrawScoreboard_Backdrop);
    patch_call(0x004dac73, (unsigned int)CG_DrawScoreboard_ScoresList);
}
