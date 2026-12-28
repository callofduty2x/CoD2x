/*
 * Drawing of the scoreboard of the server (scoreboard.cpp), over the game and in a menu (ownerdraw_scoreboard.cpp).
 *
 * From the top:
 *   gametype and map, objective     only over the game, as in the original
 *   headings of the columns         in one or two lines, by the script
 *   teams with their players        rows of 12 units as in the original, or by the font sizes of the script
 *   progress of the match           a box for every round in the color of the team that won it, time-outs, score of the halves
 *   text of the script              markdown
 *   buttons of the maps             only in a menu when the server has saved scoreboards of the previous maps
 *   name and address of the server  only over the game
 *
 * Everything in a row is a column of the script, also the icons and the name. An icon can have its own color and size. The backgrounds of the
 * rows are of the script too, they are drawn one over another behind the columns.
 *
 * The teams are the ones of teams.h, this file does not know what they mean. The color of allies and axis is the one of the side
 * (g_TeamColor_Allies / Axis or the own one of the player) when the script has not set another one, so it fits the flag. The rounds in the
 * progress belong to the team, not to the side: after the teams change the sides, all its rounds have its new color.
 */

#include "scoreboard.h"

#include <math.h>
#include <string.h>

#include <algorithm>

#include "shared.h"
#include "cgame.h"
#include "client_data.h"
#include "ownerdraw_web_image.h"
#include "picture.h"
#include "scoreboard_internal.h"
#include "teams.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_player.h"


// Units of the 640x480 screen
#define SCOREBOARD_FRAME                9.0f    // from the edge of the background to the content
#define SCOREBOARD_FRAME_INNER          4.0f    // from the inner edge of the frame to the content, the separators are longer by this
#define SCOREBOARD_FRAME_ALPHA          0.1f    // of the frame and the separators, as in the original
#define SCOREBOARD_TOP                  22.0f   // background, as in the original
#define SCOREBOARD_BOTTOM               452.0f
#define SCOREBOARD_SERVER_TOP           432.0f  // separator above the name of the server
#define SCOREBOARD_MARGIN               4.0f    // from the edge of the content to its text, the columns have their own ones
#define SCOREBOARD_PROGRESS_HEIGHT      21.0f
#define SCOREBOARD_FOOTER_MAX           0.5f    // part of the height, the rest is always for the players (they can be scrolled, the text can not)
#define SCOREBOARD_TABS_HEIGHT          18.0f   // buttons of the maps with the separator above them
#define SCOREBOARD_SCROLLBAR_WIDTH      8.0f
#define SCOREBOARD_OBJECTIVE_LINES      8

// The same with the default font sizes, they grow with the font the script sets
#define SCOREBOARD_ROW_HEIGHT           12.0f
#define SCOREBOARD_ICON_SIZE            13.0f
#define SCOREBOARD_TEAM_TEXT            17.0f   // heading of a team without the space around it
#define SCOREBOARD_HEADINGS_LINE        11.0f   // the second line is lower by this
#define SCOREBOARD_FOOTER_MIN           10.0f   // a section that has less space is not shown

// ... they do not
#define SCOREBOARD_TEAM_TOP             7.0f    // space above and under the heading of a team
#define SCOREBOARD_TEAM_BOTTOM          4.0f
#define SCOREBOARD_HEADINGS_SPACE       6.0f    // above and under the headings of the columns together

enum scoreboardAlign_e { SCOREBOARD_LEFT, SCOREBOARD_CENTER, SCOREBOARD_RIGHT };

// A shown place with one or more columns (scoreboardColumn_t::cell)
struct scoreboardLayoutColumn_t {
    const scoreboardColumn_t* column;   // the one it belongs to, it says how the place looks also when only the others are shown
    std::vector<size_t> shown;      // numbers of the shown columns = of their values in the rows, a row has the first value there
    float x, w;
};

// The same for all rows of the list
struct scoreboardLayout_t {
    float x, w;                     // of the list
    std::vector<scoreboardLayoutColumn_t> columns;
    float rowRatio = 1.0f;          // height of the rows to the default one
    float headingsRatio = 1.0f;     // ... of the lines with the headings of the columns

    float rowHeight() const { return SCOREBOARD_ROW_HEIGHT * rowRatio; }
};

struct scoreboardFooterSection_t {
    markdownDoc_t doc;
    float height = 0.0f;            // with the separator above it, 0 = does not fit
};

// Text of the script
struct scoreboardFooterText_t {
    std::string localized;          // text the sections were made from
    std::vector<scoreboardFooterSection_t> sections;    // the ones of the script, also divided by horizontal lines in them ("---")
};
static scoreboardFooterText_t scoreboard_draw_footers[SCOREBOARD_TARGET_COUNT + 1];     // the last one is of a snapshot
static scoreboardFooterText_t* scoreboard_draw_footer = NULL;                           // the one that is being drawn

static const scoreboardData_t* scoreboard_draw_data = NULL;     // what is being drawn, set by scoreboard_draw

#if DEBUG
int scoreboard_draw_snapshot = 0;
std::vector<scoreboardDrawnTab_t> scoreboard_draw_tabs;
scoreboardDrawnHeights_t scoreboard_draw_heights;
std::vector<scoreboardDrawnColumn_t> scoreboard_draw_columns;
std::vector<scoreboardDrawnHeading_t> scoreboard_draw_headingTexts;
std::vector<scoreboardDrawnValue_t> scoreboard_draw_values;
std::vector<scoreboardDrawnBackground_t> scoreboard_draw_backgrounds;
int scoreboard_draw_count = 0;
#endif

static const float scoreboard_draw_white[3] = { 1.0f, 1.0f, 1.0f };
static const float scoreboard_draw_black[3] = { 0.0f, 0.0f, 0.0f };
static const float scoreboard_draw_dim[3] = { 0.66f, 0.66f, 0.63f };
static const float scoreboard_draw_dark[3] = { 0.08f, 0.08f, 0.06f };
static const float scoreboard_draw_noWinner[3] = { 0.25f, 0.25f, 0.24f };       // a draw, darker than the gray of the germans
static const float scoreboard_draw_footerText[3] = { 0.79f, 0.79f, 0.76f };
static const float scoreboard_draw_scriptRow[3] = { 0.81f, 0.78f, 0.76f };     // text of a row that is not a connected player


// ------------------------------------------------------------------------------------------------------------------------------ helpers

static void scoreboard_draw_pic(const scoreboardView_t* view, float x, float y, float w, float h, const float* rgb, float alpha, materialHandle_t* material)
{
    vec4_t color = { rgb[0], rgb[1], rgb[2], alpha * view->alpha };
    UI_DrawHandlePic(x, y, w, h, view->horzAlign, view->vertAlign, color, material);
}

