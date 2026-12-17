/*
 * Reset button of a cvar (ownerdraw 505): a small circular arrow in front of the value of a row of the options. It is shown
 * only while the cvar is not its default; a click sets the default.
 *
 *       itemDef {
 *           ownerdraw   505
 *           dvar        "cg_hudChatPosition[0]"    // the name of the row: also one number of a cvar, "/1000", "1-name"
 *           rect        165 1 10 10
 *           visible     1
 *           decoration                             // the clicks are taken here
 *       }
 *
 * The name is read like the sliders read it (menu_dvar.cpp): "name[index]" resets only that number of the cvar, a divisor and
 * an offset are ignored (the default of the cvar is set). The ui_* cvars of the menus have no button: they are the state of
 * the menus or copies of cvars set by Apply, their default means nothing. A condition of the item (dvarTest with showDvar /
 * enableDvar ...) hides the button like the engine hides the item.
 *
 * The arrow is a picture made here, white and in the focus color of the menu (the cursor over it), in the size it is drawn
 * in real pixels.
 *
 * With a text ("Use Team Color") it is a button with the text instead of the arrow, for a cvar whose default has a meaning of its
 * own. backcolor and bordercolor are its colors (no "style" and "border": the engine would draw them also while it is hidden).
 */

#include "ownerdraw_reset.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "shared.h"
#include "drawing.h"
#include "menu_dvar.h"
#include "picture.h"
#include "../shared/cod2_dvars.h"


#define RESET_MAX_BUTTONS       64      // buttons remembered at once
#define RESET_VISIBLE_TIME      250     // ms since the last draw a button takes the mouse
#define RESET_COLOR_NORMAL      0.75f   // gray of the arrow

// A drawn button
struct resetButton_t {
    itemDef_t* item;
    int drawTime;                   // realTime of the display context of the last draw
    screenRect_t rect;              // real screen pixels
};

static resetButton_t ownerdraw_reset_buttons[RESET_MAX_BUTTONS];
static int ownerdraw_reset_buttonCount = 0;
static int ownerdraw_reset_buttonNext = 0;     // the one replaced when all are used

// The arrow in the two colors, made for one size in pixels
static struct {
    int size;
    float hoverColor[3];
    picture_t* normal;
    picture_t* hover;
} ownerdraw_reset_icon;


/**
 * True if the point (x, y 0 .. 1 from the left top corner) is on the arrow: a ring open at the top right, its head at the
 * top end of the ring, pointing into the opening (a "refresh" arrow).
 */
static bool ownerdraw_reset_isArrow(float x, float y)
{
    const float pi = 3.14159265f;
    const float radius = 0.3f, thickness = 0.13f;
    const float openEnd = 80.0f * pi / 180.0f;      // the ring is open from 0 to this angle (counterclockwise from the right)
    float dx = x - 0.5f, dy = 0.5f - y;             // y up
    float angle = atan2f(dy, dx);
    if (angle < 0.0f)
        angle += 2.0f * pi;
    if (fabsf(sqrtf(dx * dx + dy * dy) - radius) <= thickness * 0.5f && angle >= openEnd)
        return true;

    // The head: a triangle, its base across the end of the ring, its tip ahead into the opening (clockwise)
    float endX = cosf(openEnd) * radius, endY = sinf(openEnd) * radius;
    float aheadX = sinf(openEnd), aheadY = -cosf(openEnd);
    float outX = cosf(openEnd), outY = sinf(openEnd);
    float ahead = (dx - endX) * aheadX + (dy - endY) * aheadY;
    float across = (dx - endX) * outX + (dy - endY) * outY;
    const float length = 0.24f, halfWidth = 0.18f;
    return ahead >= 0.0f && ahead <= length && fabsf(across) <= halfWidth * (1.0f - ahead / length);
}

/** The arrow in a color, size x size pixels, antialiased (4 x 4 samples a pixel). */
static picture_t* ownerdraw_reset_makeIcon(int size, const float* color)
{
    std::vector<uint8_t> pixels((size_t)size * size * 4, 0);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int covered = 0;
            for (int sy = 0; sy < 4; sy++) {
                for (int sx = 0; sx < 4; sx++)
                    covered += ownerdraw_reset_isArrow((x + (sx + 0.5f) / 4.0f) / size, (y + (sy + 0.5f) / 4.0f) / size);
            }
            uint8_t* bgra = &pixels[((size_t)y * size + x) * 4];
            bgra[0] = (uint8_t)(color[2] * 255.0f);
            bgra[1] = (uint8_t)(color[1] * 255.0f);
            bgra[2] = (uint8_t)(color[0] * 255.0f);
            bgra[3] = (uint8_t)(covered * 255 / 16);
        }
    }
    return picture_loadPixels(pixels.data(), size, size);
}

