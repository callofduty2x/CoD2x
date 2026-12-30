/*
 * Markdown text in a menu: scrolled when it is higher than the menu item, with links opened in the web browser
 * (see markdown.cpp for the supported markdown). This module has two parts:
 *
 *   - The text itself (textMd_t, ownerdraw_text_md_*). Also used by the other menu items of CoD2x with a markdown text: the
 *     announcements panel of the main menu (ownerdraw_announcements.cpp) and the release notes
 *     (ownerdraw_release_notes.cpp).
 *
 *   - The menu item with a markdown text (ownerdraw 501, see ownerdraw.cpp), for the menus of CoD2x and of mods.
 *     No background, the menu draws its own.
 *
 * The menu item gives the position, size, padding, text scale and color. Links and pictures with a link are
 * clickable, they are opened in the web browser. They behave like the buttons of the menus: under the cursor
 * they pulse in the focusColor of the menu, the mouseEnter script of the item runs when the cursor moves onto
 * a link and the action script when it is clicked (the sounds). The item has to be a decoration, so the engine
 * does not run the scripts for the whole item.
 *
 * Scrolling: a text higher than the item is cut and gets a scrollbar on the right. The game scrolls only its
 * list boxes (Item_ListBox_HandleKey, an ownerdraw gets only the keys that change its value), so it is done
 * here, with the same controls: mouse wheel, Page Up / Page Down, Home / End while the cursor is over the item,
 * dragging of the thumb and a click above / under it (a page).
 *
 * Only the text of the menu that gets the keys (Menu_GetFocused) reacts to the mouse - not the text of the main
 * menu under an open dialog.
 *
 *
 * Menu item (ownerdraw 501)
 *
 * Static text, written in the menu. "\n" is a new line. A menu file can not have "//" in a string (it starts
 * a comment), so the slashes of a link are written as "\47\47":
 *
 *       itemDef {
 *           ownerdraw   501
 *           text        "# Rules\n- **No** cheating\n- Be nice, see [our web](https:\47\47example.com)"
 *           rect        20 20 300 200
 *           textalignx  8               // padding of the text
 *           textaligny  6
 *           textscale   .2
 *           forecolor   1 1 1 1
 *           visible     1
 *           decoration                  // so the mouseEnter / action scripts run only for the links (the sounds)
 *       }
 *
 * Text of a dvar, it can change while the menu is open. The item has "dvar" in place of "text":
 *
 *           dvar        "ui_my_text"
 *
 * The dvar is set by the script of a mod:    self setClientCvar("ui_my_text", "# Rules\n- **No** cheating");
 * or by the menu:                            onOpen { setdvar ui_my_text "# Rules\n- **No** cheating"; }
 *
 * A value "@REFERENCE" is a localized string, shown in the language of the game:
 *                                            mouseEnter { setdvar ui_my_text "@MY_DESCRIPTION"; }
 *
 * The text is short: the value of a dvar is at most 1023 characters long (the engine cuts it), about the same
 * goes for a string in a menu file. Pictures of the text are downloaded only from public hosts
 * (see ownerdraw_web_image.cpp).
 *
 * The engine draws the "text" of an ownerdraw item itself and the ownerdraw behind it; for this item it does not
 * (Item_Text_Paint in ownerdraw.cpp).
 */

#include "ownerdraw_text_md.h"

#include <map>
#include <math.h>
#include <windows.h>
#include <shellapi.h>

#include "shared.h"
#include "../shared/cod2_shared.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_math.h"
#include "ownerdraw_web_image.h"


// ======================================================================================================
// Markdown text
// ======================================================================================================

// Sizes in units of the 640x480 screen
#define TEXT_MD_SCROLLBAR_WIDTH    3.0f
#define TEXT_MD_SCROLLBAR_GAP      5.0f                // between the text and the scrollbar
#define TEXT_MD_SCROLLBAR_GRAB     3.0f                // the scrollbar takes the mouse this far around it
#define TEXT_MD_SCROLLBAR_MIN_THUMB 12.0f
#define TEXT_MD_WHEEL_LINES        3.0f                // lines of the text scrolled by one step of the mouse wheel
#define TEXT_MD_PAGE_FRACTION      0.9f                // of the visible height scrolled by Page Up / Page Down
#define TEXT_MD_SCROLL_SPEED       18.0f               // how fast the text moves to the scrolled position, 1 / seconds

static unsigned int ownerdraw_text_md_frameCount = 0;


