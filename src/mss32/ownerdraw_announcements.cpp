/*
 * CoD2x panel of the main menu (ownerdraw 401, see ownerdraw.cpp): the announcements and events of CoD2x on a dark
 * background. The master server sends them in the response of the update check (arrays "announcements" and
 * "events" of POST /api/updater/check, see shared/updater_https.cpp), the updater gives them to
 * ownerdraw_announcements_setContent. An item has a title, dates, a picture, a markdown text and a link (see markdown.cpp for
 * the supported markdown). A link in the text can also be the address of a game server, [Play now](1.2.3.4:28960): a click
 * connects the game to it. The items are shown in the order they were sent in. An announcement sent without
 * "publishedAt" has no date. An event shows the time left behind its dates, in the language of the player:
 * "2026-12-28 19:00 (in 1 day)" before its start, then "2026-12-29 22:00 (ends in 3 hours)" till its end.
 *
 * The rect of the menu item has two parts with their own background:
 *   - the events at the bottom (ANNOUNCEMENTS_EVENTS_FRACTION of the height), one at a time. After a while the
 *     next one slides in; an event higher than its part is scrolled by the player. The marks under the text show which
 *     event it is and the time left, a click on a mark or the mouse wheel changes the event. It waits while the
 *     cursor is over it.
 *   - the announcements above, all in one scrolled text
 * A part is only as high as its content (the announcements grow down from the top of the rect, the events up from
 * its bottom) and is not drawn while it has none. The events take at most their fraction of the height, the
 * announcements at most the rest; a higher text is scrolled.
 */

#include "ownerdraw_announcements.h"

#include <math.h>

#include "shared.h"
#include "../shared/cod2_shared.h"
#include "drawing.h"
#include "ownerdraw_text_md.h"


#define ANNOUNCEMENTS_IMAGE_BOX         "64x40" // box the picture of an item of the panel is fitted into, in units of the 640x480 screen
#define ANNOUNCEMENTS_BACKGROUND_ALPHA  0.55f   // of the black background of the parts of the panel
#define ANNOUNCEMENTS_EVENTS_FRACTION   0.3f    // of the height of the panel taken by the events
#define ANNOUNCEMENTS_GAP               6.0f    // between the announcements and the events, in units of the 640x480 screen
#define ANNOUNCEMENTS_EVENT_TIME        7000    // ms an event is shown before the next one
#define ANNOUNCEMENTS_SLIDE_TIME        450     // ms the next event slides in
#define ANNOUNCEMENTS_MARK_WIDTH        12.0f   // mark of an event under the text, in units of the 640x480 screen
#define ANNOUNCEMENTS_MARK_HEIGHT       2.0f
#define ANNOUNCEMENTS_MARK_GAP          4.0f

static textMd_t ownerdraw_announcements_news;  // all announcements
static std::vector<textMd_t> ownerdraw_announcements_events; // every event has its own text
static std::vector<UpdaterContentItem> ownerdraw_announcements_eventItems; // the events as they were sent (without the files of their pictures)
static int64_t ownerdraw_announcements_eventsMinute = -1; // minute (of the UTC time) the time left of the events was written in

// The events part of the panel shows one event at a time
static struct {
    int current = 0;                        // shown event
    int previous = -1;                      // event that slides out, -1 = none
    int direction = 1;                      // 1 = the shown event came from the right, -1 = from the left
    int slideTime = 0;                      // time the slide started
    int shownTime = 0;                      // time the wait for the next event started
    int drawTime = 0;                       // time of the last drawn frame
    float progress = 0.0f;                  // 0 .. 1 of the wait, 1 while it is paused
    itemDef_t* item = NULL;                 // menu item it was drawn for
    screenRect_t rect;                      // the part
    std::vector<screenRect_t> marks;        // marks of the events, where they take the mouse
} ownerdraw_announcements_slider;



// ======================================================================================================
// Content
// ======================================================================================================

// Date of the master server (UTC) in the local time of the player
static std::string ownerdraw_announcements_date(const std::string& date, bool withTime)
{
    char text[64];
    return time_iso8601_to_local(date.c_str(), withTime, text, sizeof(text));
}