/** The arrows for the size in pixels and the focus color, made again when they change. */
static void ownerdraw_reset_loadIcons(int size, const float* hoverColor)
{
    if (ownerdraw_reset_icon.normal && ownerdraw_reset_icon.size == size && !memcmp(ownerdraw_reset_icon.hoverColor, hoverColor, sizeof(float) * 3))
        return;
    if (ownerdraw_reset_icon.normal) {
        picture_free(ownerdraw_reset_icon.normal);
        picture_free(ownerdraw_reset_icon.hover);
    }
    const float normal[3] = { RESET_COLOR_NORMAL, RESET_COLOR_NORMAL, RESET_COLOR_NORMAL };
    ownerdraw_reset_icon.size = size;
    memcpy(ownerdraw_reset_icon.hoverColor, hoverColor, sizeof(float) * 3);
    ownerdraw_reset_icon.normal = ownerdraw_reset_makeIcon(size, normal);
    ownerdraw_reset_icon.hover = ownerdraw_reset_makeIcon(size, hoverColor);
}


/** The remembered button of the menu item, a new one when it was not drawn yet. */
static resetButton_t* ownerdraw_reset_getButton(itemDef_t* item)
{
    for (int i = 0; i < ownerdraw_reset_buttonCount; i++) {
        if (ownerdraw_reset_buttons[i].item == item)
            return &ownerdraw_reset_buttons[i];
    }

    resetButton_t* button;
    if (ownerdraw_reset_buttonCount < RESET_MAX_BUTTONS) {
        button = &ownerdraw_reset_buttons[ownerdraw_reset_buttonCount++];
    } else {
        button = &ownerdraw_reset_buttons[ownerdraw_reset_buttonNext];
        ownerdraw_reset_buttonNext = (ownerdraw_reset_buttonNext + 1) % RESET_MAX_BUTTONS;
    }
    *button = resetButton_t();
    button->item = item;
    return button;
}

/** The cvar of the button and the number of it (-1 = the whole cvar); NULL for a ui_* cvar or one that does not exist. */
static dvar_t* ownerdraw_reset_getCvar(itemDef_t* item, int* index)
{
    if (!item->dvar || !item->dvar[0])
        return NULL;
    dvar_t* dvar = menu_dvar_getCvar(item->dvar, index);
    if (!dvar || !strncmp(dvar->name, "ui_", 3))
        return NULL;
    return dvar;
}

/** True if the cvar (or its number) is not its default. */
static bool ownerdraw_reset_isChanged(dvar_t* dvar, int index)
{
    if (index >= 0)
        return dvar->value.vec4[index] != dvar->defaultValue.vec4[index];

    char value[256];
    snprintf(value, sizeof(value), "%s", Dvar_ValueToString(dvar, dvar->value));
    return strcmp(value, Dvar_ValueToString(dvar, dvar->defaultValue)) != 0;
}

/** Sets the default of the cvar (or of its number, the other numbers stay). */
static void ownerdraw_reset_setDefault(dvar_t* dvar, int index)
{
    char text[256];
    if (index < 0) {
        snprintf(text, sizeof(text), "%s", Dvar_ValueToString(dvar, dvar->defaultValue));
    } else {
        int count = dvar->type == DVAR_TYPE_VEC2 ? 2 : dvar->type == DVAR_TYPE_VEC3 ? 3 : 4;
        int length = 0;
        for (int i = 0; i < count && length < (int)sizeof(text); i++) {
            float number = i == index ? dvar->defaultValue.vec4[i] : dvar->value.vec4[i];
            length += snprintf(text + length, sizeof(text) - length, i ? " %g" : "%g", number);
        }
    }
    Dvar_SetFromStringFromSource(dvar, text, 0);
}