/**
 * Sets the markdown text of the view. A new text starts from the top.
 */
void ownerdraw_text_md_setText(textMd_t* view, const std::string& text)
{
    if (text == view->text)
        return;

    view->text = text;
    markdown_parse(view->text.c_str(), &view->doc);

    // The links of the last drawn frame point into the old document
    view->input.links.clear();
    view->input.hovered = -1;
    view->hovered.clear();

    view->scroll = 0.0f;
    view->scrollTarget = 0.0f;
    view->maxScroll = 0.0f;
    view->contentHeight = -1.0f;
    view->dragging = false;
}

// Width of the text of a view of the width. The room of the scrollbar is always left empty, so the text is not
// wrapped again when the scrollbar appears.
static float ownerdraw_text_md_textWidth(float w, float paddingX)
{
    return w - paddingX * 2.0f - TEXT_MD_SCROLLBAR_WIDTH - TEXT_MD_SCROLLBAR_GAP;
}

// Picture of a text (markdown_getImage_t): of a text of CoD2x from the master server / of a text of a mod
static picture_t* ownerdraw_text_md_getTrustedImage(const std::string& url)
{
    return ownerdraw_web_image_get(url.c_str(), true);
}
static picture_t* ownerdraw_text_md_getImage(const std::string& url)
{
    return ownerdraw_web_image_get(url.c_str(), false);
}

/**
 * Height a view of the width of the menu item needs to show its whole text, with the padding: for an item that is
 * only as high as its text (the height of the item is not used). 0 for an empty text. A text that was not drawn
 * yet is measured (nothing is drawn); the height can change later, when a picture of the text is loaded.
 */
float ownerdraw_text_md_getHeight(textMd_t* view, const ownerDraw_t& draw)
{
    if (view->doc.blocks.empty())
        return 0.0f;

    // Drawn into a rectangle with no height: everything is cut, only the layout is done
    if (view->contentHeight < 0.0f)
        view->contentHeight = markdown_draw(&view->doc, 0.0f, 0.0f, ownerdraw_text_md_textWidth(draw.w, draw.paddingX), 0.0f, 0.0f,
            draw.horzAlign, draw.vertAlign, draw.scale, draw.color, draw.textStyle,
            view->trusted ? ownerdraw_text_md_getTrustedImage : ownerdraw_text_md_getImage, NULL);

    // Rounded up, so the text fits for sure and gets no scrollbar
    return ceilf(view->contentHeight) + 1.0f + draw.paddingY * 2.0f;
}

// True while the view is on the screen: it was drawn in this or the previous frame
static bool ownerdraw_text_md_isVisible(const textMd_t* view)
{
    return ownerdraw_text_md_frameCount - view->drawFrame <= 1;
}

// Color of a focused menu item: pulses between the focusColor of the menu and 80 % of it.
// The same as the engine does for the text of the item under the cursor (Item_TextColor in Quake 3, 0x0053f1e0).
static void ownerdraw_text_md_getFocusColor(itemDef_t* item, float* out)
{
    const float* focusColor = item->parent->focusColor;
    float fraction = 0.5f + 0.5f * sinf((float)(ui_displayContext->realTime / 75));

    for (int i = 0; i < 4; i++) {
        float lowLight = focusColor[i] * 0.8f;
        out[i] = focusColor[i] + fraction * (lowLight - focusColor[i]);
    }
}

/** Scrolls the text by the height (640x480 units, down when positive). False when there is nothing to scroll. */
bool ownerdraw_text_md_scroll(textMd_t* view, float delta)
{
    if (view->maxScroll <= 0.0f)
        return false;
    view->scrollTarget = fclamp(view->scrollTarget + delta, 0.0f, view->maxScroll);
    return true;
}

// Moves the drawn scroll position of the view for this frame
static void ownerdraw_text_md_updateScroll(textMd_t* view)
{
    int now = ui_displayContext->realTime;
    float seconds = (float)(now - view->lastTime) / 1000.0f;
    view->lastTime = now;

    // The thumb follows the cursor
    float travel = view->track.h - view->thumb.h;
    bool dragged = view->dragging && view->maxScroll > 0.0f && travel > 0.0f;
    if (dragged)
        view->scrollTarget = (view->input.cursorY - view->dragOffset - view->track.y) / travel * view->maxScroll;

    view->scrollTarget = fclamp(view->scrollTarget, 0.0f, view->maxScroll);

    // The text moves to the scrolled position in a few frames. At once with the thumb, and after a pause (the time
    // is not known then).
    float fraction = (dragged || seconds < 0.0f || seconds > 0.25f) ? 1.0f : seconds * TEXT_MD_SCROLL_SPEED;
    if (fraction > 1.0f)
        fraction = 1.0f;
    view->scroll += (view->scrollTarget - view->scroll) * fraction;
    if (fabsf(view->scrollTarget - view->scroll) < 0.25f)
        view->scroll = view->scrollTarget;
}