static void scoreboard_draw_rect(const scoreboardView_t* view, float x, float y, float w, float h, const float* rgb, float alpha)
{
    scoreboard_draw_pic(view, x, y, w, h, rgb, alpha, shaderWhite);
}

/** Rectangle that fades out from its left edge to the right one. */
static void scoreboard_draw_gradient(const scoreboardView_t* view, float x, float y, float w, float h, const float* rgb, float alpha)
{
    vec4_t color = { rgb[0], rgb[1], rgb[2], alpha * view->alpha };
    picture_draw(picture_getGradient(), x, y, w, h, view->horzAlign, view->vertAlign, color);
}

/** White frame, its lines are inside of the rectangle. */
static void scoreboard_draw_frame(const scoreboardView_t* view, float x, float y, float w, float h, float line, float alpha)
{
    scoreboard_draw_rect(view, x, y, w, line, scoreboard_draw_white, alpha);
    scoreboard_draw_rect(view, x, y + h - line, w, line, scoreboard_draw_white, alpha);
    scoreboard_draw_rect(view, x, y + line, line, h - 2.0f * line, scoreboard_draw_white, alpha);
    scoreboard_draw_rect(view, x + w - line, y + line, line, h - 2.0f * line, scoreboard_draw_white, alpha);
}

/** Horizontal line between two parts of the scoreboard, as in the original: from edge to edge of the frame (a menu has none), in its color. */
static void scoreboard_draw_separator(const scoreboardView_t* view, float x, float y, float w)
{
    float longer = view->isMenu() ? 0.0f : SCOREBOARD_FRAME_INNER;
    scoreboard_draw_rect(view, x - longer, y, w + 2.0f * longer, 1.0f, scoreboard_draw_white, SCOREBOARD_FRAME_ALPHA);
}

/** Font size to the default one (SCOREBOARD_FONT_). */
static float scoreboard_draw_getRatio(float scale, int defaultSize)
{
    return scale * 1000.0f / (float)defaultSize;
}

/** Picture of the material with the name, nothing for "". */
static void scoreboard_draw_icon(const scoreboardView_t* view, const char* name, float x, float y, float size, const float* rgb)
{
    materialHandle_t* material = client_data_getMaterial(name);
    if (material)
        scoreboard_draw_pic(view, x, y, size, size, rgb, 1.0f, material);
}

/** Thickness of a line, at least one real pixel. */
static float scoreboard_draw_getLine(const scoreboardView_t* view, float thickness)
{
    screenRect_t unit = drawing_screenRect(0.0f, 0.0f, 1.0f, 1.0f, view->horzAlign, view->vertAlign);
    return std::max(thickness, unit.h > 0.0f ? 1.0f / unit.h : 0.0f);
}

/**
 * Draws the text in the middle of the height h under y. A text wider than maxWidth (0 = no limit) is as much smaller as it needs to fit.
 * Returns the width.
 */
static float scoreboard_draw_text(const scoreboardView_t* view, const char* text, float x, float y, float h, float scale, const float* rgb,
    scoreboardAlign_e align = SCOREBOARD_LEFT, float maxWidth = 0.0f)
{
    if (!text[0])
        return 0.0f;
    fontHandle_t* font = UI_GetFontHandle(0, scale);
    float width = (float)UI_TextWidth(text, 0, font, scale);
    // Usually once, again only when the smaller letters are not smaller by the same ratio
    for (int i = 0; i < 5 && maxWidth > 0.0f && width > maxWidth; i++) {
        scale *= maxWidth / width;
        font = UI_GetFontHandle(0, scale);
        width = (float)UI_TextWidth(text, 0, font, scale);
    }
    if (align == SCOREBOARD_CENTER)
        x -= width * 0.5f;
    else if (align == SCOREBOARD_RIGHT)
        x -= width;
    float baseline = y + h - (h - (float)UI_TextHeight(font, scale)) * 0.5f;
    vec4_t color = { rgb[0], rgb[1], rgb[2], view->alpha };
    UI_DrawText(text, 0x7fffffff, font, x, baseline, (horizontalAlign_e)view->horzAlign, (verticalAlign_e)view->vertAlign, scale, color,
        TEXT_STYLE_SHADOWED);
    return width;
}

/** True at the end of the map, the scoreboard is on the screen without TAB. */
bool scoreboard_draw_isIntermission()
{
    return cg.snap && cg.snap->ps.pm_type == PM_INTERMISSION;
}


// ------------------------------------------------------------------------------------------------------------------------------ teams

/** Places of the teams in the order "fixed": as they were defined, the two of the progress in the order of their numbers. */
static std::vector<int> scoreboard_draw_getFixedPlaces(const scoreboardData_t& data)
{
    std::vector<int> places(data.getTeams().size());
    for (size_t i = 0; i < places.size(); i++)
        places[i] = (int)i;
    int first = teams_find(data.getTeams(), data.progress.teams[1]), second = teams_find(data.getTeams(), data.progress.teams[2]);
    if (first >= 0 && second >= 0 && first > second)
        std::swap(places[first], places[second]);
    return places;
}

/**
 * Orders the teams by their field "order", the ones that have the same one by the rule of the scoreboard (scoreboardSetTeamOrder). In a snapshot it is
 * not known which team was the own one.
 */
static void scoreboard_draw_sortTeams(const scoreboardData_t& data, std::vector<int>* teams)
{
    static std::vector<std::string> last;       // names of the teams in the last order: with the same score the leading one stays first
    const std::vector<teamsTeam_t>& all = data.getTeams();
    const std::vector<int> fixed = scoreboard_draw_getFixedPlaces(data);
    const bool byScore = data.def.order != "fixed";
    const int own = data.def.order == "own" && !data.snapshot && !demo_isPlaying ? teams_getOfPlayer(cg.clientNum) : -1;

    std::vector<int> lastPlaces;
    for (const teamsTeam_t& team : all)
        lastPlaces.push_back((int)(std::find(last.begin(), last.end(), team.name) - last.begin()));

    std::sort(teams->begin(), teams->end(), [&](int a, int b) {
        const teamsTeam_t& teamA = all[a];
        const teamsTeam_t& teamB = all[b];
        if (teamA.order != teamB.order)
            return teamA.order < teamB.order;
        if (!byScore)
            return fixed[a] < fixed[b];
        if ((a == own) != (b == own))
            return a == own;
        if (teamA.hasScore != teamB.hasScore)
            return teamA.hasScore;
        if (teamA.hasScore && teamA.score != teamB.score)
            return teamA.score > teamB.score;
        if (teamA.hasScore && teamA.score != 0 && lastPlaces[a] != lastPlaces[b])
            return lastPlaces[a] < lastPlaces[b];
        return a < b;
    });

    if (data.snapshot)
        return;
    last.clear();
    for (int team : *teams)
        last.push_back(all[team].name);
}

