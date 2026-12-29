/*
 * Colors of cvars in the menus, also for the menus of mods:
 *
 *   ownerdraw 503   color box: shows the color of its cvar, a click opens the color picker for it
 *   ownerdraw 504   color picker: the big picker of the popup menu cod2x_color_picker (ui_mp/cod2x_options_popups.menu)
 *
 *   itemDef
 *   {
 *       ownerdraw 503
 *       dvar "con_inputBoxColor"
 *       rect 180 1 50 11
 *       forecolor 0.25 0.25 0.2 1      // shown while the cvar is empty or missing
 *       visible 1
 *       decoration
 *   }
 *
 * The x-ray color cvars show the color the x-ray uses while they are empty, the one of the team (xray_getCvarColor), not the
 * forecolor. A "text" of a color box is shown next to it while its cvar is empty ("Team Color"), it opens the picker too.
 *
 * The picker has a square with the saturation (to the right) and the brightness (up) of the color, a bar with the
 * hue, a bar with the opacity (only for a color with alpha) and a box with the color and the value of the cvar under it.
 * A color with alpha is drawn over a checkerboard of grey squares, which shows through as much as it is transparent. A click or a
 * drag sets the cvar at once, so the previews of the menu follow it; OK closes the popup, Cancel and ESC set the value
 * the cvar had when the popup was opened (command colorpicker_cancel).
 *
 * The cvar is a color of numbers 0 .. 1: a cvar of 3 or 4 numbers (con_inputBoxColor), a color cvar, or a text
 * "r g b" / "r g b a" (cg_teamColorAllies). A text of 4 numbers and the cvars of 4 numbers have the opacity. A cvar
 * that does not exist is made as a text "r g b" by the first click.
 *
 * A cvar of numbers registered with a max over 1 (r_filmTweakColor, r_filmTweakDarkTint, r_filmTweakLightTint: 0 .. 2,
 * 1 = no change) gets its R, G and B up to the max: the brightness of the square goes up to it, a line marks 1. The
 * colors over 1 are drawn as bright as the screen can show.
 */

#include "ownerdraw_color_picker.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "shared.h"
#include "drawing.h"
#include "menu_helper.h"
#include "picture.h"
#include "xray.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"


#define COLOR_PICKER_MENU           "cod2x_color_picker"    // the popup menu with the picker
#define COLOR_PICKER_CANCEL_MS      500     // how long after the popup was closed its colorpicker_cancel still works
#define COLOR_PICKER_BAR_WIDTH      14.0f   // of the hue and the opacity bar, units of the 640x480 screen
#define COLOR_PICKER_GAP            6.0f    // between the parts
#define COLOR_PICKER_TEXT_WIDTH     80.0f   // of the text of a color box, a wider one is drawn smaller
#define COLOR_PICKER_MAX_BOXES      32      // color boxes remembered at once
#define COLOR_PICKER_VISIBLE_TIME   250     // ms since the last draw an item takes the mouse
#define COLOR_PICKER_MAX_RANGE      4.0f    // the largest max of a cvar the brightness of the picker goes to

enum colorPickerPart_e {
    COLOR_PICKER_PART_NONE,
    COLOR_PICKER_PART_SQUARE,
    COLOR_PICKER_PART_HUE,
    COLOR_PICKER_PART_ALPHA,
};

// A drawn color box
struct colorBox_t {
    itemDef_t* item;
    int drawTime;                   // realTime of the display context of the last draw
    screenRect_t rect;              // real screen pixels
    screenRect_t clickRect;         // the box and its text while it is shown
};

static colorBox_t ownerdraw_color_picker_boxes[COLOR_PICKER_MAX_BOXES];
static int ownerdraw_color_picker_boxCount = 0;
static int ownerdraw_color_picker_boxNext = 0;      // the one replaced when all are used

// The picker of the popup
static struct {
    char dvar[64];                  // the cvar it sets
    char original[256];             // its value when the popup was opened (Cancel)
    float defaultColor[4];          // shown while the cvar is empty or missing (forecolor of the color box)
    itemDef_t* item;                // the picker item, while it is drawn
    int drawTime;
    screenRect_t square, hue, alpha; // real screen pixels; alpha has no width for a color without the opacity
    float hsv[3];                   // hue, saturation and brightness shown (black and grey keep the hue they had)
    float rgb[3];                   // the color of the cvar hsv was made for
    int dragPart;                   // the part the mouse button is held on
} ownerdraw_color_picker;