// Draws the scrollbar of the view (x, y = its top left corner, as high as the visible part of the text) and
// remembers where it is
static void ownerdraw_text_md_drawScrollbar(textMd_t* view, float x, float y, int horzAlign, int vertAlign, float alpha)
{
    view->track.w = 0.0f;

    float h = view->pageHeight;
    if (view->maxScroll <= 0.0f || h <= 0.0f)
        return;

    float thumbHeight = h * h / (h + view->maxScroll);
    if (thumbHeight < TEXT_MD_SCROLLBAR_MIN_THUMB)
        thumbHeight = TEXT_MD_SCROLLBAR_MIN_THUMB;
    if (thumbHeight > h)
        thumbHeight = h;
    float thumbY = y + (h - thumbHeight) * fclamp(view->scroll / view->maxScroll, 0.0f, 1.0f);

    float grab = TEXT_MD_SCROLLBAR_GRAB;
    view->track = drawing_screenRect(x - grab, y, TEXT_MD_SCROLLBAR_WIDTH + grab * 2.0f, h, horzAlign, vertAlign);
    view->thumb = drawing_screenRect(x - grab, thumbY, TEXT_MD_SCROLLBAR_WIDTH + grab * 2.0f, thumbHeight, horzAlign, vertAlign);

    // Brighter under the cursor and while it is dragged
    bool active = view->dragging || (view->input.hasCursor && view->track.contains(view->input.cursorX, view->input.cursorY));
    float trackColor[4] = { 1.0f, 1.0f, 1.0f, 0.08f * alpha };
    float thumbColor[4] = { 1.0f, 1.0f, 1.0f, (active ? 0.75f : 0.35f) * alpha };
    UI_DrawHandlePic(x, y, TEXT_MD_SCROLLBAR_WIDTH, h, horzAlign, vertAlign, trackColor, shaderWhite);
    UI_DrawHandlePic(x, thumbY, TEXT_MD_SCROLLBAR_WIDTH, thumbHeight, horzAlign, vertAlign, thumbColor, shaderWhite);
}

/**
 * Draws the text of the view into the rectangle of the menu item: a black background of the alpha over the whole
 * rectangle (0 = none), the text inside the padding, the scrollbar at its right edge. Nothing is drawn while the
 * text is empty.
 */
void ownerdraw_text_md_draw(textMd_t* view, const ownerDraw_t& draw, float backgroundAlpha)
{
    if (view->doc.blocks.empty())
        return;

    itemDef_t* item = draw.item;
    float x = draw.x, y = draw.y, w = draw.w, h = draw.h;
    float paddingX = draw.paddingX, paddingY = draw.paddingY;
    int horzAlign = draw.horzAlign, vertAlign = draw.vertAlign;
    float scale = draw.scale;
    const float* color = draw.color;

    if (backgroundAlpha > 0.0f) {
        float background[4] = { 0.0f, 0.0f, 0.0f, backgroundAlpha * color[3] };
        UI_DrawHandlePic(x, y, w, h, horzAlign, vertAlign, background, shaderWhite);
    }

    // It was not on the screen: no link was under the cursor, the mouse does not hold the thumb anymore
    if (!ownerdraw_text_md_isVisible(view)) {
        view->hovered.clear();
        view->dragging = false;
        view->lastTime = 0;
    }
    view->drawFrame = ownerdraw_text_md_frameCount;
    view->item = item;
    view->rect = drawing_screenRect(x, y, w, h, horzAlign, vertAlign);

    x += paddingX;
    y += paddingY;
    w -= paddingX * 2.0f;
    h -= paddingY * 2.0f;

    // The mouse is for the menu that gets the keys, not for a text that slides
    bool focused = item && item->parent && Menu_GetFocused(ui_displayContext) == item->parent && view->offsetX == 0.0f;
    view->input.hasCursor = focused;
    drawing_getMenuCursor(&view->input.cursorX, &view->input.cursorY);
    if (focused)
        ownerdraw_text_md_getFocusColor(item, view->input.focusColor);

    ownerdraw_text_md_updateScroll(view);

    float textWidth = ownerdraw_text_md_textWidth(draw.w, paddingX);
    float contentHeight = markdown_draw(&view->doc, x, y, textWidth, h, view->scroll, horzAlign, vertAlign, scale, color, draw.textStyle,
        view->trusted ? ownerdraw_text_md_getTrustedImage : ownerdraw_text_md_getImage, &view->input, view->offsetX);

    // The height of the text is known after it was drawn (the pictures get their size when they are loaded)
    view->pageHeight = h;
    view->contentHeight = contentHeight;
    view->maxScroll = contentHeight > h ? contentHeight - h : 0.0f;
    view->wheelStep = markdown_lineHeight(scale) * TEXT_MD_WHEEL_LINES;

    // Not while the view slides
    if (view->offsetX == 0.0f)
        ownerdraw_text_md_drawScrollbar(view, x + w - TEXT_MD_SCROLLBAR_WIDTH, y, horzAlign, vertAlign, color[3]);
    else
        view->track.w = 0.0f;

    // The cursor moved onto a link: run the mouseEnter script of the menu item, like the engine does for
    // the item that gets the focus (the script of the buttons plays the sound "mouse_over")
    static const std::string noLink;
    const std::string& hovered = view->input.hovered >= 0 ? *view->input.links[view->input.hovered].url : noLink;
    if (hovered != view->hovered) {
        view->hovered = hovered;
        if (!hovered.empty())
            Item_RunScript(ui_displayContext, item, item->mouseEnter);
    }
}