/** Teams that have a heading, from the top. */
std::vector<int> scoreboard_draw_getTeams(const scoreboardData_t& data)
{
    const std::vector<teamsTeam_t>& all = data.getTeams();
    std::vector<bool> has(all.size());
    bool pair = false;          // allies or axis have a player, then both have the heading
    for (const scoreboardRow_t& row : data.rows) {
        int team = scoreboard_getRowTeam(data, row);
        if (team < 0)
            continue;
        has[team] = true;
        pair = pair || all[team].showEmpty == 'p';
    }

    std::vector<int> teams;
    for (size_t i = 0; i < all.size(); i++) {
        if (has[i] || all[i].showEmpty == 's' || (all[i].showEmpty == 'p' && pair))
            teams.push_back((int)i);
    }
    scoreboard_draw_sortTeams(data, &teams);
    return teams;
}


// ------------------------------------------------------------------------------------------------------------------------------ around the table

/** Objective of the player, its lines are divided by "\n" and by the width, only the first ones are drawn. Returns the y under it. */
static float scoreboard_draw_objective(const scoreboardView_t* view, float x, float y, float w)
{
    const float scale = 0.24f, lineHeight = 12.0f;
    const float textWidth = w - 2.0f * SCOREBOARD_MARGIN;
    fontHandle_t* font = UI_GetFontHandle(0, scale);
    std::string text = scoreboard_getObjective();
    int lines = 0;
    auto drawLine = [&](const std::string& line) {
        if (lines >= SCOREBOARD_OBJECTIVE_LINES)
            return;
        scoreboard_draw_text(view, line.c_str(), x + SCOREBOARD_MARGIN, y, lineHeight, scale, scoreboard_draw_white, SCOREBOARD_LEFT, textWidth);
        y += lineHeight;
        lines++;
    };

    for (const std::string& paragraph : data_format_split(text, '\n')) {
        std::string current;
        for (const std::string& word : data_format_split(paragraph, ' ')) {
            std::string longer = current.empty() ? word : current + " " + word;
            bool fits = (float)UI_TextWidth(longer.c_str(), 0, font, scale) <= textWidth;
            if (!current.empty() && !fits) {
                drawLine(current);
                current = word;
            } else {
                current = longer;
            }
        }
        drawLine(current);
    }
    return y;
}

/** Translated name of the map that is played now. */
static std::string scoreboard_draw_getMapName()
{
    std::string map = cgs.mapname;
    if (strncmp(map.c_str(), "maps/mp/", 8) == 0)
        map.erase(0, 8);
    size_t extension = map.rfind('.');
    if (extension != std::string::npos)
        map.erase(extension);
    return SEH_LocalizeTextMessage(UI_GetMapDisplayName(map.c_str()), "scoreboard map name", 0);
}

/** Background, title, objective and the line with the server, as in the original. Returns the top of the table. */
static float scoreboard_draw_background(const scoreboardView_t* view, float x, float w)
{
    const float left = x - SCOREBOARD_FRAME, width = w + 2.0f * SCOREBOARD_FRAME, height = SCOREBOARD_BOTTOM - SCOREBOARD_TOP;
    const float inset = 3.0f;
    scoreboard_draw_rect(view, left, SCOREBOARD_TOP, width, height, scoreboard_draw_black, 0.8f);
    scoreboard_draw_frame(view, left + inset, SCOREBOARD_TOP + inset, width - 2.0f * inset, height - 2.0f * inset, 2.0f, SCOREBOARD_FRAME_ALPHA);

    const float textLeft = x + SCOREBOARD_MARGIN, textRight = x + w - SCOREBOARD_MARGIN;

    // Gametype and map
    std::string gametype = SEH_LocalizeTextMessage(UI_GetGameTypeDisplayName(cgs.gametype), "scoreboard gametype display", 0);
    std::string map = scoreboard_draw_getMapName();

    const float titleY = 27.0f, titleHeight = 24.0f, titleScale = 0.41f;
    float mapWidth = scoreboard_draw_text(view, map.c_str(), textRight, titleY, titleHeight, titleScale, scoreboard_draw_white, SCOREBOARD_RIGHT, w * 0.45f);
    scoreboard_draw_text(view, gametype.c_str(), textLeft, titleY, titleHeight, titleScale, scoreboard_draw_white, SCOREBOARD_LEFT, w - mapWidth - 20.0f);
    float y = 51.0f;
    scoreboard_draw_separator(view, x, y, w);

    // Name and address of the server
    const float serverY = SCOREBOARD_SERVER_TOP + 1.0f, serverHeight = 14.0f, serverScale = 0.2f;
    scoreboard_draw_separator(view, x, SCOREBOARD_SERVER_TOP, w);
    std::string address = CL_GetServerIPAddress();
    if (address == "0.0.0.0:0")
        address = UI_SafeTranslateString("CGAME_LISTENSERVER");
    float addressWidth = scoreboard_draw_text(view, address.c_str(), textRight, serverY, serverHeight, serverScale, scoreboard_draw_white, SCOREBOARD_RIGHT);
    scoreboard_draw_text(view, cgs.szHostName, textLeft, serverY, serverHeight, serverScale, scoreboard_draw_white, SCOREBOARD_LEFT, w - addressWidth - 16.0f);

    if (cg.objectiveText[0] && !scoreboard_draw_isIntermission()) {
        y = scoreboard_draw_objective(view, x, y + 4.0f, w) + 3.0f;
        scoreboard_draw_separator(view, x, y, w);
    }
    return y;
}

/**
 * One row with the rounds of the match, the same for everybody: a box in the color of the team that won the round (gray = draw, only a frame =
 * not played yet, white frame = now), a time-out is the icon of the script (a thin bar without it) in the color of the team that called it.
 * Behind every half and overtime is its score. All icons are from the mod.
 */
