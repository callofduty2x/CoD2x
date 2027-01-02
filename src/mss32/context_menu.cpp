/*
 * Context menus defined by the scripts of the server (contextMenuAddItem, ...): the client side. The server side is in
 * shared/gsc_context_menu.cpp, the format of the data in shared/context_menu_format.h.
 *
 * A module opens a menu for something the player clicked (context_menu_open), now the scoreboard for a player (ownerdraw_scoreboard.cpp). This
 * file knows only the number of the target, what it needs about it asks the owner of the menu (contextMenuOwner_t).
 * A module can also open a menu of its own items (context_menu_openLocal, the edit fields in editfield.cpp): a clicked item calls
 * the module, nothing is sent to the server.
 *
 * The menu is drawn over all menus of the game, right before the cursor (window_drawMenuCursor), and gets the keys and the mouse before them.
 * It is made again in every frame, so changed states of the items and values in the texts are seen at once. It closes when an item was
 * clicked, by a click elsewhere or ESC, when the target is not there any more, when it has no visible item and when the scripts defined
 * the menus in another way (after a restart with the same definition it stays open).
 */

#include "context_menu.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include "shared.h"
#include "client_data.h"
#include "drawing.h"
#include "language.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/context_menu_format.h"
#include "../shared/data_format.h"
#include "../shared/gsc_context_menu.h"


// Units of the 640x480 screen
#define CONTEXT_MENU_ROW_HEIGHT         15.0f
#define CONTEXT_MENU_LINE_HEIGHT        11.0f       // the next line of a long text
#define CONTEXT_MENU_SEPARATOR_HEIGHT   5.0f
#define CONTEXT_MENU_PADDING            6.0f
#define CONTEXT_MENU_ICON               11.0f
#define CONTEXT_MENU_ICON_GAP           4.0f
#define CONTEXT_MENU_ARROW              10.0f       // place for the arrow of a submenu
#define CONTEXT_MENU_WIDTH_MIN          92.0f
#define CONTEXT_MENU_WIDTH_MAX          180.0f
#define CONTEXT_MENU_SCALE              0.24f       // of the text

#define CONTEXT_MENU_VISIBLE_TIME       250         // ms since the last draw the menu takes the keys
#define CONTEXT_MENU_SUBMENU_TIME       350         // ms an open submenu waits for the mouse that goes to it over other items

// Record of SERVER_DATA_CONTEXT_MENU_DEF
struct contextMenuItem_t {
    std::string menu;
    std::string path;               // "kick", "admin/kick", as it is in the response
    std::string parent;             // "admin", "" = in the menu itself
    std::string text;               // not localized yet
    std::string icon;
    char who = 'a';
    char state = 'e';
    bool separator = false;
};

// State of an item sent for this player
struct contextMenuState_t {
    int item;
    char state;
    int target;                     // -1 = for all targets
};

// A visible item
struct contextMenuRow_t {
    const contextMenuItem_t* item;
    char state;
    bool submenu;
    std::vector<std::string> lines;
    float y, h;
};

// The menu or its open submenu
struct contextMenuPanel_t {
    std::vector<contextMenuRow_t> rows;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool icons = false;             // the texts are behind the icons
};

static std::vector<contextMenuItem_t> context_menu_items;       // of all menus
static std::vector<contextMenuState_t> context_menu_states;

static struct {
    const contextMenuOwner_t* owner = NULL;     // NULL = not open
    std::string menu;
    int target = -1;
    std::string responseTarget;
    itemDef_t* item = NULL;
    float x = 0.0f, y = 0.0f;       // clicked point
    int drawTime = 0;               // realTime of the display context

    std::string submenu;            // path of the item with the open submenu, "" = none
    float submenuX = 0.0f, submenuY = 0.0f;     // the last place of the cursor over that item
    int submenuTime = 0;

    contextMenuPanel_t panels[2];   // the drawn menu and its submenu

    // A menu of the game itself (context_menu_openLocal): its items, a clicked one calls onClick
    std::vector<contextMenuItem_t> localItems;
    void (*onClick)(const std::string& path) = NULL;
} context_menu;