// True if the target of a link is the address of a game server, "1.2.3.4" or "1.2.3.4:28960". Nothing else is accepted:
// the address becomes a part of a console command.
static bool ownerdraw_text_md_isServerAddress(const char* url)
{
    unsigned int octets[4], port;
    int length = 0;

    if (strspn(url, "0123456789.:") != strlen(url))
        return false;
    if (sscanf(url, "%3u.%3u.%3u.%3u%n", &octets[0], &octets[1], &octets[2], &octets[3], &length) != 4)
        return false;
    for (unsigned int octet : octets) {
        if (octet > 255)
            return false;
    }

    // Port, the engine uses 28960 without it
    url += length;
    if (!url[0])
        return true;
    length = 0;
    return sscanf(url, ":%5u%n", &port, &length) == 1 && !url[length] && port > 0 && port <= 65535;
}

// Opens the web page in the web browser. Only web pages, the url is passed to the system.
void ownerdraw_text_md_openLink(const char* url)
{
    if (!ownerdraw_web_image_isWebUrl(url)) {
        Com_Printf("^3Link '%s' is not a http(s) url\n", url);
        return;
    }

    Com_Printf("Opening %s\n", url);
    ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
}

// Left mouse button was pressed over the view: takes the thumb of the scrollbar, scrolls by a page (click above or
// under the thumb) or opens the link under the cursor - a web page in the web browser, in the texts of CoD2x also a game
// server (the game connects to it). Returns true if the click was used.
static bool ownerdraw_text_md_click(textMd_t* view, float x, float y)
{
    if (view->track.w > 0.0f && view->track.contains(x, y)) {
        if (view->thumb.contains(x, y)) {
            view->dragging = true;
            view->dragOffset = y - view->thumb.y;
        } else {
            float page = view->pageHeight * TEXT_MD_PAGE_FRACTION;
            ownerdraw_text_md_scroll(view, y < view->thumb.y ? -page : page);
        }
        return true;
    }

    int index = markdown_linkAt(&view->input, x, y);
    if (index < 0)
        return false;
    const char* url = view->input.links[index].url->c_str();

    // Run the action script of the menu item, like a click on a button (plays the sound "mouse_click")
    Item_RunScript(ui_displayContext, view->item, view->item->action);

    // [text](1.2.3.4:28960)
    if (view->trusted && ownerdraw_text_md_isServerAddress(url)) {
        Com_Printf("Connecting to %s\n", url);
        Cbuf_AddText(("connect " + std::string(url) + "\n").c_str());
        return true;
    }

    ownerdraw_text_md_openLink(url);
    return true;
}

/**
 * Key of the menu that gets the keys, pressed (down) or released. Returns true if the view used it: it is in
 * that menu, on the screen and the cursor is over it.
 */