static void scoreboard_draw_progress(const scoreboardView_t* view, float x, float y, float w)
{
    const scoreboardProgress_t& progress = scoreboard_draw_data->progress;
    std::vector<scoreboardSection_t> sections = progress.sections;
    if (sections.empty())
        return;
    size_t current = sections.size() - 1;
    if (current == 0) {         // both halves are always there
        scoreboardSection_t next;
        next.halfRounds = sections[0].halfRounds;
        sections.push_back(next);
    }

    x += SCOREBOARD_MARGIN;
    w -= 2.0f * SCOREBOARD_MARGIN;
    const float badge = 8.5f, badgeMargin = 0.6f, tickMargin = 3.0f, timeoutBar = 2.0f;
    const float slotMax = 13.0f;        // two halves of 12 rounds fill the original width

    // Width of a round: what is left without the scores, the time-outs and the ticks. The oldest overtimes are left out when it is too small.
    float slot, unused, scoreWidth, lastWidth;
    int hidden = 0;             // left out overtimes
    while (true) {
        bool many = sections.size() > 2;
        scoreWidth = many ? 25.0f : 34.0f;
        lastWidth = many ? 22.0f : 28.0f;
        float rest = w - scoreWidth * (float)(sections.size() - 1) - lastWidth;
        int slots = 0;
        for (const scoreboardSection_t& section : sections) {
            slots += section.slots();
            rest -= (float)section.timeouts.size() * (badge + 2.0f * badgeMargin);
            if (section.overtime)
                rest -= tickMargin;
        }
        slot = std::min(rest / (float)slots, slotMax);
        unused = std::max(rest - slot * (float)slots, 0.0f);
        if (slot >= 2.5f || sections.size() <= 3)
            break;
        if (sections[2].overtime)
            hidden++;
        sections.erase(sections.begin() + 2);
        current--;
    }
    slot = std::max(slot, 0.5f);
    x += unused * 0.5f;         // few rounds are in the center

    float teamColor[3][3];
    const std::vector<teamsTeam_t>& teams = scoreboard_draw_data->getTeams();
    for (int i = 0; i < 3; i++) {
        int team = teams_find(teams, progress.teams[i]);
        teams_getColor(team >= 0 ? teams[team] : teamsTeam_t(), teamColor[i]);
    }

    const float boxHeight = 10.0f, boxWidth = std::min(slot * 0.88f, 11.0f);
    const float centerY = y + 10.5f;
    const float boxY = centerY - boxHeight * 0.5f;
    const float frame = scoreboard_draw_getLine(view, 0.6f);
    bool showIcons = boxWidth >= 5.0f;
    bool finished = scoreboard_draw_isIntermission() || scoreboard_draw_data->snapshot;
    int overtime = hidden;

    for (size_t s = 0; s < sections.size(); s++) {
        const scoreboardSection_t& section = sections[s];
        int slots = section.slots();
        size_t timeout = 0;
        auto drawTimeouts = [&](int rounds) {
            for (; timeout < section.timeouts.size() && section.timeouts[timeout].rounds <= rounds; timeout++) {
                const scoreboardTimeout_t& event = section.timeouts[timeout];
                if (event.icon >= 0 && event.icon < (int)progress.icons.size())
                    scoreboard_draw_icon(view, progress.icons[event.icon].c_str(), x + badgeMargin, centerY - badge * 0.5f, badge, teamColor[event.team]);
                else
                    scoreboard_draw_rect(view, x + badgeMargin + (badge - timeoutBar) * 0.5f, boxY, timeoutBar, boxHeight, teamColor[event.team], 1.0f);
                x += badge + 2.0f * badgeMargin;
            }
        };

        for (int i = 0; i < slots; i++) {
            drawTimeouts(i);
            if (section.overtime && i > 0 && i == section.halfRounds) {     // half time of the overtime
                float tick = scoreboard_draw_getLine(view, 0.8f);
                scoreboard_draw_rect(view, x + (tickMargin - tick) * 0.5f, centerY - 5.5f, tick, 11.0f, scoreboard_draw_white, 0.69f);
                x += tickMargin;
            }

            float boxX = x + (slot - boxWidth) * 0.5f;
            if (i < (int)section.rounds.size()) {
                const scoreboardRound_t& round = section.rounds[i];
                scoreboard_draw_rect(view, boxX, boxY, boxWidth, boxHeight, round.team ? teamColor[round.team] : scoreboard_draw_noWinner, 1.0f);
                if (showIcons && round.icon >= 0 && round.icon < (int)progress.icons.size()) {
                    float size = std::min(boxWidth, boxHeight) * 0.92f;
                    scoreboard_draw_icon(view, progress.icons[round.icon].c_str(), boxX + (boxWidth - size) * 0.5f, centerY - size * 0.5f, size,
                        scoreboard_draw_dark);
                }
            } else {
                bool now = s == current && i == (int)section.rounds.size() && !finished;
                if (now)
                    scoreboard_draw_rect(view, boxX, boxY, boxWidth, boxHeight, scoreboard_draw_white, 0.25f);
                scoreboard_draw_frame(view, boxX, boxY, boxWidth, boxHeight, frame, now ? 1.0f : 0.22f);
            }
            x += slot;
        }
        drawTimeouts(slots);

        // Score of the section and its name under it
        float width = s + 1 == sections.size() ? lastWidth : scoreWidth;
        float center = x + width * 0.5f;
        scoreboard_draw_text(view, va("%d", section.score[1]), center - 2.0f, y + 1.0f, 11.0f, 0.22f, teamColor[1], SCOREBOARD_RIGHT);
        scoreboard_draw_text(view, ":", center, y + 1.0f, 11.0f, 0.22f, scoreboard_draw_white, SCOREBOARD_CENTER);
        scoreboard_draw_text(view, va("%d", section.score[2]), center + 2.0f, y + 1.0f, 11.0f, 0.22f, teamColor[2]);
        std::string name = section.overtime ? va("OT %d", ++overtime) : UI_SafeTranslateString(s == 0 ? "COD2X_SCOREBOARD_HALF1" : "COD2X_SCOREBOARD_HALF2");
        scoreboard_draw_text(view, name.c_str(), center, y + 12.0f, 7.0f, 0.135f, scoreboard_draw_footerText, SCOREBOARD_CENTER, width - 1.0f);
        x += width;
    }
}

static picture_t* scoreboard_draw_getImage(const std::string& url)
{
    return ownerdraw_web_image_get(url.c_str(), false);
}

/**
 * Divides the text of the script by its horizontal lines into sections. The lines are drawn as the other separators of the scoreboard, the
 * empty lines around them are left out.
 */
static void scoreboard_draw_parseFooter(const std::string& text, std::vector<scoreboardFooterSection_t>* sections)
{
    markdownDoc_t doc;
    markdown_parse(text.c_str(), &doc);

    scoreboardFooterSection_t section;
    auto endSection = [&]() {
        std::vector<markdownBlock_t>& blocks = section.doc.blocks;
        while (!blocks.empty() && blocks.back().type == MARKDOWN_BLOCK_SPACE)
            blocks.pop_back();
        if (!blocks.empty())
            sections->push_back(section);
        blocks.clear();
    };
    for (const markdownBlock_t& block : doc.blocks) {
        if (block.type == MARKDOWN_BLOCK_RULE)
            endSection();
        else if (block.type != MARKDOWN_BLOCK_SPACE || !section.doc.blocks.empty())
            section.doc.blocks.push_back(block);
    }
    endSection();
}

