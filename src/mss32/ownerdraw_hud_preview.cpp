/*
 * Preview of the HUD settings in the options menu (ownerdraw 404, the frame of the Options shows it for Interface -
 * HUD, Layout and Colors, ui_mp/cod2x_options_frame.menu).
 *
 * In the rect of the menu item is a small screen with the aspect ratio of the real one (480 units high, 640 wide on 4:3, 853 on
 * 16:9 - drawing_getScreenWidth; the HUD is placed from the edges of the real screen): the compass, the game messages (killfeed), the chat, the FPS,
 * the lagometer (with an example cause of a lag under it, cg_drawLagometerInfo), the crosshair of a weapon
 * (cg_crosshairColor) and the cursor hint (with the animation of cg_cursorHints) are drawn with example data at the place
 * and in the size the settings give them in a match. Everything is shown all the time - the times of the texts
 * (con_gamemessagetime, cg_chatTime) have no preview.
 *
 * The screen behind them is a picture of a map (ui_mp/cod2x_hud_preview.bmp of the CoD2x IWD, its alpha channel marks the
 * sky), changed by the color settings (r_filmTweak*) with the math of the shader of filmtweak.cpp - the preview of the
 * section Color Settings. The picture is 4:3, its middle part with the shape of the screen is shown.
 *
 * It is a sketch, not the HUD of the game: the HUD is drawn by cgame from the data of a match, which the main
 * menu does not have. The places and sizes are computed like the game does (CG_DrawGameMessages and
 * CG_DrawChatMessages in text.cpp, the compass of ui_mp/hud.menu moved in drawing.cpp).
 *
 * The cvars are read by their name: most of them are registered by cgame, out of a match they are texts of the
 * config (or missing).
 */

#include "ownerdraw_hud_preview.h"

#include <limits.h>
#include <math.h>
#include <string.h>
#include <vector>

#include "shared.h"
#include "drawing.h"
#include "crosshair.h"
#include "fps.h"
#include "picture.h"
#include "text.h"
#include "../shared/cod2_file.h"
#include "../shared/cod2_dvars.h"


// The compass of ui_mp/hud.menu: rect -20 -140 COMPASS_SIZE COMPASS_SIZE, aligned to the left bottom
#define HUD_COMPASS_X       (-20.0f)
#define HUD_COMPASS_Y       (480.0f - 140.0f)
#define HUD_COMPASS_SIZE    160.0f

// Picture of a map behind the HUD: 32 bit BMP, alpha = how much of the pixel is the sky
#define HUD_SCENE_FILE      "ui_mp/cod2x_hud_preview.bmp"

// Color settings the picture was made with
struct hudSceneColors_t {
    bool enable;
    float contrast, brightness, gamma, saturation, skySaturation;
    float color[3], darkTint[3], lightTint[3];
};

static std::vector<uint8_t> ownerdraw_hud_preview_sceneSource;    // B, G, R, sky - 4 bytes per pixel, top row first
static int ownerdraw_hud_preview_sceneWidth = 0;
static int ownerdraw_hud_preview_sceneHeight = 0;
static bool ownerdraw_hud_preview_sceneLoaded = false;            // the file was read (also when it is missing)
static picture_t* ownerdraw_hud_preview_scenePicture = NULL;      // the picture with the color settings applied
static hudSceneColors_t ownerdraw_hud_preview_sceneColors;
static float ownerdraw_hud_preview_sceneScreenWidth = 0.0f;       // the width of the screen it was cut for

// The preview while it is drawn
struct hudPreview_t {
    float x, y, scale;      // place of the small screen in units of the 640x480 screen and its size (1 = full screen)
    float width;            // of the previewed screen in its units (it is 480 high)
    int horzAlign, vertAlign;
};


