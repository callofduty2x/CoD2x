/*
 * Preview of the console colors in the options menu (ownerdraw 405, the frame of the Options shows it for the console rows of
 * Interface - Colors, ui_mp/cod2x_options_frame.menu).
 *
 * The rect of the menu item is a small 640x480 screen with a sketch of the open console (the full one, Shift + ~) in
 * the colors of the cvars of the game:
 *
 *   con_inputBoxColor        the line the player types into
 *   con_inputHintBoxColor    the list of the matching cvars and commands under it
 *   con_outputWindowColor    the window with the printed lines
 *   con_outputBarColor       its scroll bar
 *   con_outputSliderColor    the slider of the scroll bar
 *
 * The places are the ones of the game for a 640x480 screen (Con_DrawInput 004064a0, the output window 004071e0, its
 * scroll bar 00406f80) and the boxes have the darker edge of the game (00405a00). The texts are examples.
 */

#include "ownerdraw_console_preview.h"

#include <limits.h>
#include <string.h>

#include "shared.h"
#include "drawing.h"
#include "../shared/cod2_dvars.h"
#include "../shared/version.h"


// The console of a 640x480 screen
#define CONSOLE_MARGIN          6.0f    // of the console from the screen and of the texts from their box
#define CONSOLE_FONT_HEIGHT     16.0f
#define CONSOLE_OUTPUT_Y        32.0f   // the output window starts this much under the top of the console
#define CONSOLE_BAR_WIDTH       10.0f   // scroll bar; the slider is a square of it
#define CONSOLE_EDGE            2.0f    // darker edge of a box

// The preview while it is drawn
struct consolePreview_t {
    float x, y, scale;      // place of the small screen in units of the 640x480 screen and its size (1 = full screen)
    int horzAlign, vertAlign;
};


/** Color of a console cvar (4 numbers 0 .. 1), def before the game registered it. */
static void ownerdraw_console_preview_getColor(const char* name, float r, float g, float b, float a, float* color)
{
    color[0] = r; color[1] = g; color[2] = b; color[3] = a;
    dvar_t* dvar = Dvar_GetDvarByName(name);
    if (dvar && dvar->type == DVAR_TYPE_VEC4 && dvar->value.vec4)
        memcpy(color, dvar->value.vec4, sizeof(float) * 4);
}

/** Fills a rectangle of the small screen, x y w h in units of the previewed screen. */
static void ownerdraw_console_preview_fill(const consolePreview_t& preview, float x, float y, float w, float h, const float* color)
{
    screenRect_t rect = drawing_screenRect(preview.x + x * preview.scale, preview.y + y * preview.scale, w * preview.scale, h * preview.scale,
        preview.horzAlign, preview.vertAlign);
    R_AddCmdDrawStretchPic(rect.x, rect.y, rect.w, rect.h, 0.0f, 0.0f, 1.0f, 1.0f, color, shaderWhite);
}

/** A box of the console: the color with an edge of half of its brightness. */
static void ownerdraw_console_preview_box(const consolePreview_t& preview, float x, float y, float w, float h, const float* color)
{
    vec4_t edge = { color[0] * 0.5f, color[1] * 0.5f, color[2] * 0.5f, color[3] };
    ownerdraw_console_preview_fill(preview, x, y, w, h, color);
    ownerdraw_console_preview_fill(preview, x, y, CONSOLE_EDGE, h, edge);
    ownerdraw_console_preview_fill(preview, x + w - CONSOLE_EDGE, y, CONSOLE_EDGE, h, edge);
    ownerdraw_console_preview_fill(preview, x, y, w, CONSOLE_EDGE, edge);
    ownerdraw_console_preview_fill(preview, x, y + h - CONSOLE_EDGE, w, CONSOLE_EDGE, edge);
}

/** Width of a line of the console in units of the previewed screen. */
static float ownerdraw_console_preview_textWidth(const consolePreview_t& preview, const char* text)
{
    float scale = CONSOLE_FONT_HEIGHT / 48.0f * preview.scale;
    return (float)UI_TextWidth(text, 0, UI_GetFontHandle(0, scale), scale) / preview.scale;
}

/** A line of the console, x y is the left top of the line in units of the previewed screen. Returns its width. */
static float ownerdraw_console_preview_text(const consolePreview_t& preview, const char* text, float x, float y, float* color = NULL)
{
    float scale = CONSOLE_FONT_HEIGHT / 48.0f * preview.scale;
    vec4_t white = { 1.0f, 1.0f, 1.0f, 1.0f };
    UI_DrawText(text, INT_MAX, UI_GetFontHandle(0, scale), preview.x + x * preview.scale, preview.y + (y + CONSOLE_FONT_HEIGHT) * preview.scale,
        (horizontalAlign_e)preview.horzAlign, (verticalAlign_e)preview.vertAlign, scale, color ? color : white, TEXT_STYLE_NORMAL);
    return ownerdraw_console_preview_textWidth(preview, text);
}