/** Measures the sections of the text of the script for this view, returns the height of all, 0 = no text. */
static float scoreboard_draw_measureFooter(const scoreboardView_t* view, float w, float maxHeight)
{
    scoreboardFooterText_t& shown = *scoreboard_draw_footer;
    std::string text;           // every section on its own, so one that is not closed (code, list) does not change the next one
    std::vector<std::string> texts;
    for (const scoreboardFooter_t& footer : scoreboard_draw_data->footers) {
        if (!footer.targets.has(view->target))
            continue;
        texts.push_back(scoreboard_localize(footer.text));
        text += texts.back() + '\x01';
    }
    if (text != shown.localized) {
        shown.localized = text;
        shown.sections.clear();
        for (const std::string& part : texts)
            scoreboard_draw_parseFooter(part, &shown.sections);
    }

    const float scale = scoreboard_draw_data->def.footerScale;
    const float minHeight = SCOREBOARD_FOOTER_MIN * scoreboard_draw_getRatio(scale, SCOREBOARD_FONT_FOOTER);
    vec4_t color = { 1.0f, 1.0f, 1.0f, 0.0f };
    float height = 0.0f;
    for (scoreboardFooterSection_t& section : shown.sections) {
        float textHeight = markdown_draw(&section.doc, 0.0f, 0.0f, w - 2.0f * SCOREBOARD_MARGIN, 0.0f, 0.0f, view->horzAlign, view->vertAlign,
            scale, color, TEXT_STYLE_SHADOWED, scoreboard_draw_getImage, NULL);
        section.height = std::min(ceilf(textHeight + 2.5f), maxHeight - height);    // one line is as high as the line with the server
        if (section.height < minHeight)
            section.height = 0.0f;
        height += section.height;
    }
    return height;
}

/** Text of the script under y, the links it has are added to the view. */
static void scoreboard_draw_footerSections(scoreboardView_t* view, float x, float y, float w)
{
    vec4_t color = { scoreboard_draw_footerText[0], scoreboard_draw_footerText[1], scoreboard_draw_footerText[2], view->alpha };
    for (const scoreboardFooterSection_t& section : scoreboard_draw_footer->sections) {
        if (section.height <= 0.0f)
            continue;
        scoreboard_draw_separator(view, x, y, w);

        markdownInput_t input = view->links;    // the cursor, the links are of this section only
        markdown_draw(&section.doc, x + SCOREBOARD_MARGIN, y + 3.0f, w - 2.0f * SCOREBOARD_MARGIN, section.height - 2.0f, 0.0f, view->horzAlign,
            view->vertAlign, scoreboard_draw_data->def.footerScale, color, TEXT_STYLE_SHADOWED, scoreboard_draw_getImage, view->isMenu() ? &input : NULL);
        if (view->isMenu()) {
            if (input.hovered >= 0)
                view->links.hovered = (int)view->links.links.size() + input.hovered;
            view->links.links.insert(view->links.links.end(), input.links.begin(), input.links.end());
        }
        y += section.height;
    }
}


// ------------------------------------------------------------------------------------------------------------------------------ table

/** True when nobody has a value there. The "-" of a value the viewer must not see is one too. */
static bool scoreboard_draw_isColumnEmpty(size_t index)
{
    const std::vector<scoreboardRow_t>& rows = scoreboard_draw_data->rows;
    return std::all_of(rows.begin(), rows.end(), [&](const scoreboardRow_t& row) { return row.values[index].text.empty(); });
}

/** Number of the column whose value the row has in the place: the first one with a value. The "-" of a hidden value only when there is no other one. */
static size_t scoreboard_draw_getValueIndex(const scoreboardLayoutColumn_t& column, const scoreboardRow_t& row)
{
    size_t found = column.shown[0];
    for (size_t index : column.shown) {
        const std::string& text = row.values[index].text;
        if (!text.empty() && text != "-")
            return index;
        if (row.values[found].text.empty())
            found = index;
    }
    return found;
}

/**
 * Places of the columns shown in the target. They have the width of the script, the ones without a width share the rest. Too wide columns are made narrower,
 * a quarter of the table is left for the ones without a width. The rows are as high as the largest font of their columns needs, the lines with
 * the headings are only made higher.
 */
static scoreboardLayout_t scoreboard_draw_makeLayout(scoreboardTarget_e target, float x, float w)
{
    scoreboardLayout_t layout;
    layout.x = x;
    layout.w = w;
    float fixed = 0.0f;
    int automatic = 0;
    float rowScale = 0.0f;
    const std::vector<scoreboardColumn_t>& columns = scoreboard_draw_data->def.columns;
    for (size_t i = 0; i < columns.size(); i++) {
        const scoreboardColumn_t& column = columns[i];
        if (column.cell >= 0)       // in the place of a column before it
            continue;
        std::vector<size_t> shown;
        for (size_t j = i; j < columns.size(); j++) {
            if ((j == i || columns[j].cell == (int)i) && columns[j].targets.has(target) && !(columns[j].autohide && scoreboard_draw_isColumnEmpty(j)))
                shown.push_back(j);
        }
        if (shown.empty())
            continue;
        layout.columns.push_back({ &column, shown, 0.0f, column.width });
        fixed += column.width;
        if (column.width <= 0.0f)
            automatic++;
        if (!column.icon)
            rowScale = std::max(rowScale, column.scale);
        if (!column.heading.empty())
            layout.headingsRatio = std::max(layout.headingsRatio, scoreboard_draw_getRatio(column.headingScale, SCOREBOARD_FONT_HEADINGS));
    }
    if (rowScale > 0.0f)            // not only icons
        layout.rowRatio = scoreboard_draw_getRatio(rowScale, SCOREBOARD_FONT_PLAYERS);

    float scale = fixed > 0.0f ? std::min(1.0f, w * (automatic ? 0.75f : 1.0f) / fixed) : 1.0f;
    for (scoreboardLayoutColumn_t& column : layout.columns) {
        column.x = x;
        column.w = column.w > 0.0f ? column.w * scale : (w - fixed * scale) / (float)automatic;
        x += column.w;
    }
    return layout;
}

/** Where the texts of the column are: returns the x for the align. */
static float scoreboard_draw_getColumnText(const scoreboardLayoutColumn_t& column, scoreboardAlign_e* align)
{
    if (column.column->align == 'r') {
        *align = SCOREBOARD_RIGHT;
        return column.x + column.w - column.column->margin;
    }
    if (column.column->align == 'l') {
        *align = SCOREBOARD_LEFT;
        return column.x + column.column->margin;
    }
    *align = SCOREBOARD_CENTER;
    return column.x + column.w * 0.5f;
}

#if DEBUG
/** The left edge of a text drawn at x with the align. */
static float scoreboard_draw_getLeft(float x, float width, scoreboardAlign_e align)
{
    return align == SCOREBOARD_LEFT ? x : align == SCOREBOARD_RIGHT ? x - width : x - width * 0.5f;
}
#endif

/** Height of the headings: no line, one or two. */
static float scoreboard_draw_getHeadingsHeight(const scoreboardLayout_t& layout)
{
    int lines = 0;
    for (const scoreboardLayoutColumn_t& column : layout.columns) {
        if (!column.column->heading.empty())
            lines = std::max(lines, 1 + column.column->headingRow);
    }
    return SCOREBOARD_HEADINGS_SPACE + SCOREBOARD_HEADINGS_LINE * layout.headingsRatio * (float)lines;
}