#define CONTEXT_MENU_LOCAL "local"      // menu of the local items


// ------------------------------------------------------------------------------------------------------------------------------ items

static char context_menu_getState(size_t index, int target)
{
    char state = context_menu_items[index].state;
    bool forTarget = false;
    for (const contextMenuState_t& other : context_menu_states) {
        if (other.item != (int)index || (other.target >= 0 && other.target != target))
            continue;
        if (other.target < 0 && forTarget)
            continue;
        state = other.state;
        forTarget = other.target >= 0;
    }
    return state;
}

/** True when the item is in the submenu of the item parent, "" = in the menu itself. The letter case does not matter, as on the server. */
static bool context_menu_isIn(const contextMenuItem_t& item, const std::string& menu, const std::string& parent)
{
    return item.menu == menu && Q_stricmp(item.parent.c_str(), parent.c_str()) == 0;
}

/** Visible items of the menu, or of the submenu of the item parent. The separators are only between two items. */
static std::vector<contextMenuRow_t> context_menu_getRows(const contextMenuOwner_t* owner, const std::string& menu, const std::string& parent, int target)
{
    std::vector<contextMenuRow_t> rows;
    const bool local = context_menu.onClick != NULL;
    const std::vector<contextMenuItem_t>& items = local ? context_menu.localItems : context_menu_items;
    for (size_t i = 0; i < items.size(); i++) {
        const contextMenuItem_t& item = items[i];
        if (!context_menu_isIn(item, menu, parent))
            continue;
        contextMenuRow_t row = {};
        row.item = &item;
        row.state = local ? item.state : context_menu_getState(i, target);
        if (row.state == 'h' || (item.who != 'a' && !owner->isFor(target, item.who)))
            continue;
        if (item.separator) {
            if (!rows.empty() && !rows.back().item->separator)
                rows.push_back(row);
            continue;
        }
        if (parent.empty()) {
            // An item with a submenu that has nothing to show is not there
            bool hasSubmenu = std::any_of(items.begin(), items.end(),
                [&](const contextMenuItem_t& other) { return context_menu_isIn(other, menu, item.path); });
            row.submenu = hasSubmenu && !context_menu_getRows(owner, menu, item.path, target).empty();
            if (hasSubmenu && !row.submenu)
                continue;
            if (row.state == 'i')       // only a text, it does not open anything
                row.submenu = false;
        }
        rows.push_back(row);
    }
    while (!rows.empty() && rows.back().item->separator)
        rows.pop_back();
    return rows;
}

/** Text of the item: translated, {name} replaced by the value of the target. */
static std::string context_menu_getText(const contextMenuItem_t& item)
{
    std::string text = language_message_localizeText(item.text, "context menu text"), out;
    size_t from = 0;
    while (true) {
        size_t start = text.find('{', from);
        size_t end = start == std::string::npos ? start : text.find('}', start);
        if (end == std::string::npos || out.size() > DATA_FORMAT_FIELD_MAX)     // hundreds of long values would be slow
            return (out + text.substr(from)).substr(0, DATA_FORMAT_FIELD_MAX);
        out += text.substr(from, start - from);
        std::string value;
        if (context_menu.owner->getValue(context_menu.target, text.substr(start + 1, end - start - 1), &value))
            out += value;
        else
            out += text.substr(start, end - start + 1);
        from = end + 1;
    }
}

/** Real screen pixels -> the units the menu is drawn in: the 4:3 part of the screen, a wide screen has more at its sides. */
static void context_menu_toUnits(float* x, float* y)
{
    screenRect_t unit = drawing_screenRect(0.0f, 0.0f, 1.0f, 1.0f, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP);
    *x = (*x - unit.x) / unit.w;
    *y = (*y - unit.y) / unit.h;
}

/**
 * Opens the menu at the point (real screen pixels) for the target of the owner, false when it has no visible item. responseTarget is the end of
 * the menu response of a clicked item, item is the menu item the response is sent from.
 */