/** Reads the picture of the map once. */
static void ownerdraw_hud_preview_loadScene()
{
    if (ownerdraw_hud_preview_sceneLoaded)
        return;
    ownerdraw_hud_preview_sceneLoaded = true;

    void* buffer = NULL;
    int size = FS_ReadFile(HUD_SCENE_FILE, &buffer);
    if (size <= 0 || !buffer)
        return;

    // 32 bit BMP, the alpha channel is the sky
    std::vector<uint8_t> pixels;
    int width, height, bits;
    if (picture_decodeBmp((const uint8_t*)buffer, (size_t)size, 1024, &pixels, &width, &height, &bits) && bits == 32) {
        ownerdraw_hud_preview_sceneSource.swap(pixels);
        ownerdraw_hud_preview_sceneWidth = width;
        ownerdraw_hud_preview_sceneHeight = height;
    }
    FS_FreeFile(buffer);
}

/** Color of a pixel after the color settings, like the pixel shader filmtweak.hlsl. */
static void ownerdraw_hud_preview_tweakColor(const hudSceneColors_t& colors, float saturation, const float* in, float* out)
{
    float color[3];
    for (int i = 0; i < 3; i++)
        color[i] = in[i] * colors.contrast + colors.brightness + 0.5f - 0.5f * colors.contrast;

    float luminance = color[0] * 0.299f + color[1] * 0.587f + color[2] * 0.114f;
    float tint = luminance < 0.0f ? 0.0f : luminance > 1.0f ? 1.0f : luminance;
    for (int i = 0; i < 3; i++) {
        float value = luminance + (color[i] - luminance) * saturation;
        value *= (colors.darkTint[i] + (colors.lightTint[i] - colors.darkTint[i]) * tint) * colors.color[i];
        value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
        out[i] = powf(value, 1.0f / colors.gamma);
    }
}

/**
 * The picture of the map with the current color settings, cut to the shape of the previewed screen (screenWidth x 480). Made again
 * when a setting or the shape changes. NULL without the file.
 */
static picture_t* ownerdraw_hud_preview_getScene(float screenWidth)
{
    ownerdraw_hud_preview_loadScene();
    if (ownerdraw_hud_preview_sceneSource.empty())
        return NULL;

    hudSceneColors_t colors;
    memset(&colors, 0, sizeof(colors));
    colors.enable = Dvar_GetBool("r_filmTweakEnable");
    colors.contrast = colors.enable ? ownerdraw_getDvarFloat("r_filmTweakContrast", 1.0f) : 1.0f;
    colors.brightness = colors.enable ? ownerdraw_getDvarFloat("r_filmTweakBrightness", 0.0f) : 0.0f;
    colors.gamma = colors.enable ? ownerdraw_getDvarFloat("r_filmTweakGamma", 1.0f) : 1.0f;
    colors.saturation = colors.enable ? ownerdraw_getDvarFloat("r_filmTweakSaturation", 1.0f) : 1.0f;
    colors.skySaturation = colors.enable ? ownerdraw_getDvarFloat("r_filmTweakSkySaturation", 1.0f) : 1.0f;
    if (colors.gamma <= 0.0f)
        colors.gamma = 1.0f;
    static const char* names[3] = { "r_filmTweakColor", "r_filmTweakDarkTint", "r_filmTweakLightTint" };
    float* values[3] = { colors.color, colors.darkTint, colors.lightTint };
    for (int n = 0; n < 3; n++) {
        dvar_t* dvar = Dvar_GetDvarByName(names[n]);
        for (int i = 0; i < 3; i++)
            values[n][i] = colors.enable && dvar && dvar->type == DVAR_TYPE_VEC3 && dvar->value.vec3 ? dvar->value.vec3[i] : 1.0f;
    }

    if (ownerdraw_hud_preview_scenePicture && ownerdraw_hud_preview_sceneScreenWidth == screenWidth &&
        memcmp(&colors, &ownerdraw_hud_preview_sceneColors, sizeof(colors)) == 0)
        return ownerdraw_hud_preview_scenePicture;
    ownerdraw_hud_preview_sceneColors = colors;
    ownerdraw_hud_preview_sceneScreenWidth = screenWidth;

    // The biggest part with the shape of the screen in the middle of the picture: without the top and the bottom on a wide screen,
    // without the sides on a narrow one
    const int sourceWidth = ownerdraw_hud_preview_sceneWidth, sourceHeight = ownerdraw_hud_preview_sceneHeight;
    int width = (int)lroundf((float)sourceHeight * screenWidth / 480.0f);
    int height = sourceHeight;
    if (width > sourceWidth) {
        width = sourceWidth;
        height = (int)lroundf((float)sourceWidth * 480.0f / screenWidth);
    }
    width = width < 1 ? 1 : width;
    height = height < 1 ? 1 : height > sourceHeight ? sourceHeight : height;
    const int left = (sourceWidth - width) / 2, top = (sourceHeight - height) / 2;

    // Opaque B, G, R, A pixels with the top row first (picture_loadPixels)
    std::vector<uint8_t> pixels((size_t)width * height * 4, 255);
    for (int y = 0; y < height; y++) {
        const uint8_t* src = &ownerdraw_hud_preview_sceneSource[((size_t)(top + y) * sourceWidth + left) * 4];
        uint8_t* dst = &pixels[(size_t)y * width * 4];
        for (int x = 0; x < width; x++, src += 4, dst += 4) {
            // The world and the sky have their own saturation, a pixel of the edge has a part of both
            float in[3] = { src[2] / 255.0f, src[1] / 255.0f, src[0] / 255.0f }, world[3], sky[3];
            float skyPart = src[3] / 255.0f;
            ownerdraw_hud_preview_tweakColor(colors, colors.saturation, in, world);
            if (skyPart > 0.0f)
                ownerdraw_hud_preview_tweakColor(colors, colors.skySaturation, in, sky);
            for (int i = 0; i < 3; i++) {
                float value = skyPart > 0.0f ? world[i] + (sky[i] - world[i]) * skyPart : world[i];
                dst[2 - i] = (uint8_t)(value * 255.0f + 0.5f);
            }
        }
    }

    picture_free(ownerdraw_hud_preview_scenePicture);
    ownerdraw_hud_preview_scenePicture = picture_loadPixels(pixels.data(), width, height);
    return ownerdraw_hud_preview_scenePicture;
}