// Gradients drawn over the square and the hue bar
static picture_t* ownerdraw_color_picker_blackPicture = NULL;   // black, opaque at the bottom
static picture_t* ownerdraw_color_picker_huePicture = NULL;     // the hues from the top


static float ownerdraw_color_picker_clamp(float value)
{
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static void ownerdraw_color_picker_hsvToRgb(const float* hsv, float* rgb)
{
    float h = (hsv[0] - floorf(hsv[0])) * 6.0f;
    int sector = (int)h;
    float f = h - (float)sector;
    float v = hsv[2];
    float p = v * (1.0f - hsv[1]);
    float q = v * (1.0f - hsv[1] * f);
    float t = v * (1.0f - hsv[1] * (1.0f - f));
    switch (sector) {
        case 0:  rgb[0] = v; rgb[1] = t; rgb[2] = p; break;
        case 1:  rgb[0] = q; rgb[1] = v; rgb[2] = p; break;
        case 2:  rgb[0] = p; rgb[1] = v; rgb[2] = t; break;
        case 3:  rgb[0] = p; rgb[1] = q; rgb[2] = v; break;
        case 4:  rgb[0] = t; rgb[1] = p; rgb[2] = v; break;
        default: rgb[0] = v; rgb[1] = p; rgb[2] = q; break;
    }
}

/** hsv of the color; a color without a hue (grey) or a saturation (black) keeps the one hsv has. */
static void ownerdraw_color_picker_rgbToHsv(const float* rgb, float* hsv)
{
    float max = rgb[0] > rgb[1] ? (rgb[0] > rgb[2] ? rgb[0] : rgb[2]) : (rgb[1] > rgb[2] ? rgb[1] : rgb[2]);
    float min = rgb[0] < rgb[1] ? (rgb[0] < rgb[2] ? rgb[0] : rgb[2]) : (rgb[1] < rgb[2] ? rgb[1] : rgb[2]);
    float delta = max - min;

    hsv[2] = max;
    if (max <= 0.0f)
        return;
    hsv[1] = delta / max;
    if (delta <= 0.0f)
        return;

    float hue;
    if (max == rgb[0])
        hue = (rgb[1] - rgb[2]) / delta;
    else if (max == rgb[1])
        hue = 2.0f + (rgb[2] - rgb[0]) / delta;
    else
        hue = 4.0f + (rgb[0] - rgb[1]) / delta;
    hue /= 6.0f;
    hsv[0] = hue < 0.0f ? hue + 1.0f : hue;
}


/** A picture of the size, pixel(x, y, bgra) fills a pixel. */
template <typename Pixel>
static picture_t* ownerdraw_color_picker_makePicture(int width, int height, Pixel pixel)
{
    std::vector<uint8_t> pixels((size_t)width * height * 4, 0);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++)
            pixel(x, y, &pixels[((size_t)y * width + x) * 4]);
    }
    return picture_loadPixels(pixels.data(), width, height);
}

/** Makes the gradients once. */
static void ownerdraw_color_picker_loadPictures()
{
    if (ownerdraw_color_picker_huePicture)
        return;

    const int size = 64;
    ownerdraw_color_picker_blackPicture = ownerdraw_color_picker_makePicture(2, size, [](int, int y, uint8_t* bgra) {
        bgra[0] = bgra[1] = bgra[2] = 0;
        bgra[3] = (uint8_t)(y * 255 / (size - 1));
    });
    ownerdraw_color_picker_huePicture = ownerdraw_color_picker_makePicture(2, size * 2, [](int, int y, uint8_t* bgra) {
        float hsv[3] = { (float)y / (float)(size * 2), 1.0f, 1.0f }, rgb[3];
        ownerdraw_color_picker_hsvToRgb(hsv, rgb);
        bgra[0] = (uint8_t)(rgb[2] * 255.0f + 0.5f);
        bgra[1] = (uint8_t)(rgb[1] * 255.0f + 0.5f);
        bgra[2] = (uint8_t)(rgb[0] * 255.0f + 0.5f);
        bgra[3] = 255;
    });
}