bool context_menu_open(const contextMenuOwner_t* owner, const std::string& menu, int target, const std::string& responseTarget, itemDef_t* item, float x, float y)
{
    context_menu_close();
    if (menu.empty() || context_menu_getRows(owner, menu, "", target).empty())
        return false;
    context_menu.owner = owner;
    context_menu.menu = menu;
    context_menu.target = target;
    context_menu.responseTarget = responseTarget;
    context_menu.item = item;
    context_menu.drawTime = ui_displayContext->realTime;
    context_menu_toUnits(&x, &y);
    context_menu.x = x + 3.0f;
    context_menu.y = y + 3.0f;
    return true;
}

/**
 * Opens a menu of the game itself at the point (real screen pixels): the items are given here, a clicked one calls onClick with its path. The
 * owner only says if the menu stays open (isAlive, the target is 0). False when it has no visible item.
 */
bool context_menu_openLocal(const contextMenuOwner_t* owner, const std::vector<contextMenuLocalItem_t>& items, void (*onClick)(const std::string& path), float x, float y)
{
    context_menu_close();
    for (const contextMenuLocalItem_t& local : items) {
        contextMenuItem_t item;
        item.menu = CONTEXT_MENU_LOCAL;
        item.path = local.path;
        item.text = local.text;
        item.state = local.enabled ? 'e' : 'd';
        item.separator = !local.path.empty() && local.path.back() == '-';
        context_menu.localItems.push_back(item);
    }
    context_menu.onClick = onClick;
    if (context_menu_getRows(owner, CONTEXT_MENU_LOCAL, "", 0).empty()) {
        context_menu_close();
        return false;
    }
    context_menu.owner = owner;
    context_menu.menu = CONTEXT_MENU_LOCAL;
    context_menu.target = 0;
    context_menu.drawTime = ui_displayContext->realTime;
    context_menu_toUnits(&x, &y);
    context_menu.x = x + 3.0f;
    context_menu.y = y + 3.0f;
    return true;
}

void context_menu_close()
{
    context_menu = {};
}

/** Target of the open menu of the owner, -1 = not open. */
int context_menu_getTarget(const contextMenuOwner_t* owner)
{
    return context_menu.owner && context_menu.owner == owner ? context_menu.target : -1;
}


// ------------------------------------------------------------------------------------------------------------------------------ mouse

/** Cursor in the units the menu is drawn in. */
static void context_menu_getCursor(float* x, float* y)
{
    drawing_getMenuCursor(x, y);
    context_menu_toUnits(x, y);
}

static bool context_menu_isOpen()
{
    return context_menu.owner && ui_displayContext->realTime - context_menu.drawTime <= CONTEXT_MENU_VISIBLE_TIME;
}

/** Drawn item under the point, NULL = none. panel: 0 = the menu, 1 = the submenu, -1 = the point is not over them. */
static const contextMenuRow_t* context_menu_getRowAt(float x, float y, int* panel)
{
    for (int i = 1; i >= 0; i--) {
        const contextMenuPanel_t& p = context_menu.panels[i];
        if (p.rows.empty() || x < p.x || x >= p.x + p.w || y < p.y || y >= p.y + p.h)
            continue;
        *panel = i;
        for (const contextMenuRow_t& row : p.rows) {
            if (y >= row.y && y < row.y + row.h)
                return &row;
        }
        return NULL;
    }
    *panel = -1;
    return NULL;
}

/** True when the mouse is over the open menu, what is under it must not react. */
bool context_menu_hasMouse()
{
    if (!context_menu_isOpen())
        return false;
    float x, y;
    int panel;
    context_menu_getCursor(&x, &y);
    context_menu_getRowAt(x, y, &panel);
    return panel >= 0;
}

/**
 * True when the cursor goes from the item with the submenu to the submenu: it is in the triangle between the point where it left the item and
 * the near side of the submenu. The items it crosses do not close the submenu.
 */