// Form of a count in the language of the player ("ONE", "TWO", "FEW" or "MANY", the end of the reference of its
// string), by the rule the language has in the string COD2X_TIME_PLURAL_RULE: "1 day", "2 days", in czech "1 den",
// "2 dny", "5 dní"
static const char* ownerdraw_announcements_pluralForm(int count)
{
    const char* rule = UI_SafeTranslateString("COD2X_TIME_PLURAL_RULE");
    int ones = count % 10;
    int tens = count % 100;
    bool few = ones >= 2 && ones <= 4 && (tens < 12 || tens > 14); // 2 - 4, 22 - 24, ... but not 12 - 14

    if (strcmp(rule, "czech") == 0)
        return count == 1 ? "ONE" : (count >= 2 && count <= 4) ? "FEW" : "MANY";
    if (strcmp(rule, "polish") == 0)
        return count == 1 ? "ONE" : few ? "FEW" : "MANY";
    if (strcmp(rule, "russian") == 0)
        return (ones == 1 && tens != 11) ? "ONE" : few ? "FEW" : "MANY";
    if (strcmp(rule, "slovenian") == 0)
        return tens == 1 ? "ONE" : tens == 2 ? "TWO" : (tens == 3 || tens == 4) ? "FEW" : "MANY";
    return count == 1 ? "ONE" : "MANY";
}

// Text with the first "&&1" replaced by the value
static std::string ownerdraw_announcements_fill(std::string text, const std::string& value)
{
    size_t at = text.find("&&1");
    if (at != std::string::npos)
        text.replace(at, 3, value);
    return text;
}

// Time left to a date in the language of the player: "in 45 minutes", "in 3 hours", "in 2 days" (whole units,
// at least one minute)
static std::string ownerdraw_announcements_timeLeft(int64_t seconds)
{
    // The largest unit that fits
    static const struct { const char* name; int seconds; } units[] = { { "DAYS", 86400 }, { "HOURS", 3600 }, { "MINUTES", 60 } };
    int unit = seconds >= 86400 ? 0 : seconds >= 3600 ? 1 : 2;
    int count = (int)(seconds / units[unit].seconds);
    if (count < 1)
        count = 1;

    std::string reference = std::string("COD2X_TIME_IN_") + units[unit].name + "_" + ownerdraw_announcements_pluralForm(count);
    return ownerdraw_announcements_fill(UI_SafeTranslateString(reference.c_str()), std::to_string(count));
}

// Dates of an event with the time left to the one that comes next: " (in 2 days)" behind its start, after the start
// " (ends in 3 hours)" behind its end. Nothing for an event that ended and for a date that can not be read.
static std::string ownerdraw_announcements_eventDates(const UpdaterContentItem& item, bool withTimeLeft)
{
    std::string start = ownerdraw_announcements_date(item.startsAt, true);
    std::string end = ownerdraw_announcements_date(item.endsAt, true);

    if (withTimeLeft) {
        int64_t now = (int64_t)(time_utc_ms() / 1000);
        int64_t startsAt, endsAt;
        if (time_iso8601_to_seconds(item.startsAt.c_str(), &startsAt) && startsAt > now) {
            start += " (" + ownerdraw_announcements_timeLeft(startsAt - now) + ")";
        } else if (time_iso8601_to_seconds(item.endsAt.c_str(), &endsAt) && endsAt > now) {
            end += " (" + ownerdraw_announcements_fill(UI_SafeTranslateString("COD2X_EVENT_ENDS"), ownerdraw_announcements_timeLeft(endsAt - now)) + ")";
        }
    }

    return start + (!start.empty() && !end.empty() ? " - " : "") + end;
}