/** Menu item with the preview of the console colors (ownerdraw 405). */
void ownerdraw_console_preview_draw(const ownerDraw_t& draw)
{
    // The biggest 4:3 screen in the rect of the item, centered
    consolePreview_t preview;
    preview.scale = draw.w / 640.0f < draw.h / 480.0f ? draw.w / 640.0f : draw.h / 480.0f;
    preview.x = draw.x + (draw.w - 640.0f * preview.scale) / 2.0f;
    preview.y = draw.y + (draw.h - 480.0f * preview.scale) / 2.0f;
    preview.horzAlign = draw.horzAlign;
    preview.vertAlign = draw.vertAlign;

    vec4_t inputBox, hintBox, outputBar, outputSlider, outputWindow;
    ownerdraw_console_preview_getColor("con_inputBoxColor", 0.25f, 0.25f, 0.2f, 1.0f, inputBox);
    ownerdraw_console_preview_getColor("con_inputHintBoxColor", 0.4f, 0.4f, 0.35f, 1.0f, hintBox);
    ownerdraw_console_preview_getColor("con_outputBarColor", 1.0f, 1.0f, 0.95f, 0.6f, outputBar);
    ownerdraw_console_preview_getColor("con_outputSliderColor", 0.15f, 0.15f, 0.1f, 0.6f, outputSlider);
    ownerdraw_console_preview_getColor("con_outputWindowColor", 0.35f, 0.35f, 0.3f, 0.75f, outputWindow);

    // The screen behind the console: a sky and a ground, so the opacity of the colors is seen
    vec4_t skyColor = { 0.45f, 0.55f, 0.65f, 1.0f };
    vec4_t groundColor = { 0.30f, 0.28f, 0.20f, 1.0f };
    ownerdraw_console_preview_fill(preview, 0.0f, 0.0f, 640.0f, 240.0f, skyColor);
    ownerdraw_console_preview_fill(preview, 0.0f, 240.0f, 640.0f, 240.0f, groundColor);

    const float x = CONSOLE_MARGIN, y = CONSOLE_MARGIN;
    const float w = 640.0f - 2.0f * CONSOLE_MARGIN, h = 480.0f - 2.0f * CONSOLE_MARGIN;

    // Output window with the scroll bar on its right side, the newest line at the bottom
    {
        static const char* lines[] = {
            "Player 4 connected",
            "^5Player 3^7: enemy at the bridge",
            "Player 2 killed Player 1",
            "]cg_drawFPS 1",
        };
        const int lineCount = sizeof(lines) / sizeof(lines[0]);

        float windowY = y + CONSOLE_OUTPUT_Y;
        float windowH = h - CONSOLE_OUTPUT_Y;
        ownerdraw_console_preview_box(preview, x, windowY, w, windowH, outputWindow);

        float innerY = windowY + CONSOLE_MARGIN;
        float innerH = windowH - 2.0f * CONSOLE_MARGIN;
        float barX = x + w - CONSOLE_MARGIN - CONSOLE_BAR_WIDTH;
        ownerdraw_console_preview_box(preview, barX, innerY, CONSOLE_BAR_WIDTH, innerH, outputBar);
        ownerdraw_console_preview_box(preview, barX, innerY + (innerH - CONSOLE_BAR_WIDTH) * 0.7f, CONSOLE_BAR_WIDTH, CONSOLE_BAR_WIDTH, outputSlider);

        for (int i = 0; i < lineCount; i++)
            ownerdraw_console_preview_text(preview, lines[i], x + CONSOLE_MARGIN, innerY + innerH - (float)(lineCount - i) * CONSOLE_FONT_HEIGHT);
    }

    // Input line: the yellow prompt (hook.cpp) and the typed text
    ownerdraw_console_preview_box(preview, x, y, w, CONSOLE_FONT_HEIGHT + 2.0f * CONSOLE_MARGIN, inputBox);
    vec4_t promptColor = { 1.0f, 1.0f, 0.0f, 1.0f };
    float typedX = x + CONSOLE_MARGIN + ownerdraw_console_preview_text(preview, "CoD2x MP: " APP_VERSION "> ", x + CONSOLE_MARGIN, y + CONSOLE_MARGIN, promptColor);
    ownerdraw_console_preview_text(preview, "cg_draw", typedX, y + CONSOLE_MARGIN);

    // Matching cvars and their values under the input line, over the output window. Like Con_DrawInput, the box starts
    // where the typed text starts and goes to the right edge of the console.
    {
        static const char* lines[][2] = { { "cg_drawCrosshair", "1" }, { "cg_drawFPS", "Number" }, { "cg_drawLagometer", "1" } };
        const int lineCount = sizeof(lines) / sizeof(lines[0]);

        float hintX = typedX - CONSOLE_MARGIN;
        float hintY = y + 2.0f * CONSOLE_FONT_HEIGHT;
        float valueX = 0.0f;
        for (int i = 0; i < lineCount; i++) {
            float width = ownerdraw_console_preview_textWidth(preview, lines[i][0]);
            if (width > valueX)
                valueX = width;
        }
        valueX += hintX + 4.0f * CONSOLE_MARGIN;

        ownerdraw_console_preview_box(preview, hintX, hintY, x + w - hintX, (float)lineCount * CONSOLE_FONT_HEIGHT + 2.0f * CONSOLE_MARGIN, hintBox);
        for (int i = 0; i < lineCount; i++) {
            float lineY = hintY + CONSOLE_MARGIN + (float)i * CONSOLE_FONT_HEIGHT;
            ownerdraw_console_preview_text(preview, lines[i][0], hintX + CONSOLE_MARGIN, lineY);
            ownerdraw_console_preview_text(preview, lines[i][1], valueX, lineY);
        }
    }

    // Frame around the screen
    vec4_t frameColor = { 0.8f, 0.8f, 0.8f, 0.6f };
    float line = 1.0f / preview.scale;
    ownerdraw_console_preview_fill(preview, 0.0f, 0.0f, 640.0f, line, frameColor);
    ownerdraw_console_preview_fill(preview, 0.0f, 480.0f - line, 640.0f, line, frameColor);
    ownerdraw_console_preview_fill(preview, 0.0f, 0.0f, line, 480.0f, frameColor);
    ownerdraw_console_preview_fill(preview, 640.0f - line, 0.0f, line, 480.0f, frameColor);
}
