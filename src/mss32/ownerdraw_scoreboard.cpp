/*
 * Scoreboard of the server in a menu (ownerdraw 506): the same table as with TAB (scoreboard.cpp) in the rectangle of the item, without the
 * title and the objective. Nothing is drawn when the scripts of the server did not define a scoreboard.
 *
 *       itemDef {
 *           ownerdraw   506
 *           rect        200 80 420 340
 *           visible     1
 *           decoration                             // the mouse is taken here
 *       }
 *
 * The mouse wheel, page up / down, home and end scroll it, the links of the text are opened. A click on a player opens the context menu of the
 * scripts (scoreboardSetContextMenu, context_menu.cpp). The buttons at the bottom switch it to the previous maps (scoreboardSaveSnapshot).
 */

#include "ownerdraw_scoreboard.h"

#include <algorithm>

#include "shared.h"
#include "context_menu.h"
#include "drawing.h"
#include "ownerdraw_text_md.h"
#include "scoreboard.h"
#include "../shared/cod2_client.h"


#define SCOREBOARD_VISIBLE_TIME     250     // ms since the last draw the item takes the mouse
#define SCOREBOARD_PAGE             10      // rows scrolled by page up / down

static struct {
    itemDef_t* item = NULL;
    int drawTime = 0;               // realTime of the display context of the last draw
    screenRect_t rect;              // real screen pixels
    scoreboardView_t view;
    int menuTag = -1;               // number of the player in the slot when the context menu was opened
} ownerdraw_scoreboard;


/** False when the menu with the scoreboard was closed. The item can be freed then (the menus were loaded again). */
static bool ownerdraw_scoreboard_isShown()
{
    return ownerdraw_scoreboard.item && ui_displayContext->realTime - ownerdraw_scoreboard.drawTime <= SCOREBOARD_VISIBLE_TIME && scoreboard_isActive();
}

/** Context menu: false when the player left (there can be another one in his slot) or the scoreboard is not shown. */
static bool ownerdraw_scoreboard_isMenuAlive(int clientNum)
{
    return ownerdraw_scoreboard_isShown() && scoreboard_getTag(clientNum) == ownerdraw_scoreboard.menuTag;
}

/** Context menu: is an item with "who" for the clicked player and for this viewer. What they are for each other knows only the server. */
static bool ownerdraw_scoreboard_isMenuFor(int clientNum, char who)
{
    return who == 'a' || (clientNum != cg.clientNum && scoreboard_getRelation(clientNum) == who);
}

static const contextMenuOwner_t ownerdraw_scoreboard_menuOwner = {
    ownerdraw_scoreboard_isMenuAlive, ownerdraw_scoreboard_isMenuFor, scoreboard_getValue
};

/** True when the item of an open menu is shown, reacts to the mouse and is at the point (real screen pixels). */
static bool ownerdraw_scoreboard_isMouseItem(itemDef_t* item, float x, float y)
{
    if (!(item->window.flags & WINDOW_VISIBLE) || (item->window.staticFlags & WINDOW_DECORATION))
        return false;
    if ((item->dvarFlags & (CVAR_SHOW | CVAR_HIDE)) && !Item_EnableShowViaCvar(item, CVAR_SHOW))
        return false;
    if ((item->dvarFlags & (CVAR_ENABLE | CVAR_DISABLE)) && !Item_EnableShowViaCvar(item, CVAR_ENABLE))
        return false;
    const rectDef_t& rect = item->window.rect;
    return drawing_screenRect(rect.x, rect.y, rect.w, rect.h, rect.horzAlign, rect.vertAlign).contains(x, y);
}

/**
 * True when the menu of the item gets the mouse at the point (real screen pixels). It does not need the focus: a mod can have the scoreboard in a
 * submenu and the keys in another one opened after it. As the hover of the game (Display_MouseMove): a focused popup takes the mouse from the
 * other menus, else an item of a menu opened later that is over the scoreboard goes first.
 */
static bool ownerdraw_scoreboard_hasMouse(itemDef_t* item, float x, float y)
{
    displayContextDef_t* dc = ui_displayContext;
    menuDef_t* focused = Menu_GetFocused(dc);
    if (!item->parent || !focused || context_menu_hasMouse())
        return false;
    if (focused != item->parent && (focused->window.staticFlags & WINDOW_POPUP))
        return false;

    for (int m = dc->openMenuCount - 1; m >= 0; m--) {
        menuDef_t* menu = dc->menuStack[m];
        if (!(menu->window.flags & WINDOW_VISIBLE))
            continue;
        if (menu == item->parent)
            return true;
        for (int i = 0; i < menu->itemCount; i++) {
            if (ownerdraw_scoreboard_isMouseItem(menu->items[i], x, y))
                return false;
        }
    }
    return false;       // the menu was closed
}