/** True if the button was drawn in the last frames and is in the menu, so the player sees it where its rectangle is. */
static bool ownerdraw_reset_isShown(const resetButton_t* button, menuDef_t* menu)
{
    // The time first: the item of a button not drawn lately can be freed (the menus were loaded again)
    return button->item && ui_displayContext->realTime - button->drawTime <= RESET_VISIBLE_TIME && button->item->parent == menu;
}

/** A button with the text of the item in its rectangle (real screen pixels), the text in the focus color under the cursor. */
static void ownerdraw_reset_drawTextButton(const ownerDraw_t& draw, const screenRect_t& rect, bool hover)
{
    const windowDef_t& window = draw.item->window;
    float line = rect.h / draw.h;      // 1 unit of the 640x480 screen in real pixels
    if (line < 1.0f)
        line = 1.0f;
    auto fill = [](float x, float y, float w, float h, const float* color) {
        R_AddCmdDrawStretchPic(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, color, shaderWhite);
    };
    fill(rect.x, rect.y, rect.w, rect.h, window.backColor);
    fill(rect.x, rect.y, rect.w, line, window.borderColor);
    fill(rect.x, rect.y + rect.h - line, rect.w, line, window.borderColor);
    fill(rect.x, rect.y + line, line, rect.h - 2.0f * line, window.borderColor);
    fill(rect.x + rect.w - line, rect.y + line, line, rect.h - 2.0f * line, window.borderColor);

    const float padding = 2.0f;
    ownerdraw_drawItemText(draw, draw.x + padding, draw.w - 2.0f * padding, true, hover ? draw.item->parent->focusColor : window.foreColor);
}

/** Draws the reset button of the item when its cvar is not the default. */
void ownerdraw_reset_draw(const ownerDraw_t& draw)
{
    itemDef_t* item = draw.item;
    if (!item || draw.w <= 0.0f || draw.h <= 0.0f)
        return;
    int index;
    dvar_t* dvar = ownerdraw_reset_getCvar(item, &index);
    if (!dvar || !ownerdraw_reset_isChanged(dvar, index))
        return;
    // A condition that disables the item hides the button (a disabled row is not reset)
    if ((item->dvarFlags & (CVAR_ENABLE | CVAR_DISABLE)) && !Item_EnableShowViaCvar(item, CVAR_ENABLE))
        return;

    // Too small to be seen: not drawn and not clickable
    screenRect_t rect = drawing_screenRect(draw.x, draw.y, draw.w, draw.h, draw.horzAlign, draw.vertAlign);
    int size = (int)lroundf(rect.h);
    if (size < 4)
        return;

    resetButton_t* button = ownerdraw_reset_getButton(item);
    button->drawTime = ui_displayContext->realTime;
    button->rect = rect;

    float cursorX, cursorY;
    drawing_getMenuCursor(&cursorX, &cursorY);
    bool hover = Menu_GetFocused(ui_displayContext) == item->parent && button->rect.contains(cursorX, cursorY);

    if (item->text && item->text[0]) {
        ownerdraw_reset_drawTextButton(draw, rect, hover);
        return;
    }
    ownerdraw_reset_loadIcons(size, item->parent->focusColor);
    picture_draw(hover ? ownerdraw_reset_icon.hover : ownerdraw_reset_icon.normal, draw.x, draw.y, draw.w, draw.h, draw.horzAlign, draw.vertAlign);
}

/** Key of the focused menu, pressed (down) or released. Returns true if a reset button took the click. */
bool ownerdraw_reset_handleKey(menuDef_t* menu, int key, int down)
{
    if (key != K_MOUSE1 || !down)
        return false;

    float x, y;
    drawing_getMenuCursor(&x, &y);
    for (int i = 0; i < ownerdraw_reset_buttonCount; i++) {
        resetButton_t* button = &ownerdraw_reset_buttons[i];
        if (!ownerdraw_reset_isShown(button, menu) || !button->rect.contains(x, y))
            continue;
        int index;
        dvar_t* dvar = ownerdraw_reset_getCvar(button->item, &index);
        if (!dvar || !ownerdraw_reset_isChanged(dvar, index))
            continue;
        Item_RunScript(ui_displayContext, button->item, "play \"mouse_click\"");
        ownerdraw_reset_setDefault(dvar, index);
        button->drawTime = 0;       // hidden until it is drawn again (the cvar is the default now)
        return true;
    }
    return false;
}