/** Headings of the columns, a line goes from them down to lineBottom (the first player). */
static void scoreboard_draw_headings(const scoreboardView_t* view, const scoreboardLayout_t& layout, float y, float lineBottom)
{
    const float line = scoreboard_draw_getLine(view, 0.75f);
    const float lineHeight = SCOREBOARD_HEADINGS_LINE * layout.headingsRatio;
    auto hasHeading = [&](size_t index, int row) {
        return index < layout.columns.size() && !layout.columns[index].column->heading.empty() && layout.columns[index].column->headingRow == row;
    };
    for (size_t i = 0; i < layout.columns.size(); i++) {
        const scoreboardColumn_t& column = *layout.columns[i].column;
        float headingY = y + 3.0f + lineHeight * (float)column.headingRow;
        scoreboardAlign_e align;
        float textX = scoreboard_draw_getColumnText(layout.columns[i], &align);

        // A heading can be wider than its column when the ones beside it are in the other line
        bool alone = !hasHeading(i - 1, column.headingRow) && !hasHeading(i + 1, column.headingRow);
        [[maybe_unused]] float width = scoreboard_draw_text(view, scoreboard_localize(column.heading).c_str(), textX, headingY, lineHeight - 1.0f,
            column.headingScale, scoreboard_draw_white, align, layout.columns[i].w * (alone ? 1.9f : 1.0f));
        #if DEBUG
        scoreboard_draw_headingTexts.push_back({ column.name, scoreboard_draw_getLeft(textX, width, align), width, column.line ? textX : -1.0f });
        #endif
        if (column.line) {
            float lineY = headingY + (column.heading.empty() ? 0.0f : lineHeight - 0.5f);
            scoreboard_draw_rect(view, textX - line * 0.5f, lineY, line, lineBottom - lineY, scoreboard_draw_white, 0.1f);
        }
    }
}

/** Icon of a column. A smaller one is in the middle of the place the whole one would have. */
static void scoreboard_draw_iconValue(const scoreboardView_t* view, const scoreboardLayout_t& layout, const scoreboardLayoutColumn_t& column,
    const scoreboardRow_t& row, float y)
{
    const size_t index = scoreboard_draw_getValueIndex(column, row);
    const scoreboardValue_t& value = row.values[index];
    if (value.text.empty())
        return;

    const float size = std::min(SCOREBOARD_ICON_SIZE * layout.rowRatio, column.w);
    float x = column.x + (column.w - size) * 0.5f;
    if (column.column->align == 'l')
        x = column.x + std::min(column.column->margin, column.w - size);
    else if (column.column->align == 'r')
        x = column.x + std::max(column.w - size - column.column->margin, 0.0f);
    y += (layout.rowHeight() - size) * 0.5f;

    vec4_t codeColor;
    const char* name = value.text.c_str() + text_getColorCode(value.text.c_str(), codeColor);
    const float space = size * (1.0f - value.size) * 0.5f;
    scoreboard_draw_icon(view, name, x + space, y + space, size * value.size, value.hasColor ? value.color : codeColor);
    #if DEBUG
    scoreboard_draw_values.push_back({ row.clientNum, scoreboard_draw_data->def.columns[index].name, size * value.size, column.w, size, x + space });
    #endif
}

/** The longest text the cell can have. A text aligned to the left can go on over the empty cells behind it. */
static float scoreboard_draw_getMaxWidth(const scoreboardLayout_t& layout, const scoreboardRow_t& row, size_t shownIndex)
{
    const scoreboardLayoutColumn_t& column = layout.columns[shownIndex];
    if (column.column->align == 'c')
        return column.w;
    float width = column.w;
    if (column.column->align == 'l') {
        for (size_t i = shownIndex + 1; i < layout.columns.size(); i++) {
            const scoreboardLayoutColumn_t& next = layout.columns[i];
            if (!row.values[scoreboard_draw_getValueIndex(next, row)].text.empty())
                break;
            width += next.w;
        }
    }
    return std::max(width - column.column->margin - 1.0f, 1.0f);
}

/** Backgrounds of the row in the order of the script, a later one is over the ones before it. */
static void scoreboard_draw_rowBackgrounds(const scoreboardView_t* view, const scoreboardRow_t& row, float x, float y, float w, float h)
{
    const std::vector<scoreboardBackground_t>& backgrounds = scoreboard_draw_data->def.backgrounds;
    for (size_t i = 0; i < backgrounds.size(); i++) {
        const scoreboardBackground_t& background = backgrounds[i];
        const scoreboardBackgroundValue_t& value = row.backgrounds[i];
        if (!value.shown || !background.targets.has(view->target))
            continue;
        const float alpha = value.getAlpha(background);
        if (background.style == 'f')
            scoreboard_draw_rect(view, x, y, w, h, value.color, alpha);
        else if (background.style == 'g')
            scoreboard_draw_gradient(view, x, y, w * background.length, h, value.color, alpha);
        else                        // of a newer server
            continue;
        #if DEBUG
        std::string style = background.style == 'f' ? "full" : va("gradient %.2f", background.length);
        scoreboard_draw_backgrounds.push_back({ row.clientNum, va("background %.100s %s alpha %.2f color %s", background.name.c_str(), style.c_str(), alpha,
            data_format_makeColor(value.color).c_str()) });
        #endif
    }
}

/** Row of a player, odd = with a darker background. */
static void scoreboard_draw_row(scoreboardView_t* view, const scoreboardLayout_t& layout, const scoreboardRow_t& row, float y, bool odd)
{
    const float x = layout.x, w = layout.w, h = layout.rowHeight();
    bool player = row.clientNum >= 0;

    if (odd)
        scoreboard_draw_rect(view, x, y, w, h, scoreboard_draw_black, 0.15f);
    scoreboard_draw_rowBackgrounds(view, row, x, y, w, h);
    if (player && row.clientNum == cg.clientNum) {      // over them, so the own row can always be recognized
        scoreboard_draw_rect(view, x, y, w, h, scoreboard_draw_white, 0.2f);
        #if DEBUG
        scoreboard_draw_backgrounds.push_back({ row.clientNum, "own row" });
        #endif
    }

    if (player) {
        scoreboardHit_t hit = { drawing_screenRect(x, y, w, h, view->horzAlign, view->vertAlign), row.clientNum };
        if (view->marked == row.clientNum || (view->hasCursor && view->marked < 0 && hit.rect.contains(view->cursorX, view->cursorY)))
            scoreboard_draw_rect(view, x, y, w, h, scoreboard_draw_white, 0.17f);
        view->hits.push_back(hit);
    }

    for (size_t i = 0; i < layout.columns.size(); i++) {
        const scoreboardLayoutColumn_t& column = layout.columns[i];
        if (column.column->icon) {
            scoreboard_draw_iconValue(view, layout, column, row, y);
            continue;
        }
        // With its color codes, the scoreboard is the only place that shows the ones of a name (text.cpp)
        const size_t index = scoreboard_draw_getValueIndex(column, row);
        std::string value = scoreboard_localize(row.values[index].text);
        if (value.empty())
            continue;
        const float* color = value == "-" ? scoreboard_draw_dim : row.isPlayer() ? scoreboard_draw_white : scoreboard_draw_scriptRow;
        scoreboardAlign_e align;
        float textX = scoreboard_draw_getColumnText(column, &align);
        const float scale = column.column->scale, maxWidth = scoreboard_draw_getMaxWidth(layout, row, i);
        [[maybe_unused]] float width = scoreboard_draw_text(view, value.c_str(), textX, y, h, scale, color, align, maxWidth);
        #if DEBUG
        float fullWidth = (float)UI_TextWidth(value.c_str(), 0, UI_GetFontHandle(0, scale), scale);
        scoreboard_draw_values.push_back({ row.clientNum, scoreboard_draw_data->def.columns[index].name, width, maxWidth, fullWidth,
            scoreboard_draw_getLeft(textX, width, align) });
        #endif
    }
}