/** Draws the menu item. */
void ownerdraw_scoreboard_draw(const ownerDraw_t& draw)
{
    scoreboardView_t& view = ownerdraw_scoreboard.view;
    int time = ui_displayContext->realTime;

    // The menu was opened: the map that is played now, from the top
    if (ownerdraw_scoreboard.item != draw.item || time - ownerdraw_scoreboard.drawTime > SCOREBOARD_VISIBLE_TIME) {
        view.scroll = 0;
        view.snapshot = view.shownSnapshot = 0;
    }
    ownerdraw_scoreboard.item = draw.item;
    ownerdraw_scoreboard.drawTime = time;
    ownerdraw_scoreboard.rect = drawing_screenRect(draw.x, draw.y, draw.w, draw.h, draw.horzAlign, draw.vertAlign);
    if (!scoreboard_isActive() || clientState != CLIENT_STATE_ACTIVE)
        return;

    view.target = SCOREBOARD_TARGET_MENU;
    view.x = draw.x;
    view.y = draw.y;
    view.w = draw.w;
    view.h = draw.h;
    view.horzAlign = draw.horzAlign;
    view.vertAlign = draw.vertAlign;
    view.alpha = draw.color[3];
    view.marked = context_menu_getTarget(&ownerdraw_scoreboard_menuOwner);
    drawing_getMenuCursor(&view.cursorX, &view.cursorY);
    view.hasCursor = ownerdraw_scoreboard_hasMouse(draw.item, view.cursorX, view.cursorY);

    scoreboard_draw(&view);
}

static void ownerdraw_scoreboard_click(float x, float y)
{
    scoreboardView_t& view = ownerdraw_scoreboard.view;

    int link = markdown_linkAt(&view.links, x, y);
    if (link >= 0) {
        ownerdraw_text_md_openLink(view.links.links[link].url->c_str());
        return;
    }

    for (const scoreboardTab_t& tab : view.tabs) {
        if (!tab.rect.contains(x, y))
            continue;
        if (tab.snapshot != view.snapshot) {
            view.scroll = 0;
            view.snapshot = tab.snapshot;
            Item_RunScript(ui_displayContext, ownerdraw_scoreboard.item, "play \"mouse_click\"");
        }
        return;
    }

    for (const scoreboardHit_t& hit : view.hits) {
        if (!hit.rect.contains(x, y))
            continue;
        ownerdraw_scoreboard.menuTag = scoreboard_getTag(hit.clientNum);
        std::string target = va("%d.%d", hit.clientNum, ownerdraw_scoreboard.menuTag);
        if (context_menu_open(&ownerdraw_scoreboard_menuOwner, scoreboard_getContextMenu(), hit.clientNum, target, ownerdraw_scoreboard.item, x, y))
            Item_RunScript(ui_displayContext, ownerdraw_scoreboard.item, "play \"mouse_click\"");
        return;
    }
}

/** Key of the menus, true if it was used. */
bool ownerdraw_scoreboard_handleKey(int key, int down)
{
    if (!down || !ownerdraw_scoreboard_isShown())
        return false;

    float x, y;
    drawing_getMenuCursor(&x, &y);
    if (!ownerdraw_scoreboard.rect.contains(x, y) || !ownerdraw_scoreboard_hasMouse(ownerdraw_scoreboard.item, x, y))
        return false;
    if (g_editingField && (key == K_HOME || key == K_END))      // they move the cursor of the edited text
        return false;

    // The drawing corrects the scroll that is too big
    scoreboardView_t& view = ownerdraw_scoreboard.view;
    switch (key) {
        case K_MOUSE1:      ownerdraw_scoreboard_click(x, y); return true;
        case K_MWHEELUP:    view.scroll -= 2; break;
        case K_MWHEELDOWN:  view.scroll += 2; break;
        case K_PGUP:        view.scroll -= SCOREBOARD_PAGE; break;
        case K_PGDN:        view.scroll += SCOREBOARD_PAGE; break;
        case K_HOME:        view.scroll = 0; break;
        case K_END:         view.scroll = 1000; break;
        default:            return false;
    }
    view.scroll = std::max(view.scroll, 0);
    context_menu_close();
    return true;
}