bool ownerdraw_text_md_handleKey(textMd_t* view, menuDef_t* menu, int key, int down)
{
    if (!down) {
        // The thumb is released wherever the cursor is
        if (key == K_MOUSE1)
            view->dragging = false;
        return false;
    }

    // The rectangles, the links and the menu item are the ones of the last drawn frame
    if (!ownerdraw_text_md_isVisible(view) || !view->item || view->item->parent != menu)
        return false;

    float x, y;
    drawing_getMenuCursor(&x, &y);
    if (!view->rect.contains(x, y))
        return false;

    switch (key) {
        case K_MOUSE1:      return ownerdraw_text_md_click(view, x, y);
        case K_MWHEELUP:    return ownerdraw_text_md_scroll(view, -view->wheelStep);
        case K_MWHEELDOWN:  return ownerdraw_text_md_scroll(view, view->wheelStep);
        case K_PGUP:        return ownerdraw_text_md_scroll(view, -view->pageHeight * TEXT_MD_PAGE_FRACTION);
        case K_PGDN:        return ownerdraw_text_md_scroll(view, view->pageHeight * TEXT_MD_PAGE_FRACTION);
        case K_HOME:        return ownerdraw_text_md_scroll(view, -view->maxScroll);
        case K_END:         return ownerdraw_text_md_scroll(view, view->maxScroll);
    }
    return false;
}


// ======================================================================================================
// Menu item with a markdown text (ownerdraw 501)
// ======================================================================================================

#define TEXT_MD_MAX_TEXTS   64      // texts of dvars kept at once (their scroll position)

static std::map<std::string, textMd_t, std::less<>> ownerdraw_text_md_all; // by the name of the dvar, a static text by its item


// Text written in a menu or in the value of a dvar: the two characters \n are a new line
static std::string ownerdraw_text_md_newLines(const char* text)
{
    std::string result = text;
    for (size_t i = 0; (i = result.find("\\n", i)) != std::string::npos; i++)
        result.replace(i, 2, "\n");
    return result;
}

/** Draws the markdown text of the menu item: the one of its dvar, or its own text. */
void ownerdraw_text_md_itemDraw(const ownerDraw_t& itemDraw)
{
    if (!itemDraw.item)
        return;
    ownerDraw_t draw = itemDraw;

    // With a text the engine gives the place behind the text and no padding
    const char* staticText = draw.item->text;
    if (staticText) {
        draw.x = draw.item->window.rect.x;
        draw.paddingX = draw.item->textalignx;
    }

    // The texts are kept by the name of the dvar, a static one by its item
    const char* dvarName = draw.item->dvar;
    if (dvarName && !dvarName[0])
        dvarName = NULL;
    if (!dvarName && !staticText)
        return;
    char itemName[32];
    snprintf(itemName, sizeof(itemName), "item %p", draw.item);
    const char* name = dvarName ? dvarName : itemName;

    auto it = ownerdraw_text_md_all.find(name);
    if (it == ownerdraw_text_md_all.end()) {
        // Texts that are not on the screen anymore make room
        if (ownerdraw_text_md_all.size() >= TEXT_MD_MAX_TEXTS) {
            for (auto i = ownerdraw_text_md_all.begin(); i != ownerdraw_text_md_all.end(); )
                i = !ownerdraw_text_md_isVisible(&i->second) ? ownerdraw_text_md_all.erase(i) : std::next(i);
        }
        it = ownerdraw_text_md_all.emplace(name, textMd_t()).first;
    }
    textMd_t* view = &it->second;

    // The value of the dvar can change any time (the same text is kept as it is). A value "@REFERENCE" is a localized
    // string: the description panel of the Options menu shows the string of the row under the cursor.
    const char* text = dvarName ? Dvar_GetValue_String_Safe(dvarName) : staticText;
    if (dvarName && text[0] == '@' && text[1])
        text = UI_SafeTranslateString(text + 1);
    ownerdraw_text_md_setText(view, ownerdraw_text_md_newLines(text));
    ownerdraw_text_md_draw(view, draw);
}

/** Key of the menu that gets the keys, pressed (down) or released. Returns true if one of the texts used it. */
bool ownerdraw_text_md_itemHandleKey(menuDef_t* menu, int key, int down)
{
    bool used = false;
    for (auto& entry : ownerdraw_text_md_all)
        used |= ownerdraw_text_md_handleKey(&entry.second, menu, key, down);
    return used;
}



/** Called every frame on frame start. */
void ownerdraw_text_md_frame()
{
    ownerdraw_text_md_frameCount++;
}