/**
 * The largest value of the R, G and B of the cvar: the max of a cvar of numbers registered with more than 1 (the tints of
 * r_filmTweak*, 0 .. 2 - 1 is no change), else 1.
 */
static float ownerdraw_color_picker_getRange(const char* name)
{
    dvar_t* dvar = Dvar_GetDvarByName(name);
    if (!dvar || (dvar->type != DVAR_TYPE_VEC3 && dvar->type != DVAR_TYPE_VEC4))
        return 1.0f;
    float max = dvar->limits.decimal.max;
    return max > 1.0f && max <= COLOR_PICKER_MAX_RANGE ? max : 1.0f;
}

/**
 * Color of the cvar; when the cvar is missing or an empty text def (4 numbers), for an x-ray color the one the x-ray uses.
 * R, G and B are 0 .. the range of the cvar (ownerdraw_color_picker_getRange), the opacity 0 .. 1. Returns how many numbers
 * the color of the cvar has: 3, or 4 with the opacity.
 */
static int ownerdraw_color_picker_readColor(const char* name, const float* def, float* rgba)
{
    if (!xray_getCvarColor(name, rgba))
        memcpy(rgba, def, sizeof(float) * 4);
    rgba[3] = 1.0f;

    int count = 3;
    dvar_t* dvar = Dvar_GetDvarByName(name);
    if (dvar) {
        switch (dvar->type) {
            case DVAR_TYPE_VEC3:
                memcpy(rgba, dvar->value.vec3, sizeof(float) * 3);
                break;
            case DVAR_TYPE_VEC4:
                memcpy(rgba, dvar->value.vec4, sizeof(float) * 4);
                count = 4;
                break;
            case DVAR_TYPE_COLOR:
                for (int i = 0; i < 4; i++)
                    rgba[i] = (float)dvar->value.color[i] / 255.0f;
                count = 4;
                break;
            case DVAR_TYPE_STRING: {
                float values[4];
                int read = dvar->value.string ? sscanf(dvar->value.string, "%f %f %f %f", &values[0], &values[1], &values[2], &values[3]) : 0;
                if (read >= 3) {
                    memcpy(rgba, values, sizeof(float) * read);
                    count = read;
                }
                break;
            }
            default:
                break;
        }
    }

    float range = ownerdraw_color_picker_getRange(name);
    for (int i = 0; i < 3; i++)
        rgba[i] = ownerdraw_color_picker_clamp(rgba[i] / range) * range;
    rgba[3] = ownerdraw_color_picker_clamp(rgba[3]);
    return count;
}

/** Sets the color into the cvar, count numbers (3 or 4). */
static void ownerdraw_color_picker_writeColor(const char* name, const float* rgba, int count)
{
    char text[64];
    if (count >= 4)
        snprintf(text, sizeof(text), "%.3g %.3g %.3g %.3g", rgba[0], rgba[1], rgba[2], rgba[3]);
    else
        snprintf(text, sizeof(text), "%.3g %.3g %.3g", rgba[0], rgba[1], rgba[2]);
    Dvar_SetFromStringByName(name, text);
}


/** Fills a rectangle of real screen pixels. */
static void ownerdraw_color_picker_fill(float x, float y, float w, float h, const float* color)
{
    // A color of a tint over 1 is drawn as bright as the screen can
    vec4_t clamped;
    for (int i = 0; i < 4; i++)
        clamped[i] = ownerdraw_color_picker_clamp(color[i]);
    R_AddCmdDrawStretchPic(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, clamped, shaderWhite);
}

/** A frame of the color around the rectangle of real screen pixels, outside of it. */
static void ownerdraw_color_picker_frame(const screenRect_t& rect, float line, const float* color)
{
    ownerdraw_color_picker_fill(rect.x - line, rect.y - line, rect.w + 2.0f * line, line, color);
    ownerdraw_color_picker_fill(rect.x - line, rect.y + rect.h, rect.w + 2.0f * line, line, color);
    ownerdraw_color_picker_fill(rect.x - line, rect.y, line, rect.h, color);
    ownerdraw_color_picker_fill(rect.x + rect.w, rect.y, line, rect.h, color);
}