// Markdown of an item: its picture at the left side and next to it the title, dates, text and link. An event can have
// the time left behind its dates (withTimeLeft), such a text is good only for the minute it was made in.
static std::string ownerdraw_announcements_itemText(const UpdaterContentItem& item, bool event, bool withTimeLeft)
{
    std::string text;
    std::string title = markdown_oneLine(item.title);
    std::string url = markdown_url(item.url);
    std::string imageUrl = markdown_url(item.imageUrl);

    // The picture opens the link of the item
    if (!imageUrl.empty()) {
        std::string image = "![" + title + "](" + imageUrl + " =" ANNOUNCEMENTS_IMAGE_BOX " left)";
        text += (url.empty() ? image : "[" + image + "](" + url + ")") + "\n";
    }

    if (!title.empty())
        text += "#### " + title + "\n";

    // When an event takes place, the day an announcement was published (its end only hides it)
    if (event && (!item.startsAt.empty() || !item.endsAt.empty())) {
        text += "*" + ownerdraw_announcements_eventDates(item, withTimeLeft) + "*\n";
    } else if (!event && !item.publishedAt.empty()) {
        text += "*" + ownerdraw_announcements_date(item.publishedAt, false) + "*\n";
    }
    text += "\n";

    if (!item.body.empty())
        text += item.body + "\n\n";

    if (!url.empty())
        text += "[Read more](" + url + ")\n\n";

    // No empty line at the end, a part of the panel is as high as its text
    text.erase(text.find_last_not_of(" \t\r\n") + 1);
    return text;
}

// Writes the texts of the events with the time left as it is now, once a minute. An event keeps its scroll position.
static void ownerdraw_announcements_updateTimeLeft()
{
    int64_t minute = (int64_t)(time_utc_ms() / 60000);
    if (minute == ownerdraw_announcements_eventsMinute)
        return;
    ownerdraw_announcements_eventsMinute = minute;

    for (size_t i = 0; i < ownerdraw_announcements_events.size(); i++) {
        textMd_t* view = &ownerdraw_announcements_events[i];
        std::string text = ownerdraw_announcements_itemText(ownerdraw_announcements_eventItems[i], true, true);
        if (text == view->text)
            continue;

        float scroll = view->scroll, scrollTarget = view->scrollTarget;
        ownerdraw_text_md_setText(view, text);
        view->scroll = scroll;
        view->scrollTarget = scrollTarget;
    }
}

/**
 * Sets the content of the panel of the main menu: the events and announcements the master server sent with the
 * update check. Called by the updater on the main thread, after every finished check.
 */
void ownerdraw_announcements_setContent(const std::vector<UpdaterContentItem>& events, const std::vector<UpdaterContentItem>& announcements)
{
    // One text with a line between the announcements (it also ends the picture of the one before)
    std::string text;
    for (const UpdaterContentItem& item : announcements) {
        if (!text.empty())
            text += "\n\n---\n";
        text += ownerdraw_announcements_itemText(item, false, false);
    }
    ownerdraw_announcements_news.trusted = true;
    ownerdraw_text_md_setText(&ownerdraw_announcements_news, text);

    // The same events stay as they are (the shown one, its scroll position); the time left is not a change of them
    const std::vector<UpdaterContentItem>& shown = ownerdraw_announcements_eventItems;
    bool same = events.size() == shown.size();
    for (size_t i = 0; same && i < events.size(); i++)
        same = ownerdraw_announcements_itemText(events[i], true, false) == ownerdraw_announcements_itemText(shown[i], true, false);
    if (same)
        return;

    ownerdraw_announcements_eventItems = events;
    for (UpdaterContentItem& item : ownerdraw_announcements_eventItems)
        item.imageData.clear();

    ownerdraw_announcements_events.clear();
    ownerdraw_announcements_events.resize(events.size());
    for (textMd_t& view : ownerdraw_announcements_events)
        view.trusted = true;
    ownerdraw_announcements_eventsMinute = -1;
    ownerdraw_announcements_updateTimeLeft();

    ownerdraw_announcements_slider.current = 0;
    ownerdraw_announcements_slider.previous = -1;
    ownerdraw_announcements_slider.drawTime = 0;
    ownerdraw_announcements_slider.marks.clear();
}



// ======================================================================================================
// Events
// ======================================================================================================

// Shows the event, it slides in from the right (direction 1) or from the left (-1)
static void ownerdraw_announcements_showEvent(int index, int direction)
{
    auto& slider = ownerdraw_announcements_slider;
    int count = (int)ownerdraw_announcements_events.size();
    if (count == 0)
        return;
    index = ((index % count) + count) % count;
    if (index == slider.current)
        return;

    ownerdraw_announcements_events[slider.current].dragging = false;
    slider.previous = slider.current;
    slider.current = index;
    slider.direction = direction;
    slider.slideTime = slider.shownTime = ui_displayContext->realTime;

    // From its start
    ownerdraw_announcements_events[index].scroll = ownerdraw_announcements_events[index].scrollTarget = 0.0f;
}

