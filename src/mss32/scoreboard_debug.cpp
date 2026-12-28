/*
 * Console command "scoreboard" (debug builds): what came from the server (scoreboard.cpp) and what was drawn (scoreboard_draw.cpp), for the tests.
 */

#include "scoreboard.h"

#if DEBUG

#include "shared.h"
#include "client_data.h"
#include "scoreboard_internal.h"
#include "teamcolor.h"
#include "teams.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_common.h"

/** What the row has in the backgrounds: "|mark=ff3333/0.35|left=", nothing after "=" when it has none there. */
static std::string scoreboard_debug_getBackgrounds(const scoreboardDef_t& def, const scoreboardRow_t& row)
{
    std::string text;
    for (size_t i = 0; i < def.backgrounds.size(); i++) {
        const scoreboardBackgroundValue_t& value = row.backgrounds[i];
        text += "|" + client_data_getPrintable(def.backgrounds[i].name) + "=";
        if (value.shown)
            text += data_format_makeColor(value.color) + va("/%.2f", value.getAlpha(def.backgrounds[i]));
    }
    return text;
}

/** Everything that was read from the texts of the server, without the translations, for the test that the old formats are read the same. */
static void scoreboard_debug_printParsed(const scoreboardData_t& data)
{
    auto text = client_data_getPrintable;
    auto icon = [](int index) { return index < 0 ? '-' : (char)('a' + index); };

    const scoreboardDef_t& def = data.def;
    Com_Printf("def active %d width %.0f %.0f order %s fonts %.3f %.3f menu %s\n", def.active, def.tabWidth, def.intermissionWidth, def.order.c_str(),
        def.teamsScale, def.footerScale, text(def.contextMenu).c_str());
    for (const scoreboardColumn_t& column : def.columns)
        Com_Printf("def column %s icon %d width %.0f align %c heading %s row %d fonts %.3f %.3f targets %s line %d autohide %d margin %g%s\n",
            text(column.name).c_str(), column.icon, column.width, column.align, text(column.heading).c_str(), column.headingRow, column.headingScale,
            column.scale, column.targets.letters.c_str(), column.line, column.autohide, column.margin, column.cell >= 0 ? va(" cell %d", column.cell) : "");
    for (const scoreboardBackground_t& background : def.backgrounds)
        Com_Printf("def background %s style %s length %.2f alpha %.2f targets %s\n", text(background.name).c_str(),
            background.style == 'f' ? "full" : background.style == 'g' ? "gradient" : "-", background.length, background.alpha,
            background.targets.letters.c_str());

    Com_Printf("progress shown %d teams %s %s\n", data.progress.shown, data.progress.teams[1].c_str(), data.progress.teams[2].c_str());
    for (const std::string& name : data.progress.icons)
        Com_Printf("progress icon %s\n", text(name).c_str());
    for (const scoreboardSection_t& section : data.progress.sections) {
        std::string events;
        for (const scoreboardRound_t& round : section.rounds)
            events += va(" %d%c", round.team, icon(round.icon));
        for (const scoreboardTimeout_t& timeout : section.timeouts)
            events += va(" timeout:%d:%d%c", timeout.rounds, timeout.team, icon(timeout.icon));
        Com_Printf("progress section half %d overtime %d events%s\n", section.halfRounds, section.overtime, events.c_str());
    }

    for (const teamsTeam_t& team : data.getTeams())
        Com_Printf("team %s heading %s icon %s color %s score %s order %d empty %c game %d\n", text(team.name).c_str(), text(team.heading).c_str(),
            text(team.icon).c_str(), team.hasColor ? data_format_makeColor(team.color).c_str() : "-", team.hasScore ? va("%d", team.score) : "-",
            team.order, team.showEmpty ? team.showEmpty : '-', team.gameColor);
    for (const scoreboardFooter_t& footer : data.footers)
        Com_Printf("footer %s targets %s text %.3000s\n", text(footer.name).c_str(), footer.targets.letters.c_str(), text(footer.text).c_str());
    for (const scoreboardRow_t& row : data.rows) {
        std::string values;
        for (size_t i = 0; i < def.columns.size(); i++) {
            const scoreboardValue_t& value = row.values[i];
            values += " " + text(value.text) + va("/%.3f/", value.size) + (value.hasColor ? data_format_makeColor(value.color) : "");
        }
        Com_Printf("row %d tag %d relation %c team %s backgrounds %s values%s\n", row.clientNum, row.tag, row.relation ? row.relation : '-',
            text(row.teamName).c_str(), scoreboard_debug_getBackgrounds(def, row).c_str(), values.c_str());
    }
}