/** A checkerboard of light and dark grey squares (cell real pixels) in the rectangle, shows the opacity of a color over it. */
static void ownerdraw_color_picker_checker(const screenRect_t& rect, float cell)
{
    vec4_t light = { 0.8f, 0.8f, 0.8f, 1.0f };
    vec4_t dark = { 0.5f, 0.5f, 0.5f, 1.0f };
    if (cell < 2.0f)
        cell = 2.0f;
    ownerdraw_color_picker_fill(rect.x, rect.y, rect.w, rect.h, light);
    int row = 0;
    for (float y = rect.y; y < rect.y + rect.h; y += cell, row++) {
        float h = rect.y + rect.h - y < cell ? rect.y + rect.h - y : cell;
        int column = row & 1;
        for (float x = rect.x; x < rect.x + rect.w; x += cell, column++) {
            if (column & 1)
                ownerdraw_color_picker_fill(x, y, rect.x + rect.w - x < cell ? rect.x + rect.w - x : cell, h, dark);
        }
    }
}

/** The mark of the picked place of a bar: a white line with a black edge at the height y. */
static void ownerdraw_color_picker_barMark(const screenRect_t& bar, float y, float line)
{
    vec4_t black = { 0.0f, 0.0f, 0.0f, 1.0f };
    vec4_t white = { 1.0f, 1.0f, 1.0f, 1.0f };
    ownerdraw_color_picker_fill(bar.x - line, y - 1.5f * line, bar.w + 2.0f * line, 3.0f * line, black);
    ownerdraw_color_picker_fill(bar.x - line, y - 0.5f * line, bar.w + 2.0f * line, line, white);
}

/**
 * True if the item was drawn in the last frames, so its rectangle is where the player sees it. The time first: an item not
 * drawn for a while can be freed already (the menus were loaded again), it is not read then.
 */
static bool ownerdraw_color_picker_isShown(itemDef_t* item, int drawTime, menuDef_t* menu)
{
    return item && ui_displayContext->realTime - drawTime <= COLOR_PICKER_VISIBLE_TIME && item->parent == menu;
}


// ======================================================================================================
// Color box (ownerdraw 503)
// ======================================================================================================

/** The remembered color box of the menu item, a new one when it was not drawn yet. */
static colorBox_t* ownerdraw_color_picker_getBox(itemDef_t* item)
{
    for (int i = 0; i < ownerdraw_color_picker_boxCount; i++) {
        if (ownerdraw_color_picker_boxes[i].item == item)
            return &ownerdraw_color_picker_boxes[i];
    }

    colorBox_t* box;
    if (ownerdraw_color_picker_boxCount < COLOR_PICKER_MAX_BOXES) {
        box = &ownerdraw_color_picker_boxes[ownerdraw_color_picker_boxCount++];
    } else {
        box = &ownerdraw_color_picker_boxes[ownerdraw_color_picker_boxNext];
        ownerdraw_color_picker_boxNext = (ownerdraw_color_picker_boxNext + 1) % COLOR_PICKER_MAX_BOXES;
    }
    *box = colorBox_t();
    box->item = item;
    return box;
}

/**
 * False if the condition of the item disables it (dvarTest with enableDvar / disableDvar, like the engine dims the text of
 * a disabled item in the disablecolor of its menu).
 */
static bool ownerdraw_color_picker_isEnabled(itemDef_t* item)
{
    return !(item->dvarFlags & (CVAR_ENABLE | CVAR_DISABLE)) || Item_EnableShowViaCvar(item, CVAR_ENABLE);
}

/**
 * Menu item with the color of its cvar (ownerdraw 503): a box with a frame, lit while the cursor is over it. A disabled
 * box (its condition, ownerdraw_color_picker_isEnabled) is dimmed and does not open the picker.
 */