static bool context_menu_isGoingToSubmenu(float x, float y)
{
    const contextMenuPanel_t& root = context_menu.panels[0];
    const contextMenuPanel_t& submenu = context_menu.panels[1];
    if (submenu.rows.empty() || ui_displayContext->realTime - context_menu.submenuTime > CONTEXT_MENU_SUBMENU_TIME)
        return false;
    float side = submenu.x > root.x ? submenu.x : submenu.x + submenu.w;
    float distance = side - context_menu.submenuX;
    float part = distance != 0.0f ? (x - context_menu.submenuX) / distance : 0.0f;
    if (part <= 0.0f || part > 1.0f)
        return false;
    float top = context_menu.submenuY + (submenu.y - 4.0f - context_menu.submenuY) * part;
    float bottom = context_menu.submenuY + (submenu.y + submenu.h + 4.0f - context_menu.submenuY) * part;
    return y >= top && y <= bottom;
}

/** Opens the submenu of the item with the path ("" = closes it), x, y = the cursor over the item. */
static void context_menu_setSubmenu(const std::string& path, float x, float y)
{
    context_menu.submenu = path;
    context_menu.submenuX = x;
    context_menu.submenuY = y;
    context_menu.submenuTime = ui_displayContext->realTime;
}

/** Opens and closes the submenu by the item under the cursor. */
static void context_menu_updateSubmenu(float x, float y)
{
    int panel;
    const contextMenuRow_t* row = context_menu_getRowAt(x, y, &panel);
    if (panel != 0 || !row)
        return;
    std::string path = row->submenu && row->state == 'e' ? row->item->path : "";
    if (path != context_menu.submenu && !context_menu.submenu.empty() && context_menu_isGoingToSubmenu(x, y))
        return;
    context_menu_setSubmenu(path, x, y);
}

/** Key of the menus of the game, true if it was used. */
bool context_menu_handleKey(int key, int down)
{
    if (!down || !context_menu_isOpen())
        return false;
    float x, y;
    int panel;
    context_menu_getCursor(&x, &y);
    const contextMenuRow_t* row = context_menu_getRowAt(x, y, &panel);

    switch (key) {
        case K_ESCAPE:
            context_menu_close();
            return true;
        case K_MOUSE2:
            if (panel < 0)
                context_menu_close();
            return true;
        case K_MWHEELUP:
        case K_MWHEELDOWN:
            if (panel < 0)
                context_menu_close();
            return panel >= 0;
        case K_MOUSE1: {
            if (panel < 0) {
                context_menu_close();
                return true;
            }
            if (!row || row->item->separator || row->state != 'e')
                return true;
            if (row->submenu) {         // usually the mouse has opened it already
                context_menu_setSubmenu(row->item->path, x, y);
                return true;
            }
            if (context_menu.onClick) {
                void (*onClick)(const std::string&) = context_menu.onClick;
                const std::string path = row->item->path;
                bool alive = context_menu.owner->isAlive(context_menu.target);
                context_menu_close();
                if (alive)
                    onClick(path);
                return true;
            }
            // The target can be gone since the last drawn frame
            if (context_menu.owner->isAlive(context_menu.target)) {
                std::string script = "play \"mouse_click\" ; scriptMenuResponse \"" CONTEXT_MENU_RESPONSE + context_menu.menu + ":" + row->item->path + ":" +
                    context_menu.responseTarget + "\"";
                Item_RunScript(ui_displayContext, context_menu.item, script.c_str());
            }
            context_menu_close();
            return true;
        }
        default:
            return false;
    }
}


// ------------------------------------------------------------------------------------------------------------------------------ drawing

static void context_menu_fill(float x, float y, float w, float h, float r, float g, float b, float alpha)
{
    vec4_t color = { r, g, b, alpha };
    UI_DrawHandlePic(x, y, w, h, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, color, shaderWhite);
}