/**
 * Draws the part of the picture that is on the small screen. x, y, w, h are in units of the previewed screen.
 */
static void ownerdraw_hud_preview_drawPic(const hudPreview_t& preview, float x, float y, float w, float h, const float* color, const void* material)
{
    if (w <= 0.0f || h <= 0.0f || !material)
        return;
    float x0 = x < 0.0f ? 0.0f : x;
    float y0 = y < 0.0f ? 0.0f : y;
    float x1 = x + w > preview.width ? preview.width : x + w;
    float y1 = y + h > 480.0f ? 480.0f : y + h;
    if (x1 <= x0 || y1 <= y0)
        return;

    screenRect_t rect = drawing_screenRect(preview.x + x0 * preview.scale, preview.y + y0 * preview.scale,
        (x1 - x0) * preview.scale, (y1 - y0) * preview.scale, preview.horzAlign, preview.vertAlign);
    R_AddCmdDrawStretchPic(rect.x, rect.y, rect.w, rect.h, (x0 - x) / w, (y0 - y) / h, (x1 - x) / w, (y1 - y) / h, color, material);
}

/** Width of the text in units of the previewed screen; scale is the text scale of the game. */
static float ownerdraw_hud_preview_textWidth(const hudPreview_t& preview, const char* text, float scale)
{
    float textScale = scale * preview.scale;
    return (float)UI_TextWidth(text, INT_MAX, UI_GetFontHandle(0, textScale), textScale) / preview.scale;
}

/**
 * Draws the text when all of it is on the small screen (a text can not be cut). x is the left side, y the baseline, in
 * units of the previewed screen; scale is the text scale of the game. Returns the width of the text in these units.
 */