void ownerdraw_color_picker_drawBox(const ownerDraw_t& draw)
{
    itemDef_t* item = draw.item;
    if (!item || !item->dvar || !item->dvar[0] || draw.w <= 0.0f || draw.h <= 0.0f)
        return;

    // The popup was closed: a later colorpicker_cancel, which a server can run on the client too, has nothing to set
    // back. Not at once - the command of its Cancel button runs after the popup is closed.
    static int closedTime = 0;
    int now = ui_displayContext->realTime;
    if (!ownerdraw_color_picker.dvar[0] || menu_helper_getOpenMenu(COLOR_PICKER_MENU))
        closedTime = 0;
    else if (closedTime == 0)
        closedTime = now;
    else if (now - closedTime > COLOR_PICKER_CANCEL_MS)
        ownerdraw_color_picker.dvar[0] = '\0';

    colorBox_t* box = ownerdraw_color_picker_getBox(item);
    box->drawTime = ui_displayContext->realTime;
    box->rect = drawing_screenRect(draw.x, draw.y, draw.w, draw.h, draw.horzAlign, draw.vertAlign);
    box->clickRect = box->rect;

    // The text next to the box while the cvar is empty
    bool showText = item->text && item->text[0] && !Dvar_GetValue_String_Safe(item->dvar)[0];
    if (showText)
        box->clickRect = drawing_screenRect(draw.x, draw.y, draw.w + COLOR_PICKER_GAP + COLOR_PICKER_TEXT_WIDTH, draw.h, draw.horzAlign, draw.vertAlign);

    float rgba[4];
    bool hasAlpha = ownerdraw_color_picker_readColor(item->dvar, item->window.foreColor, rgba) >= 4;

    bool enabled = ownerdraw_color_picker_isEnabled(item);
    float cursorX, cursorY;
    drawing_getMenuCursor(&cursorX, &cursorY);
    bool hover = enabled && Menu_GetFocused(ui_displayContext) == item->parent && box->clickRect.contains(cursorX, cursorY);

    vec4_t frame = { 0.0f, 0.0f, 0.0f, 1.0f };
    if (hover)
        memcpy(frame, item->parent->focusColor, sizeof(frame));
    else if (!enabled)
        Vector4Set(frame, 0.3f, 0.3f, 0.3f, 1.0f);
    float line = box->rect.h / draw.h;     // 1 unit of the 640x480 screen in real pixels
    if (line < 1.0f)
        line = 1.0f;

    // A transparent color over the checkerboard; disabled: the color only faintly
    if (hasAlpha && rgba[3] < 1.0f && enabled)
        ownerdraw_color_picker_checker(box->rect, box->rect.h / 2.0f);
    if (!enabled)
        rgba[3] = 0.3f;
    ownerdraw_color_picker_fill(box->rect.x, box->rect.y, box->rect.w, box->rect.h, rgba);
    ownerdraw_color_picker_frame(box->rect, line, frame);

    if (showText) {
        vec4_t textColor = { 0.9f, 0.9f, 0.9f, 1.0f };     // the forecolor is the color of the box
        ownerdraw_drawItemText(draw, draw.x + draw.w + COLOR_PICKER_GAP, COLOR_PICKER_TEXT_WIDTH, false,
            !enabled ? draw.color : hover ? item->parent->focusColor : textColor);      // disabled: the engine gives the disablecolor
    }
}

/** Opens the popup with the picker for the cvar of the color box. */
static void ownerdraw_color_picker_open(itemDef_t* item)
{
    snprintf(ownerdraw_color_picker.dvar, sizeof(ownerdraw_color_picker.dvar), "%s", item->dvar);
    snprintf(ownerdraw_color_picker.original, sizeof(ownerdraw_color_picker.original), "%s", Dvar_GetValue_String_Safe(item->dvar));
    memcpy(ownerdraw_color_picker.defaultColor, item->window.foreColor, sizeof(ownerdraw_color_picker.defaultColor));
    ownerdraw_color_picker.rgb[0] = -1.0f;     // the hue, saturation and brightness are made from the color
    ownerdraw_color_picker.dragPart = COLOR_PICKER_PART_NONE;

    Item_RunScript(ui_displayContext, item, "play \"mouse_click\"; open " COLOR_PICKER_MENU);
}


// ======================================================================================================
// Color picker (ownerdraw 504)
// ======================================================================================================