/** Height of the heading of a team with the space around it. */
static float scoreboard_draw_getTeamHeight()
{
    return SCOREBOARD_TEAM_TOP + SCOREBOARD_TEAM_TEXT * scoreboard_draw_getRatio(scoreboard_draw_data->def.teamsScale, SCOREBOARD_FONT_TEAMS) + SCOREBOARD_TEAM_BOTTOM;
}

/** Heading of the team: round icon, name and score. */
static void scoreboard_draw_team(const scoreboardView_t* view, const scoreboardLayout_t& layout, const teamsTeam_t& team, int players, float y)
{
    const float scale = scoreboard_draw_data->def.teamsScale, ratio = scoreboard_draw_getRatio(scale, SCOREBOARD_FONT_TEAMS);
    const float top = y + SCOREBOARD_TEAM_TOP, height = SCOREBOARD_TEAM_TEXT * ratio;
    float color[3];
    teams_getColor(team, color);

    // The round icon starts where the title and the other texts do, its picture has an empty edge of 2 units (in the default size)
    const float edge = 2.0f * ratio, gap = 3.0f * ratio;
    float x = layout.x + SCOREBOARD_MARGIN;
    float w = layout.w - 2.0f * SCOREBOARD_MARGIN;
    std::string icon = teams_getIcon(team);
    if (!icon.empty()) {
        scoreboard_draw_icon(view, icon.c_str(), x - edge, top, height, scoreboard_draw_white);
        x += height - edge + gap;
        w -= height - edge + gap;
    }
    // Without the color codes, the name has the color of the team
    char name[256];
    strip_text_codes(teams_getHeading(team, players).c_str(), name, sizeof(name), text_usesCoD2xCodes());
    x += scoreboard_draw_text(view, name, x, top, height, scale, color, SCOREBOARD_LEFT, w - 40.0f * ratio);
    if (team.hasScore) {
        // Bold: the font has no bold letters, they are drawn twice
        std::string score = va("%d", team.score);
        const float scoreX = x + 10.0f * ratio, scoreScale = scale + 0.02f * ratio;
        scoreboard_draw_text(view, score.c_str(), scoreX, top, height, scoreScale, scoreboard_draw_white);
        scoreboard_draw_text(view, score.c_str(), scoreX + scoreboard_draw_getLine(view, 0.4f), top, height, scoreScale, scoreboard_draw_white);
    }
}

/** Scrollbar at the right side of the table (over the game with the pictures of the keys beside it, as in the original). */
static void scoreboard_draw_scrollbar(const scoreboardView_t* view, float x, float y, float h, int first, int shown, int count)
{
    scoreboard_draw_rect(view, x, y, SCOREBOARD_SCROLLBAR_WIDTH, h, scoreboard_draw_black, 0.5f);
    float thumbY = y + 1.0f + (h - 2.0f) * (float)first / (float)count;
    float thumbHeight = (h - 2.0f) * (float)shown / (float)count;
    scoreboard_draw_rect(view, x + 1.0f, thumbY, SCOREBOARD_SCROLLBAR_WIDTH - 2.0f, thumbHeight, scoreboard_draw_white, 0.4f);

    if (view->isMenu())
        return;
    float keyX = x + SCOREBOARD_SCROLLBAR_WIDTH + SCOREBOARD_FRAME - 1.0f;
    if (first > 0) {
        scoreboard_draw_icon(view, "hudscoreboardscroll_uparrow", keyX, y, 16.0f, scoreboard_draw_white);
        scoreboard_draw_icon(view, "hudscoreboardscroll_upkey", keyX, y + 18.0f, 16.0f, scoreboard_draw_white);
    }
    if (first + shown < count) {
        scoreboard_draw_icon(view, "hudscoreboardscroll_downarrow", keyX, y + h - 17.0f, 16.0f, scoreboard_draw_white);
        scoreboard_draw_icon(view, "hudscoreboardscroll_downkey", keyX, y + h - 35.0f, 16.0f, scoreboard_draw_white);
    }
}

/** Headings of the columns and the teams with their players between top and bottom, the players that do not fit are scrolled. */
static void scoreboard_draw_table(scoreboardView_t* view, float x, float top, float w, float bottom)
{
    // Items of the list: the headings of the teams and the rows
    struct item_t { int team; const scoreboardRow_t* row; int index; };
    std::vector<item_t> items;
    const scoreboardData_t& data = *scoreboard_draw_data;
    std::vector<int> players(data.getTeams().size());
    for (int team : scoreboard_draw_getTeams(data)) {
        items.push_back({ team, NULL, 0 });
        for (const scoreboardRow_t& row : data.rows) {
            if (scoreboard_getRowTeam(data, row) != team)
                continue;
            items.push_back({ team, &row, players[team]++ });
        }
    }

    // The items that fit from the first shown one
    const float headingsY = top;
    scoreboardLayout_t layout = scoreboard_draw_makeLayout(view->target, x, w);
    top += scoreboard_draw_getHeadingsHeight(layout);
    int count = (int)items.size();
    const float rowHeight = layout.rowHeight(), teamHeight = scoreboard_draw_getTeamHeight();
    auto itemHeight = [&](int i) { return items[i].row ? rowHeight : teamHeight; };
    float height = 0.0f;
    int lastFirst = count;          // the most scrolled list, its end is at the bottom
    while (lastFirst > 0 && height + itemHeight(lastFirst - 1) <= bottom - top)
        height += itemHeight(--lastFirst);
    if (lastFirst >= count)
        lastFirst = 0;
    view->scrollbar = lastFirst > 0;
    view->scroll = std::clamp(view->scroll, 0, lastFirst);

    if (view->scrollbar)
        layout = scoreboard_draw_makeLayout(view->target, x, w - SCOREBOARD_SCROLLBAR_WIDTH);
    #if DEBUG
    scoreboard_draw_heights = { top - headingsY, teamHeight, rowHeight, scoreboard_draw_heights.footer };
    for (const scoreboardLayoutColumn_t& column : layout.columns) {
        for (size_t index : column.shown) {
            const scoreboardColumn_t& shown = data.def.columns[index];
            scoreboard_draw_columns.push_back({ shown.name, column.x, column.w, shown.cell < 0 ? "" : column.column->name, column.column->margin });
        }
    }
    #endif

    // List
    float y = top;
    int i = view->scroll;
    for (; i < count && y + itemHeight(i) <= bottom + 0.01f; i++) {
        if (items[i].row)
            scoreboard_draw_row(view, layout, *items[i].row, y, items[i].index % 2 == 1);
        else
            scoreboard_draw_team(view, layout, data.getTeams()[items[i].team], players[items[i].team], y);
        y += itemHeight(i);
    }
    view->overflow = i < count;
    if (view->scrollbar)
        scoreboard_draw_scrollbar(view, x + w - SCOREBOARD_SCROLLBAR_WIDTH + 2.0f, top, bottom - top - 2.0f, view->scroll, i - view->scroll, count);

    bool teamFirst = count > 0 && !items[view->scroll].row;
    scoreboard_draw_headings(view, layout, headingsY, top + (teamFirst ? teamHeight - SCOREBOARD_TEAM_BOTTOM : 0.0f));
}