// Draws the events part of the panel: the shown event, the one that slides out and the marks of the events
static void ownerdraw_announcements_drawEvents(const ownerDraw_t& draw)
{
    auto& slider = ownerdraw_announcements_slider;
    int count = (int)ownerdraw_announcements_events.size();
    int now = ui_displayContext->realTime;
    const float* color = draw.color;

    // It was not on the screen: the wait starts again
    if (now - slider.drawTime < 0 || now - slider.drawTime > 500) {
        slider.previous = -1;
        slider.shownTime = now;
    }
    slider.drawTime = now;
    slider.item = draw.item;
    slider.rect = drawing_screenRect(draw.x, draw.y, draw.w, draw.h, draw.horzAlign, draw.vertAlign);

    float background[4] = { 0.0f, 0.0f, 0.0f, ANNOUNCEMENTS_BACKGROUND_ALPHA * color[3] };
    UI_DrawHandlePic(draw.x, draw.y, draw.w, draw.h, draw.horzAlign, draw.vertAlign, background, shaderWhite);

    // The slide: fast at the start, slow at the end
    float slide = 1.0f;
    if (slider.previous >= 0) {
        float fraction = (float)(now - slider.slideTime) / (float)ANNOUNCEMENTS_SLIDE_TIME;
        if (fraction >= 0.0f && fraction < 1.0f)
            slide = 1.0f - (1.0f - fraction) * (1.0f - fraction) * (1.0f - fraction);
        else
            slider.previous = -1;
    }

    // The texts move by the width of the part, with a gap between them
    float distance = (draw.w - draw.paddingX) * (float)slider.direction;
    textMd_t* view = &ownerdraw_announcements_events[slider.current];
    if (slider.previous >= 0) {
        textMd_t* previous = &ownerdraw_announcements_events[slider.previous];
        previous->offsetX = -distance * slide;
        ownerdraw_text_md_draw(previous, draw);
    }
    view->offsetX = slider.previous >= 0 ? distance * (1.0f - slide) : 0.0f;
    ownerdraw_text_md_draw(view, draw);

    // It waits while the cursor is over the part, or holds the scrollbar
    bool paused = view->dragging || (view->input.hasCursor && slider.rect.contains(view->input.cursorX, view->input.cursorY));
    if (paused || count < 2)
        slider.shownTime = now;
    else if (slider.previous < 0 && now - slider.shownTime >= ANNOUNCEMENTS_EVENT_TIME)
        ownerdraw_announcements_showEvent(slider.current + 1, 1);
    slider.progress = paused ? 1.0f : (float)(now - slider.shownTime) / (float)ANNOUNCEMENTS_EVENT_TIME;

    // Marks of the events in the padding under the text, centered: the one of the shown event fills with the time
    slider.marks.clear();
    if (count < 2)
        return;
    float marksWidth = (float)count * ANNOUNCEMENTS_MARK_WIDTH + (float)(count - 1) * ANNOUNCEMENTS_MARK_GAP;
    float markX = draw.x + (draw.w - marksWidth) * 0.5f;
    float markY = draw.y + draw.h - (draw.paddingY + ANNOUNCEMENTS_MARK_HEIGHT) * 0.5f;
    for (int i = 0; i < count; i++) {
        screenRect_t mark = drawing_screenRect(markX - ANNOUNCEMENTS_MARK_GAP * 0.5f, draw.y + draw.h - draw.paddingY,
            ANNOUNCEMENTS_MARK_WIDTH + ANNOUNCEMENTS_MARK_GAP, draw.paddingY, draw.horzAlign, draw.vertAlign);
        bool hovered = view->input.hasCursor && mark.contains(view->input.cursorX, view->input.cursorY);
        slider.marks.push_back(mark);

        float markColor[4] = { color[0], color[1], color[2], (hovered ? 0.6f : 0.25f) * color[3] };
        UI_DrawHandlePic(markX, markY, ANNOUNCEMENTS_MARK_WIDTH, ANNOUNCEMENTS_MARK_HEIGHT, draw.horzAlign, draw.vertAlign, markColor, shaderWhite);
        if (i == slider.current) {
            float fillColor[4] = { color[0], color[1], color[2], 0.9f * color[3] };
            UI_DrawHandlePic(markX, markY, ANNOUNCEMENTS_MARK_WIDTH * slider.progress, ANNOUNCEMENTS_MARK_HEIGHT, draw.horzAlign, draw.vertAlign, fillColor, shaderWhite);
        }
        markX += ANNOUNCEMENTS_MARK_WIDTH + ANNOUNCEMENTS_MARK_GAP;
    }
}