/** Size of the panel by its rows, their y is from its top. */
static void context_menu_measure(contextMenuPanel_t* panel, fontHandle_t* font)
{
    const float scale = CONTEXT_MENU_SCALE;
    panel->icons = std::any_of(panel->rows.begin(), panel->rows.end(), [](const contextMenuRow_t& row) { return !row.item->icon.empty(); });
    bool arrows = std::any_of(panel->rows.begin(), panel->rows.end(), [](const contextMenuRow_t& row) { return row.submenu; });
    float around = 2.0f * CONTEXT_MENU_PADDING + (panel->icons ? CONTEXT_MENU_ICON + CONTEXT_MENU_ICON_GAP : 0.0f) + (arrows ? CONTEXT_MENU_ARROW : 0.0f);

    panel->w = CONTEXT_MENU_WIDTH_MIN;
    std::vector<std::string> texts;
    for (const contextMenuRow_t& row : panel->rows) {
        texts.push_back(row.item->separator ? "" : context_menu_getText(*row.item));
        panel->w = std::max(panel->w, (float)UI_TextWidth(texts.back().c_str(), 0, font, scale) + around + 1.0f);
    }
    panel->w = std::min(panel->w, CONTEXT_MENU_WIDTH_MAX);

    float textWidth = panel->w - around;
    panel->h = 0.0f;
    for (size_t i = 0; i < panel->rows.size(); i++) {
        contextMenuRow_t& row = panel->rows[i];
        if (row.state == 'i')
            row.lines = text_wrap(texts[i], textWidth, font, scale);
        else
            row.lines = { text_shorten(texts[i], textWidth, font, scale) };
        row.y = panel->h;
        row.h = row.item->separator ? CONTEXT_MENU_SEPARATOR_HEIGHT :
            CONTEXT_MENU_ROW_HEIGHT + CONTEXT_MENU_LINE_HEIGHT * (float)(row.lines.size() - 1);
        panel->h += row.h;
    }
}

/** Moves the panel to x, y. */
static void context_menu_place(contextMenuPanel_t* panel, float x, float y)
{
    panel->x = x;
    panel->y = y;
    for (contextMenuRow_t& row : panel->rows)
        row.y += y;
}

static void context_menu_drawPanel(const contextMenuPanel_t& panel, fontHandle_t* font, const contextMenuRow_t* hovered)
{
    const float scale = CONTEXT_MENU_SCALE;
    const float baseline = CONTEXT_MENU_ROW_HEIGHT - (CONTEXT_MENU_ROW_HEIGHT - (float)UI_TextHeight(font, scale)) * 0.5f;
    auto drawText = [&](const std::string& text, float x, float y, const float* rgb, float alpha) {
        vec4_t color = { rgb[0], rgb[1], rgb[2], alpha };
        UI_DrawText(text.c_str(), 0x7fffffff, font, x, y + baseline, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, scale, color, TEXT_STYLE_SHADOWED);
    };

    context_menu_fill(panel.x - 1.0f, panel.y - 1.0f, panel.w + 2.0f, panel.h + 2.0f, 0.4f, 0.4f, 0.38f, 1.0f);
    context_menu_fill(panel.x, panel.y, panel.w, panel.h, 0.05f, 0.055f, 0.045f, 1.0f);

    for (const contextMenuRow_t& row : panel.rows) {
        if (row.item->separator) {
            context_menu_fill(panel.x, row.y + CONTEXT_MENU_SEPARATOR_HEIGHT * 0.5f - 0.5f, panel.w, 1.0f, 1.0f, 1.0f, 1.0f, 0.2f);
            continue;
        }
        if (row.state == 'e' && (&row == hovered || (row.submenu && row.item->path == context_menu.submenu)))
            context_menu_fill(panel.x, row.y, panel.w, row.h, 1.0f, 1.0f, 1.0f, 0.2f);

        const float alpha = row.state == 'd' ? 0.35f : 1.0f;
        float x = panel.x + CONTEXT_MENU_PADDING;
        if (panel.icons) {
            if (!row.item->icon.empty()) {
                vec4_t color;
                const char* name = row.item->icon.c_str();
                name += text_getColorCode(name, color);
                color[3] = alpha;
                materialHandle_t* material = client_data_getMaterial(name);
                if (material)
                    UI_DrawHandlePic(x, row.y + (CONTEXT_MENU_ROW_HEIGHT - CONTEXT_MENU_ICON) * 0.5f, CONTEXT_MENU_ICON, CONTEXT_MENU_ICON,
                        HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, color, material);
            }
            x += CONTEXT_MENU_ICON + CONTEXT_MENU_ICON_GAP;
        }

        static const float white[3] = { 1.0f, 1.0f, 1.0f }, info[3] = { 0.82f, 0.82f, 0.79f };
        for (size_t i = 0; i < row.lines.size(); i++)
            drawText(row.lines[i], x, row.y + CONTEXT_MENU_LINE_HEIGHT * (float)i, row.state == 'i' ? info : white, alpha);
        if (row.submenu)
            drawText(">", panel.x + panel.w - CONTEXT_MENU_PADDING - (float)UI_TextWidth(">", 0, font, scale), row.y, white, alpha);
    }
}