/** The table with the translated texts. */
static void scoreboard_debug_printData(const scoreboardData_t& data)
{
    const std::vector<teamsTeam_t>& teams = data.getTeams();
    Com_Printf("active %d columns %d rounds %d progress %s %s\n", data.def.active, (int)data.def.columns.size(),
        (int)data.progress.sections.size(), data.progress.teams[1].c_str(), data.progress.teams[2].c_str());
    for (int team : scoreboard_draw_getTeams(data))         // the headings from the top, the command "teams" prints more about them
        Com_Printf("heading %s score %s\n", teams[team].name.c_str(), teams[team].hasScore ? va("%d", teams[team].score) : "-");
    for (const scoreboardRow_t& row : data.rows) {
        std::string values;
        for (size_t i = 0; i < data.def.columns.size(); i++) {      // an icon with a color and a size: compass_friendly_w@1.00,0.30,0.40*0.70
            const scoreboardValue_t& value = row.values[i];
            values += "|" + data.def.columns[i].name + "=" + scoreboard_localize(value.text);
            if (value.hasColor)
                values += va("@%.2f,%.2f,%.2f", value.color[0], value.color[1], value.color[2]);
            if (value.size < 1.0f)
                values += va("*%.2f", value.size);
        }
        int team = scoreboard_getRowTeam(data, row);
        Com_Printf("row %d team %s relation %c color %s backgrounds %s values%s\n", row.clientNum, team < 0 ? "?" : teams[team].name.c_str(),
            row.relation ? row.relation : '-', teamcolor_getPlayerText(row.clientNum).c_str(),
            scoreboard_debug_getBackgrounds(data.def, row).c_str(), values.c_str());
    }
    for (const std::string& line : data_format_split(scoreboard_getObjective(), '\n'))
        Com_Printf("objective %s\n", line.c_str());
    for (const scoreboardFooter_t& footer : data.footers)
        Com_Printf("footer %s %.10s %.1000s\n", footer.name.c_str(), footer.targets.letters.c_str(), scoreboard_localize(footer.text).c_str());
}

/** Places and sizes of what was drawn the last time. */
static void scoreboard_debug_printDrawn()
{
    Com_Printf("heights headings %.1f team %.1f row %.1f footer %.1f\n", scoreboard_draw_heights.headings, scoreboard_draw_heights.team,
        scoreboard_draw_heights.row, scoreboard_draw_heights.footer);
    for (const scoreboardDrawnColumn_t& drawn : scoreboard_draw_columns)
        Com_Printf("column %s x %.1f width %.1f%s%s%s\n", drawn.name.c_str(), drawn.x, drawn.width, drawn.cell.empty() ? "" : " cell ", drawn.cell.c_str(),
            drawn.margin != SCOREBOARD_COLUMN_MARGIN / 1000.0f ? va(" margin %g", drawn.margin) : "");
    for (const scoreboardDrawnHeading_t& drawn : scoreboard_draw_headingTexts)
        Com_Printf("drawn heading %s x %.1f width %.1f line %.1f\n", drawn.name.c_str(), drawn.x, drawn.width, drawn.line);
    for (const scoreboardDrawnBackground_t& drawn : scoreboard_draw_backgrounds)
        Com_Printf("drawn %d %s\n", drawn.clientNum, drawn.text.c_str());
    for (const scoreboardDrawnValue_t& drawn : scoreboard_draw_values)
        Com_Printf("drawn %d %s width %.1f of %.1f full %.1f x %.1f\n", drawn.clientNum, drawn.column.c_str(), drawn.width, drawn.maxWidth, drawn.fullWidth,
            drawn.x);
}

/**
 * "scoreboard": the table as it came from the server and what was drawn the last time. "scoreboard drawn": the table of the last drawn one, it can be
 * a snapshot. "scoreboard tabs": the buttons of the maps. "scoreboard count": how many times it was drawn. "scoreboard parsed": all what was read
 * from the texts of the server, also of the snapshots.
 */
void scoreboard_debug_cmdPrint()
{
    std::string option = Cmd_Argc() > 1 ? Cmd_Argv(1) : "";
    if (option == "count") {
        Com_Printf("drawn %d times\n", scoreboard_draw_count);
    } else if (option == "parsed") {
        scoreboard_debug_printParsed(scoreboard_current);
        for (const scoreboardSnapshot_t& snapshot : scoreboard_snapshots) {
            Com_Printf("snapshot %d label %s received %d\n", snapshot.id, client_data_getPrintable(snapshot.label).c_str(), snapshot.received);
            if (snapshot.received)
                scoreboard_debug_printParsed(snapshot.data);
        }
    } else if (option == "tabs") {
        Com_Printf("snapshots %d drawn %d\n", (int)scoreboard_snapshots.size(), scoreboard_draw_snapshot);
        for (const scoreboardDrawnTab_t& tab : scoreboard_draw_tabs)
            Com_Printf("tab %d selected %d x %.1f y %.1f text %s\n", tab.snapshot, tab.selected, tab.x, tab.y, tab.text.c_str());
    } else {
        const scoreboardSnapshot_t* snapshot = option == "drawn" ? scoreboard_getSnapshot(scoreboard_draw_snapshot) : NULL;
        scoreboard_debug_printData(snapshot ? snapshot->data : scoreboard_current);
        scoreboard_debug_printDrawn();
    }
}

#endif