/** Sets the color of the place of the cursor in the part into the cvar of the picker. */
static void ownerdraw_color_picker_drag(int part)
{
    const char* name = ownerdraw_color_picker.dvar;
    if (!name[0])
        return;

    float cursorX, cursorY;
    drawing_getMenuCursor(&cursorX, &cursorY);

    float rgba[4];
    int count = ownerdraw_color_picker_readColor(name, ownerdraw_color_picker.defaultColor, rgba);
    float* hsv = ownerdraw_color_picker.hsv;

    switch (part) {
        case COLOR_PICKER_PART_SQUARE: {
            const screenRect_t& square = ownerdraw_color_picker.square;
            hsv[1] = ownerdraw_color_picker_clamp((cursorX - square.x) / square.w);
            hsv[2] = (1.0f - ownerdraw_color_picker_clamp((cursorY - square.y) / square.h)) * ownerdraw_color_picker_getRange(name);
            break;
        }
        case COLOR_PICKER_PART_HUE:
            // The end of the bar is the first hue again: stay under it, the picked place would jump to the top
            hsv[0] = ownerdraw_color_picker_clamp((cursorY - ownerdraw_color_picker.hue.y) / ownerdraw_color_picker.hue.h) * 0.999f;
            break;
        case COLOR_PICKER_PART_ALPHA:
            rgba[3] = 1.0f - ownerdraw_color_picker_clamp((cursorY - ownerdraw_color_picker.alpha.y) / ownerdraw_color_picker.alpha.h);
            break;
        default:
            return;
    }

    ownerdraw_color_picker_hsvToRgb(hsv, rgba);
    ownerdraw_color_picker_writeColor(name, rgba, count);

    // The color the cvar has now (rounded, limited) is the one the picked hue, saturation and brightness stand for
    ownerdraw_color_picker_readColor(name, ownerdraw_color_picker.defaultColor, rgba);
    memcpy(ownerdraw_color_picker.rgb, rgba, sizeof(ownerdraw_color_picker.rgb));
}

/**
 * The picker of the popup (ownerdraw 504) for the cvar of the color box that opened it. From the left: the square, the
 * hue bar, the opacity bar (only for a color with alpha) and the color with the value of the cvar.
 */