/** Draws the open menu, called when the menus of the game are drawn. */
void context_menu_draw()
{
    if (!context_menu.owner)
        return;
    contextMenuPanel_t root, submenu;
    if (context_menu_isOpen() && context_menu.owner->isAlive(context_menu.target))
        root.rows = context_menu_getRows(context_menu.owner, context_menu.menu, "", context_menu.target);
    if (root.rows.empty()) {
        context_menu_close();
        return;
    }
    context_menu.drawTime = ui_displayContext->realTime;

    // The screen in the units of the 4:3 part
    screenRect_t screen = drawing_screenRect(0.0f, 0.0f, 640.0f, 480.0f, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_FULLSCREEN);
    float left = screen.x, top = screen.y, right = screen.x + screen.w, bottom = screen.y + screen.h;
    context_menu_toUnits(&left, &top);
    context_menu_toUnits(&right, &bottom);
    const float edge = 2.0f;
    left += edge;
    top += edge;
    right -= edge;
    bottom -= edge;

    fontHandle_t* font = UI_GetFontHandle(0, CONTEXT_MENU_SCALE);
    float cursorX, cursorY;
    context_menu_getCursor(&cursorX, &cursorY);

    // The menu at the clicked point, at the right side of the screen to the left of it
    context_menu_measure(&root, font);
    float x = context_menu.x + root.w <= right ? context_menu.x : context_menu.x - root.w - 6.0f;
    context_menu_place(&root, std::max(x, left), std::max(std::min(context_menu.y, bottom - root.h), top));
    context_menu.panels[0] = root;
    context_menu_updateSubmenu(cursorX, cursorY);

    // The submenu beside its item
    auto parent = std::find_if(root.rows.begin(), root.rows.end(), [](const contextMenuRow_t& row) {
        return row.submenu && row.state == 'e' && row.item->path == context_menu.submenu;
    });
    if (parent != root.rows.end()) {
        submenu.rows = context_menu_getRows(context_menu.owner, context_menu.menu, context_menu.submenu, context_menu.target);
        context_menu_measure(&submenu, font);
        x = root.x + root.w + 1.0f + submenu.w <= right ? root.x + root.w + 1.0f : root.x - submenu.w - 1.0f;
        context_menu_place(&submenu, std::max(x, left), std::max(std::min(parent->y, bottom - submenu.h), top));
    } else {
        context_menu.submenu.clear();
    }
    context_menu.panels[1] = submenu;

    int panel;
    const contextMenuRow_t* hovered = context_menu_getRowAt(cursorX, cursorY, &panel);
    context_menu_drawPanel(context_menu.panels[0], font, hovered);
    if (!submenu.rows.empty())
        context_menu_drawPanel(context_menu.panels[1], font, hovered);
}


// ------------------------------------------------------------------------------------------------------------------------------ data