/** Buttons of the previous maps and of the one that is played now under the scoreboard in a menu. All are narrower when they do not fit. */
static void scoreboard_draw_mapTabs(scoreboardView_t* view, float x, float y, float w)
{
    struct tab_t { std::string text; int snapshot; float w; };
    const float scale = 0.2f, padding = 7.0f, gap = 3.0f, height = 13.0f;
    fontHandle_t* font = UI_GetFontHandle(0, scale);
    std::vector<tab_t> tabs;
    for (const scoreboardSnapshot_t& snapshot : scoreboard_snapshots)
        tabs.push_back({ scoreboard_localize(snapshot.label), snapshot.id, 0.0f });
    tabs.push_back({ scoreboard_draw_getMapName(), 0, 0.0f });

    float total = 0.0f;
    for (tab_t& tab : tabs) {
        tab.w = (float)UI_TextWidth(tab.text.c_str(), 0, font, scale) + 2.0f * padding;
        total += tab.w;
    }
    const float space = w - 2.0f * SCOREBOARD_MARGIN - gap * (float)(tabs.size() - 1);
    const float ratio = std::clamp(space / total, 0.0f, 1.0f);      // no space at all in a very narrow menu item

    scoreboard_draw_separator(view, x, y, w);
    x += SCOREBOARD_MARGIN;
    y += SCOREBOARD_TABS_HEIGHT - height;
    for (const tab_t& tab : tabs) {
        const float width = tab.w * ratio;
        screenRect_t rect = drawing_screenRect(x, y, width, height, view->horzAlign, view->vertAlign);
        bool selected = tab.snapshot == view->snapshot;
        bool hovered = view->hasCursor && view->marked < 0 && rect.contains(view->cursorX, view->cursorY);
        scoreboard_draw_rect(view, x, y, width, height, scoreboard_draw_white, selected ? 0.25f : hovered ? 0.17f : 0.06f);
        scoreboard_draw_text(view, tab.text.c_str(), x + width * 0.5f, y, height, scale, selected || hovered ? scoreboard_draw_white : scoreboard_draw_footerText,
            SCOREBOARD_CENTER, std::max(width - 2.0f * padding * ratio, 1.0f));
        view->tabs.push_back({ rect, tab.snapshot });
        #if DEBUG
        scoreboard_draw_tabs.push_back({ tab.text, x + width * 0.5f, y + height * 0.5f, tab.snapshot, selected });
        #endif
        x += width + gap;
    }
}

/** What the view shows: the scoreboard of now, or the wanted snapshot when its data are here (until then the last one). */
static const scoreboardData_t* scoreboard_draw_getData(scoreboardView_t* view)
{
    const scoreboardSnapshot_t* wanted = view->isMenu() ? scoreboard_getSnapshot(view->snapshot) : NULL;
    if (!wanted)                    // also when the script has removed it
        view->snapshot = view->shownSnapshot = 0;
    else if (wanted->received)
        view->shownSnapshot = wanted->id;
    const scoreboardSnapshot_t* shown = scoreboard_getSnapshot(view->shownSnapshot);
    if (!shown)
        view->shownSnapshot = 0;
    return shown ? &shown->data : &scoreboard_current;
}

/** Draws the scoreboard of the server. */
void scoreboard_draw(scoreboardView_t* view)
{
    const float x = view->x, w = view->w;
    float top = view->y, bottom = view->y + view->h;
    view->hits.clear();
    view->tabs.clear();
    scoreboard_draw_data = scoreboard_draw_getData(view);
    scoreboard_draw_footer = &scoreboard_draw_footers[scoreboard_draw_data->snapshot ? (int)SCOREBOARD_TARGET_COUNT : (int)view->target];
    #if DEBUG
    scoreboard_draw_columns.clear();
    scoreboard_draw_headingTexts.clear();
    scoreboard_draw_values.clear();
    scoreboard_draw_backgrounds.clear();
    scoreboard_draw_tabs.clear();
    scoreboard_draw_snapshot = view->shownSnapshot;
    scoreboard_draw_count++;
    #endif

    if (!view->isMenu()) {
        top = scoreboard_draw_background(view, x, w);
        bottom = SCOREBOARD_SERVER_TOP;
    } else if (!scoreboard_snapshots.empty()) {
        bottom -= SCOREBOARD_TABS_HEIGHT;
        scoreboard_draw_mapTabs(view, x, bottom, w);
    }

    // From the bottom: the text of the script and the progress of the match
    view->links.links.clear();
    view->links.hovered = -1;
    view->links.hasCursor = view->hasCursor && view->marked < 0;
    view->links.cursorX = view->cursorX;
    view->links.cursorY = view->cursorY;
    float footerHeight = scoreboard_draw_measureFooter(view, w, floorf((bottom - top) * SCOREBOARD_FOOTER_MAX));
    #if DEBUG
    scoreboard_draw_heights.footer = footerHeight;
    #endif
    if (footerHeight > 0.0f) {
        bottom -= footerHeight;
        scoreboard_draw_footerSections(view, x, bottom, w);
    }
    if (scoreboard_draw_data->progress.shown) {
        bottom -= SCOREBOARD_PROGRESS_HEIGHT;
        scoreboard_draw_separator(view, x, bottom, w);
        scoreboard_draw_progress(view, x, bottom + 0.5f, w);
    }

    scoreboard_draw_table(view, x, top, w, bottom);
}