void ownerdraw_color_picker_drawPicker(const ownerDraw_t& draw)
{
    itemDef_t* item = draw.item;
    const char* name = ownerdraw_color_picker.dvar;
    if (!item || !name[0] || draw.w <= 0.0f || draw.h <= 0.0f)
        return;

    ownerdraw_color_picker_loadPictures();
    ownerdraw_color_picker.item = item;
    ownerdraw_color_picker.drawTime = ui_displayContext->realTime;

    float rgba[4];
    int count = ownerdraw_color_picker_readColor(name, ownerdraw_color_picker.defaultColor, rgba);
    bool hasAlpha = count >= 4;

    // The parts from the left, in units of the 640x480 screen
    float squareSize = draw.h < draw.w ? draw.h : draw.w;
    float hueX = draw.x + squareSize + COLOR_PICKER_GAP;
    float alphaX = hueX + COLOR_PICKER_BAR_WIDTH + COLOR_PICKER_GAP;
    float sampleX = (hasAlpha ? alphaX + COLOR_PICKER_BAR_WIDTH : hueX + COLOR_PICKER_BAR_WIDTH) + 2.0f * COLOR_PICKER_GAP;
    float sampleW = draw.x + draw.w - sampleX;
    float sampleH = sampleW < draw.h * 0.6f ? sampleW : draw.h * 0.6f;

    ownerdraw_color_picker.square = drawing_screenRect(draw.x, draw.y, squareSize, draw.h, draw.horzAlign, draw.vertAlign);
    ownerdraw_color_picker.hue = drawing_screenRect(hueX, draw.y, COLOR_PICKER_BAR_WIDTH, draw.h, draw.horzAlign, draw.vertAlign);
    ownerdraw_color_picker.alpha = screenRect_t();
    if (hasAlpha)
        ownerdraw_color_picker.alpha = drawing_screenRect(alphaX, draw.y, COLOR_PICKER_BAR_WIDTH, draw.h, draw.horzAlign, draw.vertAlign);

    // The held part follows the cursor
    if (ownerdraw_color_picker.dragPart != COLOR_PICKER_PART_NONE) {
        ownerdraw_color_picker_drag(ownerdraw_color_picker.dragPart);
        ownerdraw_color_picker_readColor(name, ownerdraw_color_picker.defaultColor, rgba);
    }

    // The cvar was changed by something else, or the popup was opened: show its color
    float* rgb = ownerdraw_color_picker.rgb;
    if (fabsf(rgba[0] - rgb[0]) > 0.002f || fabsf(rgba[1] - rgb[1]) > 0.002f || fabsf(rgba[2] - rgb[2]) > 0.002f) {
        memcpy(rgb, rgba, sizeof(ownerdraw_color_picker.rgb));
        ownerdraw_color_picker_rgbToHsv(rgba, ownerdraw_color_picker.hsv);
    }
    const float* hsv = ownerdraw_color_picker.hsv;

    float line = ownerdraw_color_picker.square.h / draw.h;     // 1 unit of the 640x480 screen in real pixels
    if (line < 1.0f)
        line = 1.0f;
    vec4_t black = { 0.0f, 0.0f, 0.0f, 1.0f };
    vec4_t white = { 1.0f, 1.0f, 1.0f, 1.0f };

    // Square: the hue, white from the left and black from the bottom over it. The brightness goes up to the range of the
    // cvar: with a range over 1 (the tints, 1 = no change) the black is only under 1, the part above it is the full color
    // (the screen can not show brighter), a line marks 1.
    {
        const screenRect_t& rect = ownerdraw_color_picker.square;
        float range = ownerdraw_color_picker_getRange(name);
        float pure[3] = { hsv[0], 1.0f, 1.0f };
        vec4_t hueColor = { 0.0f, 0.0f, 0.0f, 1.0f };
        ownerdraw_color_picker_hsvToRgb(pure, hueColor);
        ownerdraw_color_picker_frame(rect, line, black);
        ownerdraw_color_picker_fill(rect.x, rect.y, rect.w, rect.h, hueColor);
        picture_draw(picture_getGradient(), draw.x, draw.y, squareSize, draw.h, draw.horzAlign, draw.vertAlign);
        float blackH = draw.h / range;
        picture_draw(ownerdraw_color_picker_blackPicture, draw.x, draw.y + draw.h - blackH, squareSize, blackH, draw.horzAlign, draw.vertAlign);
        if (range > 1.0f) {
            vec4_t mark = { 0.0f, 0.0f, 0.0f, 0.6f };
            ownerdraw_color_picker_fill(rect.x, rect.y + rect.h - rect.h / range - line * 0.5f, rect.w, line, mark);
        }

        // The picked place: a ring, white with a black edge
        float x = rect.x + hsv[1] * rect.w;
        float y = rect.y + (1.0f - hsv[2] / range) * rect.h;
        vec4_t color = { rgba[0], rgba[1], rgba[2], 1.0f };
        ownerdraw_color_picker_fill(x - 4.0f * line, y - 4.0f * line, 8.0f * line, 8.0f * line, black);
        ownerdraw_color_picker_fill(x - 3.0f * line, y - 3.0f * line, 6.0f * line, 6.0f * line, white);
        ownerdraw_color_picker_fill(x - 2.0f * line, y - 2.0f * line, 4.0f * line, 4.0f * line, color);
    }

    // Hue bar
    ownerdraw_color_picker_frame(ownerdraw_color_picker.hue, line, black);
    picture_draw(ownerdraw_color_picker_huePicture, hueX, draw.y, COLOR_PICKER_BAR_WIDTH, draw.h, draw.horzAlign, draw.vertAlign);
    ownerdraw_color_picker_barMark(ownerdraw_color_picker.hue, ownerdraw_color_picker.hue.y + hsv[0] * ownerdraw_color_picker.hue.h, line);

    // Opacity bar: the color over the checkerboard, opaque at the top, transparent at the bottom
    if (hasAlpha) {
        const screenRect_t& rect = ownerdraw_color_picker.alpha;
        ownerdraw_color_picker_frame(rect, line, black);
        ownerdraw_color_picker_checker(rect, rect.w / 2.0f);
        const int slices = 32;
        for (int i = 0; i < slices; i++) {
            vec4_t color = { rgba[0], rgba[1], rgba[2], 1.0f - ((float)i + 0.5f) / (float)slices };
            ownerdraw_color_picker_fill(rect.x, rect.y + rect.h * i / slices, rect.w, rect.h / slices, color);
        }
        ownerdraw_color_picker_barMark(rect, rect.y + (1.0f - rgba[3]) * rect.h, line);
    }

    // The color (with its opacity over the checkerboard), and under it the value of the cvar
    if (sampleW > 0.0f) {
        screenRect_t rect = drawing_screenRect(sampleX, draw.y, sampleW, sampleH, draw.horzAlign, draw.vertAlign);
        vec4_t color = { rgba[0], rgba[1], rgba[2], hasAlpha ? rgba[3] : 1.0f };
        ownerdraw_color_picker_frame(rect, line, black);
        if (hasAlpha)
            ownerdraw_color_picker_checker(rect, 6.0f * line);
        ownerdraw_color_picker_fill(rect.x, rect.y, rect.w, rect.h, color);

        // The value of the cvar as it is set ("0.35 0.35 0.3 0.75"), smaller when it is wider than the box
        char text[256];
        snprintf(text, sizeof(text), "%s", Dvar_GetValue_String_Safe(name));
        if (text[0]) {
            float scale = draw.scale;
            fontHandle_t* font = UI_GetFontHandle(0, scale);
            float width = (float)UI_TextWidth(text, INT_MAX, font, scale);
            if (width > sampleW) {
                scale *= sampleW / width;
                font = UI_GetFontHandle(0, scale);
            }
            vec4_t textColor = { 1.0f, 1.0f, 1.0f, 1.0f };
            float y = draw.y + sampleH + 4.0f + (float)UI_TextHeight(font, scale);
            UI_DrawText(text, INT_MAX, font, sampleX, y, (horizontalAlign_e)draw.horzAlign, (verticalAlign_e)draw.vertAlign, scale, textColor, TEXT_STYLE_SHADOWED);
        }
    }
}