/** SERVER_DATA_CONTEXT_MENU_DEF */
static void context_menu_parseDef(const std::string& text)
{
    context_menu_close();
    context_menu_items.clear();

    std::vector<std::string> records = data_format_split(text, '|');
    if (records[0] != "1")          // none, or a format of a newer server
        return;
    std::string menu;
    for (size_t i = 1; i < records.size(); i++) {
        std::vector<std::string> fields = data_format_split(records[i], ',');
        if (fields[0] == "m") {
            menu = data_format_getField(fields, 1);
        } else if (fields[0] == "i" && context_menu_items.size() < CONTEXT_MENU_ITEMS_MAX) {
            contextMenuItem_t item;
            item.menu = menu;
            item.path = data_format_getField(fields, 1);
            size_t slash = item.path.find('/');
            if (slash != std::string::npos)
                item.parent = item.path.substr(0, slash);
            item.separator = !item.path.empty() && item.path.back() == '-';
            item.text = data_format_getField(fields, 2);
            item.icon = data_format_getField(fields, 3);
            std::string who = data_format_getField(fields, 4), state = data_format_getField(fields, 5);
            item.who = who.empty() ? 'a' : who[0];
            item.state = state.empty() ? 'e' : state[0];
            // The menu and the path are a part of a menu script, a hostile server could run its own commands with them. Such an item is in
            // no menu, it only keeps its number (the states of the others).
            if (!gsc_context_menu_isPath(item.menu) || !gsc_context_menu_isPath(item.path))
                item.menu.clear();
            context_menu_items.push_back(item);
        }
    }
}

/** SERVER_DATA_CONTEXT_MENU_STATES */
static void context_menu_parseStates(const std::string& text)
{
    context_menu_states.clear();
    for (const std::string& record : data_format_split(text, ',')) {
        std::vector<std::string> fields = data_format_split(record, '.');
        if (fields.size() >= 2 && !fields[1].empty() && context_menu_states.size() < CONTEXT_MENU_STATES_MAX)
            context_menu_states.push_back({ atoi(fields[0].c_str()), fields[1][0], fields.size() > 2 ? atoi(fields[2].c_str()) : -1 });
    }
}

#if DEBUG
/**
 * Console command "contextmenu" (debug builds): the open menu as it is drawn, for the tests. "contextmenu parsed": all what was read from the texts of
 * the server.
 */
static void context_menu_cmdPrint()
{
    if (Cmd_Argc() > 1 && strcmp(Cmd_Argv(1), "parsed") == 0) {
        auto text = client_data_getPrintable;
        for (const contextMenuItem_t& item : context_menu_items)
            Com_Printf("menu item %s %s parent %s text %s icon %s who %c state %c separator %d\n", text(item.menu).c_str(), text(item.path).c_str(),
                text(item.parent).c_str(), text(item.text).c_str(), text(item.icon).c_str(), item.who, item.state, item.separator);
        for (const contextMenuState_t& state : context_menu_states)
            Com_Printf("menu state %d %c target %d\n", state.item, state.state, state.target);
        return;
    }
    Com_Printf("menu %s target %d\n", context_menu_isOpen() ? context_menu.menu.c_str() : "-", context_menu.target);
    if (!context_menu_isOpen())
        return;
    for (const contextMenuPanel_t& panel : context_menu.panels) {
        for (const contextMenuRow_t& row : panel.rows) {
            Com_Printf("item %s state %c x %.1f y %.1f width %.1f lines %d icon %s text %s\n", row.item->path.c_str(), row.state,
                panel.x + panel.w * 0.5f, row.y + row.h * 0.5f, panel.w, (int)row.lines.size(), row.item->icon.empty() ? "-" : row.item->icon.c_str(),
                row.lines[0].c_str());
        }
    }
}
#endif

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void context_menu_init()
{
    #if DEBUG
    Cmd_AddCommand("contextmenu", context_menu_cmdPrint);
    #endif
}

/** Called every frame. */
void context_menu_frame()
{
    static int defChange = 0, statesChange = 0;
    if (client_data_isNew(SERVER_DATA_CONTEXT_MENU_DEF, &defChange))
        context_menu_parseDef(client_data_get(SERVER_DATA_CONTEXT_MENU_DEF));
    if (client_data_isNew(SERVER_DATA_CONTEXT_MENU_STATES, &statesChange))
        context_menu_parseStates(client_data_get(SERVER_DATA_CONTEXT_MENU_STATES));
}