// Key of the menu that gets the keys, for the events part. Returns true if it was used.
static bool ownerdraw_announcements_handleEventsKey(menuDef_t* menu, int key, int down)
{
    auto& slider = ownerdraw_announcements_slider;

    // A released mouse button is for every text (a held scrollbar)
    if (!down) {
        for (textMd_t& view : ownerdraw_announcements_events)
            ownerdraw_text_md_handleKey(&view, menu, key, down);
        return false;
    }

    int sinceDraw = ui_displayContext->realTime - slider.drawTime;
    if (ownerdraw_announcements_events.empty() || sinceDraw < 0 || sinceDraw > 500 || !slider.item || slider.item->parent != menu)
        return false;

    float x, y;
    drawing_getMenuCursor(&x, &y);
    if (!slider.rect.contains(x, y))
        return false;

    textMd_t* view = &ownerdraw_announcements_events[slider.current];

    // Click on the mark of an event
    if (key == K_MOUSE1) {
        for (size_t i = 0; i < slider.marks.size(); i++) {
            if (slider.marks[i].contains(x, y)) {
                Item_RunScript(ui_displayContext, slider.item, slider.item->action);
                ownerdraw_announcements_showEvent((int)i, (int)i > slider.current ? 1 : -1);
                return true;
            }
        }
    }

    // The mouse wheel changes the event when its text can not be scrolled further
    if (ownerdraw_announcements_events.size() > 1) {
        if (key == K_MWHEELDOWN && view->scrollTarget >= view->maxScroll - 0.5f) {
            ownerdraw_announcements_showEvent(slider.current + 1, 1);
            return true;
        }
        if (key == K_MWHEELUP && view->scrollTarget <= 0.5f) {
            ownerdraw_announcements_showEvent(slider.current - 1, -1);
            return true;
        }
    }

    return ownerdraw_text_md_handleKey(view, menu, key, down);
}



// ======================================================================================================
// Panel
// ======================================================================================================

/** Draws the panel into the rect of the menu item: the events in the bottom part, the announcements at the top. */
void ownerdraw_announcements_draw(const ownerDraw_t& draw)
{
    ownerdraw_announcements_updateTimeLeft();

    // A part is only as high as its text: the events (all as high as the highest one, so the part does not change
    // with the shown event) up to their fraction of the panel, the announcements up to the rest
    float eventsHeight = 0.0f;
    for (textMd_t& view : ownerdraw_announcements_events)
        eventsHeight = fmaxf(eventsHeight, ownerdraw_text_md_getHeight(&view, draw));
    eventsHeight = fminf(eventsHeight, floorf(draw.h * ANNOUNCEMENTS_EVENTS_FRACTION));

    ownerDraw_t announcements = draw;
    announcements.h = fminf(ownerdraw_text_md_getHeight(&ownerdraw_announcements_news, draw), ownerdraw_announcements_events.empty() ? draw.h : draw.h - eventsHeight - ANNOUNCEMENTS_GAP);
    ownerdraw_text_md_draw(&ownerdraw_announcements_news, announcements, ANNOUNCEMENTS_BACKGROUND_ALPHA);

    if (!ownerdraw_announcements_events.empty()) {
        ownerDraw_t events = draw;
        events.y = draw.y + draw.h - eventsHeight;
        events.h = eventsHeight;
        ownerdraw_announcements_drawEvents(events);
    }
}

/** Key of the menu that gets the keys, pressed (down) or released. Returns true if the panel used it. */
bool ownerdraw_announcements_handleKey(menuDef_t* menu, int key, int down)
{
    bool used = ownerdraw_announcements_handleEventsKey(menu, key, down);
    used |= ownerdraw_text_md_handleKey(&ownerdraw_announcements_news, menu, key, down);
    return used;
}