/** Command colorpicker_cancel (Cancel and ESC of the popup): the cvar gets the value it had when the popup was opened. */
static void ownerdraw_color_picker_cmdCancel()
{
    if (ownerdraw_color_picker.dvar[0])
        Dvar_SetFromStringByName(ownerdraw_color_picker.dvar, ownerdraw_color_picker.original);
    ownerdraw_color_picker.dvar[0] = '\0';      // only once for an opened popup
}


/**
 * Key of the menu that gets the keys, pressed (down) or released. Returns true if it was used: the left mouse button
 * pressed on a color box (opens the popup) or in the square or a bar of the picker.
 */
bool ownerdraw_color_picker_handleKey(menuDef_t* menu, int key, int down)
{
    if (key != K_MOUSE1)
        return false;

    // Released wherever the cursor is
    ownerdraw_color_picker.dragPart = COLOR_PICKER_PART_NONE;
    if (!down)
        return false;

    float x, y;
    drawing_getMenuCursor(&x, &y);

    // The rectangles are the ones of the last drawn frame
    if (ownerdraw_color_picker_isShown(ownerdraw_color_picker.item, ownerdraw_color_picker.drawTime, menu)) {
        int part = COLOR_PICKER_PART_NONE;
        if (ownerdraw_color_picker.square.contains(x, y))
            part = COLOR_PICKER_PART_SQUARE;
        else if (ownerdraw_color_picker.hue.contains(x, y))
            part = COLOR_PICKER_PART_HUE;
        else if (ownerdraw_color_picker.alpha.contains(x, y))
            part = COLOR_PICKER_PART_ALPHA;
        if (part != COLOR_PICKER_PART_NONE) {
            ownerdraw_color_picker.dragPart = part;
            ownerdraw_color_picker_drag(part);
            return true;
        }
    }

    for (int i = 0; i < ownerdraw_color_picker_boxCount; i++) {
        colorBox_t* box = &ownerdraw_color_picker_boxes[i];
        if (ownerdraw_color_picker_isShown(box->item, box->drawTime, menu) && box->clickRect.contains(x, y) && ownerdraw_color_picker_isEnabled(box->item)) {
            ownerdraw_color_picker_open(box->item);
            return true;
        }
    }
    return false;
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void ownerdraw_color_picker_init()
{
    Cmd_AddCommand("colorpicker_cancel", ownerdraw_color_picker_cmdCancel);
}