static float ownerdraw_hud_preview_drawText(const hudPreview_t& preview, const char* text, float x, float y, float scale, float alpha, bool centered = false,
    const float* rgb = NULL)
{
    float textScale = scale * preview.scale;
    fontHandle_t* font = UI_GetFontHandle(0, textScale);
    float width = ownerdraw_hud_preview_textWidth(preview, text, scale);
    if (centered)
        x -= width / 2.0f;

    float height = 48.0f * scale;
    if (x < 0.0f || x + width > preview.width || y - height < 0.0f || y > 480.0f)
        return width;

    vec4_t color = { rgb ? rgb[0] : 1.0f, rgb ? rgb[1] : 1.0f, rgb ? rgb[2] : 1.0f, alpha };
    UI_DrawText(text, INT_MAX, font, preview.x + x * preview.scale, preview.y + y * preview.scale,
        (horizontalAlign_e)preview.horzAlign, (verticalAlign_e)preview.vertAlign, textScale, color, TEXT_STYLE_SHADOWED);
    return width;
}

/** Menu item with the preview of the HUD settings (ownerdraw 404). */
void ownerdraw_hud_preview_draw(const ownerDraw_t& draw)
{
    // The biggest screen with the shape of the real one in the rect of the item, centered
    hudPreview_t preview;
    preview.width = drawing_getScreenWidth();
    const float right = preview.width, centerX = preview.width / 2.0f;
    preview.scale = draw.w / preview.width < draw.h / 480.0f ? draw.w / preview.width : draw.h / 480.0f;
    preview.x = draw.x + (draw.w - preview.width * preview.scale) / 2.0f;
    preview.y = draw.y + (draw.h - 480.0f * preview.scale) / 2.0f;
    preview.horzAlign = draw.horzAlign;
    preview.vertAlign = draw.vertAlign;

    materialHandle_t* white = shaderWhite;

    // The screen: the picture of a map with the color settings; sky and ground without the picture
    picture_t* scene = ownerdraw_hud_preview_getScene(preview.width);
    if (scene) {
        picture_draw(scene, preview.x, preview.y, preview.width * preview.scale, 480.0f * preview.scale, preview.horzAlign, preview.vertAlign);
    } else {
        vec4_t skyColor = { 0.35f, 0.42f, 0.48f, 1.0f };
        vec4_t groundColor = { 0.27f, 0.26f, 0.20f, 1.0f };
        ownerdraw_hud_preview_drawPic(preview, 0.0f, 0.0f, right, 240.0f, skyColor, white);
        ownerdraw_hud_preview_drawPic(preview, 0.0f, 240.0f, right, 240.0f, groundColor, white);
    }

    // Crosshair of a rifle or a submachine gun of the game (their weapon files have the same reticle: reticleSide
    // gfx/reticle/side_skinny_xenon.tga, reticleSideSize 6, no reticleCenter), drawn like 004c92b0: the side piece 4 times
    // around the center, rotated by 0 / 90 / 180 / 270 degrees, as far from the center as the spread of the weapon - here
    // the spread of a Thompson standing (hipSpreadStandMin 1.5 degrees) at cg_fov 80: tan(1.5) / tan(fov_y / 2) * 240.
    // The color and the opacity of cg_crosshairColor and cg_crosshairAlpha (crosshair.cpp)
    if (ownerdraw_getDvarFloat("cg_drawCrosshair", 1.0f) != 0.0f) {
        const float size = 6.0f;
        const float offset = 10.0f;
        vec4_t crosshairColor;
        crosshair_getColor(crosshairColor);
        void* reticle = CG_RegisterMaterialNoMip("gfx/reticle/side_skinny_xenon.tga", MATERIAL_TYPE_DEFAULT);
        const float pieces[4][3] = {
            { centerX - size / 2.0f, 240.0f - size - offset, 0.0f },    // up
            { centerX + offset, 240.0f - size / 2.0f, 90.0f },          // right
            { centerX - size / 2.0f, 240.0f + offset, 180.0f },         // down
            { centerX - size - offset, 240.0f - size / 2.0f, 270.0f },  // left
        };
        for (int i = 0; i < 4; i++)
            CG_DrawRotatedPic(preview.x + pieces[i][0] * preview.scale, preview.y + pieces[i][1] * preview.scale, size * preview.scale, size * preview.scale,
                (horizontalAlign_e)preview.horzAlign, (verticalAlign_e)preview.vertAlign, pieces[i][2], crosshairColor, reticle);
    }

    // Cursor hint ("Press F to ...", CG_DrawCursorhint 004c5c20 in the rect "0 70 40 40" centered of ui_mp/hud.menu): the
    // text, after it the icon, both centered; the icon grows down from the top of the rect. cg_cursorHints: 0 off, 1 size
    // pulse, 2 one way size pulse (grows for a second, then starts again), 3 alpha pulse, 4 static
    int hintMode = (int)ownerdraw_getDvarFloat("cg_cursorHints", 4.0f);
    if (hintMode > 0) {
        int time = ui_displayContext->realTime;
        float pulse = (sinf((float)time * 0.00666667f) + 1.0f) * 0.5f;
        float grow = 0.0f;
        float alpha = 1.0f;
        if (hintMode == 1)
            grow = pulse * 10.0f;
        else if (hintMode == 2)
            grow = (float)(time % 1000) * 0.01f;
        else if (hintMode == 3)
            alpha = pulse;

        const char* text = "Press F to plant the bomb";
        const float textScale = 0.21f;
        float textWidth = ownerdraw_hud_preview_textWidth(preview, text, textScale);
        float size = 40.0f + grow;
        float x = centerX - (size + textWidth) * 0.5f;
        float y = 240.0f + 70.0f;

        ownerdraw_hud_preview_drawText(preview, text, x, y + 48.0f * textScale * 0.5f, textScale, alpha);
        vec4_t hintColor = { 1.0f, 1.0f, 1.0f, alpha };
        ownerdraw_hud_preview_drawPic(preview, x + textWidth, y - 20.0f, size, size, hintColor,
            CG_RegisterMaterialNoMip("gfx/icons/hint_usable", MATERIAL_TYPE_DEFAULT));
    }

    // FPS counter: drawn like in a match (fps.cpp), the modes with the statistics of the renderer as the counter alone
    int fpsMode = fps_getMode();
    if (fpsMode != FPS_MODE_OFF) {
        // Its position is from the right edge of the screen, 640 is the edge
        screenRect_t screen = drawing_screenRect(preview.x + (right - 640.0f) * preview.scale, preview.y, 640.0f * preview.scale, 480.0f * preview.scale,
            preview.horzAlign, preview.vertAlign);
        int drawMode = fpsMode == FPS_MODE_NUMBER || fpsMode == FPS_MODE_NUMBER_MIN ? fpsMode : FPS_MODE_SIMPLE;
        fps_drawString(drawMode, 125, drawMode == FPS_MODE_NUMBER_MIN ? 98 : 118, 131, 2, screen.x, screen.y, screen.w / 640.0f, screen.h / 480.0f);
    }

    // Lagometer in the right bottom corner (CG_DrawLagometer: -55 -140 48 48 from the right bottom)
    if (ownerdraw_getDvarFloat("cg_drawLagometer", 0.0f) != 0.0f) {
        ownerdraw_hud_preview_drawPic(preview, right - 55.0f, 480.0f - 140.0f, 48.0f, 48.0f, colWhite, CG_RegisterMaterialNoMip("lagometer", MATERIAL_TYPE_DEFAULT));

        // An example cause of a lag under the graph (cg_drawLagometerInfo, lagometer.cpp: right aligned to the graph, scale 0.2,
        // the color of the network causes)
        if (ownerdraw_getDvarFloat("cg_drawLagometerInfo", 1.0f) != 0.0f) {
            static const float causeColor[3] = { 1.0f, 0.3f, 0.3f };
            const char* cause = "Network: jitter 30 ms";
            float scale = 0.2f;
            float graphRight = right - 55.0f + 48.0f;
            float baseline = 480.0f - 140.0f + 48.0f + 1.0f + 48.0f * scale + 1.0f;
            ownerdraw_hud_preview_drawText(preview, cause, graphRight - ownerdraw_hud_preview_textWidth(preview, cause, scale), baseline, scale, 1.0f, false, causeColor);
        }
    }

    // Compass: grows up and to the right with cg_hudCompassSize, moved by the offsets of CoD2x
    float compassSize = ownerdraw_getDvarFloat("cg_hudCompassSize", 1.0f);
    if (compassSize > 0.0f) {
        float size = HUD_COMPASS_SIZE * compassSize;
        float x = HUD_COMPASS_X + ownerdraw_getDvarFloat("cg_hudCompassOffsetX", 0.0f);
        float y = HUD_COMPASS_Y - (compassSize - 1.0f) * HUD_COMPASS_SIZE + ownerdraw_getDvarFloat("cg_hudCompassOffsetY", 0.0f);
        ownerdraw_hud_preview_drawPic(preview, x, y, size, size, colWhite, CG_RegisterMaterialNoMip("gfx/hud/hud@compassback.tga", MATERIAL_TYPE_DEFAULT));
        ownerdraw_hud_preview_drawPic(preview, x, y, size, size, colWhite, CG_RegisterMaterialNoMip("gfx/hud/hud@compassface.tga", MATERIAL_TYPE_DEFAULT));
    }

    // Game messages and killfeed: above the place of the compass, the newest line at the bottom (CG_DrawGameMessages)
    {
        static const char* lines[] = {
            "^1Player 1  ^7[Kar98k]  ^5Player 2",
            "^5Player 3  ^7[M1 Garand]  ^1Player 1",
            "Player 4 connected",
        };
        float scale = ownerdraw_getDvarFloat("cg_gameMessageScale", 1.0f);
        float height = 12.0f * scale;
        float x = 6.0f + ownerdraw_getDvarFloat("cg_gameMessageOffsetX", 0.0f);
        float y = HUD_COMPASS_Y - (compassSize - 1.0f) * HUD_COMPASS_SIZE + 12.0f + ownerdraw_getDvarFloat("cg_gameMessageOffsetY", 0.0f);
        for (int i = 0; i < 3; i++)
            ownerdraw_hud_preview_drawText(preview, lines[i], x, y - (float)i * height, height / 48.0f, 1.0f);
    }

    // Chat: lines of 10 units over cg_hudChatPosition, with a dark background that starts 5 units before the text (CG_DrawChatMessages)
    {
        static const char* lines[] = {
            "^5Player 3^7: enemy at the bridge",
            "^5Player 2^7: on my way",
        };
        float chatX, chatY;
        text_getChatPosition(&chatX, &chatY);
        chatX = floorf(chatX);
        chatY = floorf(chatY);
        const float scale = 10.0f / 48.0f;
        for (int i = 0; i < 2; i++) {
            float y = chatY + (float)(i - 2) * 10.0f;
            float width = ownerdraw_hud_preview_textWidth(preview, lines[i], scale);
            vec4_t background = { 0.0f, 0.06f, 0.25f, 0.6f };
            ownerdraw_hud_preview_drawPic(preview, chatX - 5.0f, y, width + 24.0f, 10.0f, background, white);
            ownerdraw_hud_preview_drawText(preview, lines[i], chatX, y + 9.0f, scale, 1.0f);
        }
    }

    // Frame around the screen
    vec4_t frameColor = { 0.8f, 0.8f, 0.8f, 0.6f };
    float line = 1.0f / preview.scale;
    ownerdraw_hud_preview_drawPic(preview, 0.0f, 0.0f, right, line, frameColor, white);
    ownerdraw_hud_preview_drawPic(preview, 0.0f, 480.0f - line, right, line, frameColor, white);
    ownerdraw_hud_preview_drawPic(preview, 0.0f, 0.0f, line, 480.0f, frameColor, white);
    ownerdraw_hud_preview_drawPic(preview, right - line, 0.0f, line, 480.0f, frameColor, white);
}
