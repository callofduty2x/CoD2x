/*
 * Preview of the settings of Options - Interface - X-ray (ownerdraw 407, the frame of the Options shows it for the
 * section, ui_mp/cod2x_options_frame.menu): ui_options_previewShown "4" = what a playing player sees of a teammate, "5" =
 * what a dead player sees. The pages In Spectator and In Demo show their settings, the page General the glow with the head
 * info (ui_options_section).
 *
 * The picture is a part of a screenshot of mp_toujane (800x600, cg_fov 80, no fog and effects): a british teammate partly
 * behind the corner of a wall (about 3/4 of him seen). It is cut and scaled so that 1 pixel is 1 unit of the 640x480 screen
 * of the game. The head info is drawn over it with the rules of head_draw (head.cpp) - the order of the elements, their sizes,
 * gaps and colors - from the head point measured on the screenshot.
 *
 * The picture and ownerdraw_teammates_preview_scene.h (the places of the patches, the wall, the head point and the distance)
 * are made by tests/test_teammates_preview.py with the test mod tests/mods/test_teammates_preview.
 * Like the depth test of the game, an element drawn only when visible (1) is hidden by the wall: the part of the picture
 * on the side of the wall (TEAMMATES_WALL_LEFT) of the edge is drawn again over it, with its x-ray. The elements drawn
 * through walls (2) are drawn after it. The nation icon alone (only when visible, nothing else on) is the 3D icon of the
 * game, centered 21 units over the head.
 *
 * ui_mp/cod2x_teammates_preview.bmp (32 bit): the picture without x-ray (320x240), under it the patches of the same place
 * with the x-ray of the game: a column per variant - outline, outline with the visible parts, glow, glow with the visible
 * parts - and a row per gray of the x-ray color (TEAMMATES_SAMPLES grays 0 .. 1). A patch covers everything the x-ray
 * changes; all were taken right one after the other with the game time stopped (the bot does not move between them).
 * Every step of the x-ray works per channel, but not linearly (xray.cpp: the glow is clipped per channel at 1, so its dense
 * middle is lighter, and the core is added on top), so a channel of the x-ray in any color is interpolated between the
 * patches of the two grays around its value - the test checks it against the x-ray of the game in other colors.
 */

#include "ownerdraw_teammates_preview.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "shared.h"
#include "drawing.h"
#include "picture.h"
#include "text.h"
#include "xray.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_file.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_player.h"
#include "ownerdraw_teammates_preview_scene.h"   // the places measured on the screenshots


#define TEAMMATES_SCENE_FILE    "ui_mp/cod2x_teammates_preview.bmp"
#define TEAMMATES_SCENE_WIDTH   320
#define TEAMMATES_SCENE_HEIGHT  240

// cg_fov 80 at 4:3 is the vertical fov 64.4 degrees
#define TEAMMATES_TAN_HALF_FOV  0.6293f
#define TEAMMATES_UNITS         (240.0f / (TEAMMATES_DEPTH * TEAMMATES_TAN_HALF_FOV))   // units of the screen per world unit

// The british teammate holds a Lee-Enfield (weapons/mp/enfield_mp: killIcon, wideKillIcon 1, displayName)
#define TEAMMATES_MATERIAL_WEAPON   "gfx/icons/hud@enfield.tga"
#define TEAMMATES_WEAPON_DISPLAY_NAME "WEAPON_LEEENFIELD"
#define TEAMMATES_MATERIAL_NATION   "headicon_british"
#define TEAMMATES_PLAYER_NAME       "Player"

// Elements of the head info from the bottom up, like HEAD_NATION_ICON .. HEAD_WEAPON_NAME of head.cpp
enum { TEAMMATES_ELEMENT_NATION_ICON, TEAMMATES_ELEMENT_NAME, TEAMMATES_ELEMENT_WEAPON_ICON, TEAMMATES_ELEMENT_WEAPON_NAME, TEAMMATES_ELEMENTS };

static std::vector<uint8_t> ownerdraw_teammates_preview_source;  // B, G, R, A - 4 bytes per pixel, top row first
static bool ownerdraw_teammates_preview_loaded = false;         // the file was read (also when it is missing)
static picture_t* ownerdraw_teammates_preview_scene = NULL;     // the picture with the x-ray variant in the color
static picture_t* ownerdraw_teammates_preview_wall = NULL;      // its part on the side of the wall
static int ownerdraw_teammates_preview_sceneVariant = -1;       // the variant and the color of the pictures
static uint8_t ownerdraw_teammates_preview_sceneColor[3];

// The columns of the wall
#if TEAMMATES_WALL_LEFT
#define TEAMMATES_WALL_START    0
#define TEAMMATES_WALL_END      TEAMMATES_WALL_X
#else
#define TEAMMATES_WALL_START    TEAMMATES_WALL_X
#define TEAMMATES_WALL_END      TEAMMATES_SCENE_WIDTH
#endif

// The preview while it is drawn
struct teammatesPreview_t {
    float x, y, scale;      // place of the picture in units of the 640x480 screen and its size (1 = 1 unit of the game screen)
    int horzAlign, vertAlign;
    int team;               // the team of the teammate: its x-ray color and the color of its name
};


/** Reads the picture once: a BMP of 32 bits (B, G, R, A), the picture and the patches under it. */
static void ownerdraw_teammates_preview_load()
{
    if (ownerdraw_teammates_preview_loaded)
        return;
    ownerdraw_teammates_preview_loaded = true;

    void* buffer = NULL;
    int size = FS_ReadFile(TEAMMATES_SCENE_FILE, &buffer);
    if (size <= 0 || !buffer)
        return;

    // BITMAPFILEHEADER + BITMAPINFOHEADER, not compressed, the bottom row first
    const uint8_t* data = (const uint8_t*)buffer;
    if (size > 54 && data[0] == 'B' && data[1] == 'M') {
        uint32_t offset;
        int32_t width, height;
        uint16_t bits;
        memcpy(&offset, data + 10, 4);
        memcpy(&width, data + 18, 4);
        memcpy(&height, data + 22, 4);
        memcpy(&bits, data + 28, 2);
        size_t stride = (size_t)width * 4;
        if (bits == 32 && width == TEAMMATES_SCENE_WIDTH && height >= TEAMMATES_SCENE_HEIGHT + TEAMMATES_PATCH_HEIGHT * TEAMMATES_SAMPLES &&
            height <= 1024 && (uint64_t)offset + (uint64_t)stride * height <= (uint64_t)size) {
            ownerdraw_teammates_preview_source.resize(stride * height);
            for (int y = 0; y < height; y++)
                memcpy(&ownerdraw_teammates_preview_source[(size_t)y * stride], data + offset + (size_t)(height - 1 - y) * stride, stride);
        }
    }
    FS_FreeFile(buffer);
}

/**
 * The picture with the x-ray variant in the color (8 bit R, G, B) and its wall part, made again when the variant or the color
 * changes. False without the file.
 */
static bool ownerdraw_teammates_preview_getScene(int variant, const uint8_t* color, picture_t** scene, picture_t** wall)
{
    ownerdraw_teammates_preview_load();
    if (ownerdraw_teammates_preview_source.empty())
        return false;

    if (variant != ownerdraw_teammates_preview_sceneVariant || memcmp(color, ownerdraw_teammates_preview_sceneColor, 3) != 0) {
        const int width = TEAMMATES_SCENE_WIDTH, height = TEAMMATES_SCENE_HEIGHT;
        std::vector<uint8_t> pixels(ownerdraw_teammates_preview_source.begin(), ownerdraw_teammates_preview_source.begin() + (size_t)width * height * 4);

        // The patch of the x-ray over its place: each channel between the patches of the two grays around its value
        if (variant > 0) {
            const int steps = TEAMMATES_SAMPLES - 1;
            const int patchX = (variant - 1) * TEAMMATES_PATCH_WIDTH;
            const uint8_t* rows[3];     // the lower gray of each channel (B, G, R)
            int weights[3];             // the weight of the upper gray, 0 - 255
            for (int c = 0; c < 3; c++) {
                int scaled = color[2 - c] * steps;      // B, G, R - the color is R, G, B
                int sample = scaled / 255 < steps ? scaled / 255 : steps - 1;
                weights[c] = scaled - sample * 255;
                rows[c] = &ownerdraw_teammates_preview_source[(size_t)(height + sample * TEAMMATES_PATCH_HEIGHT) * width * 4];
            }
            const size_t nextSample = (size_t)TEAMMATES_PATCH_HEIGHT * width * 4;
            for (int y = 0; y < TEAMMATES_PATCH_HEIGHT; y++) {
                uint8_t* dst = &pixels[((size_t)(TEAMMATES_PATCH_Y + y) * width + TEAMMATES_PATCH_X) * 4];
                for (int x = 0; x < TEAMMATES_PATCH_WIDTH; x++, dst += 4) {
                    size_t offset = ((size_t)y * width + patchX + x) * 4;
                    for (int c = 0; c < 3; c++) {
                        const uint8_t* low = rows[c] + offset + c;
                        dst[c] = (uint8_t)((low[0] * (255 - weights[c]) + low[nextSample] * weights[c] + 127) / 255);
                    }
                    dst[3] = 255;
                }
            }
        }

        // The wall: the columns on its side of the edge
        const int wallWidth = TEAMMATES_WALL_END - TEAMMATES_WALL_START;
        std::vector<uint8_t> wallPixels((size_t)wallWidth * height * 4);
        for (int y = 0; y < height; y++)
            memcpy(&wallPixels[(size_t)y * wallWidth * 4], &pixels[((size_t)y * width + TEAMMATES_WALL_START) * 4], (size_t)wallWidth * 4);

        // The old pictures are deleted when the render thread is done with them (picture_free)
        picture_free(ownerdraw_teammates_preview_scene);
        picture_free(ownerdraw_teammates_preview_wall);
        ownerdraw_teammates_preview_scene = picture_loadPixels(pixels.data(), width, height);
        ownerdraw_teammates_preview_wall = picture_loadPixels(wallPixels.data(), wallWidth, height);
        ownerdraw_teammates_preview_sceneVariant = variant;
        memcpy(ownerdraw_teammates_preview_sceneColor, color, 3);
    }
    *scene = ownerdraw_teammates_preview_scene;
    *wall = ownerdraw_teammates_preview_wall;
    return *scene && *wall;
}

/** Draws the part of the picture that is on the preview. x, y, w, h are in units of the picture. */
static void ownerdraw_teammates_preview_drawPic(const teammatesPreview_t& preview, float x, float y, float w, float h, const float* color, const void* material)
{
    if (w <= 0.0f || h <= 0.0f || !material)
        return;
    float x0 = x < 0.0f ? 0.0f : x;
    float y0 = y < 0.0f ? 0.0f : y;
    float x1 = x + w > TEAMMATES_SCENE_WIDTH ? TEAMMATES_SCENE_WIDTH : x + w;
    float y1 = y + h > TEAMMATES_SCENE_HEIGHT ? TEAMMATES_SCENE_HEIGHT : y + h;
    if (x1 <= x0 || y1 <= y0)
        return;

    screenRect_t rect = drawing_screenRect(preview.x + x0 * preview.scale, preview.y + y0 * preview.scale,
        (x1 - x0) * preview.scale, (y1 - y0) * preview.scale, preview.horzAlign, preview.vertAlign);
    R_AddCmdDrawStretchPic(rect.x, rect.y, rect.w, rect.h, (x0 - x) / w, (y0 - y) / h, (x1 - x) / w, (y1 - y) / h, color, material);
}

/** Width of the text in units of the picture; scale is the text scale of the game. */
static float ownerdraw_teammates_preview_textWidth(const teammatesPreview_t& preview, const char* text, float scale)
{
    float textScale = scale * preview.scale;
    return (float)UI_TextWidth(text, INT_MAX, UI_GetFontHandle(0, textScale), textScale) / preview.scale;
}

/** Height of a line of the text in units of the picture, like head_draw: the font line is taller than the letters. */
static float ownerdraw_teammates_preview_lineHeight(const teammatesPreview_t& preview, float scale)
{
    float textScale = scale * preview.scale;
    return (float)UI_TextHeight(UI_GetFontHandle(0, textScale), textScale) / preview.scale * 0.75f;
}

/** Draws the text centered at x with the baseline y (units of the picture), only when all of it is on the preview. */
static void ownerdraw_teammates_preview_drawText(const teammatesPreview_t& preview, const char* text, float x, float y, float scale, float* color)
{
    float width = ownerdraw_teammates_preview_textWidth(preview, text, scale);
    x -= width / 2.0f;
    if (x < 0.0f || x + width > TEAMMATES_SCENE_WIDTH || y - 48.0f * scale < 0.0f || y > TEAMMATES_SCENE_HEIGHT)
        return;
    float textScale = scale * preview.scale;
    UI_DrawText(text, INT_MAX, UI_GetFontHandle(0, textScale), preview.x + x * preview.scale, preview.y + y * preview.scale,
        (horizontalAlign_e)preview.horzAlign, (verticalAlign_e)preview.vertAlign, textScale, color, TEXT_STYLE_SHADOWED);
}

/**
 * Radius of a game icon over the head on the screen (units of the picture), the same as head_iconScreenRadius of head.cpp at
 * the distance of the teammate: size + 10 world units scaled by cg_headIconScale, at least cg_headIconMinScreenRadius (also
 * scaled) of the screen height; with cg_constantSizeHeadIcons (size + 10) * 0.0043 of the screen height. 0 = hidden.
 */
static float ownerdraw_teammates_preview_iconRadius(float size)
{
    float scale = ownerdraw_getDvarFloat("cg_headIconScale", 1.0f);
    if (scale <= 0.0f)
        return 0.0f;
    float radius = (size + 10.0f) * scale;
    if (ownerdraw_getDvarFloat("cg_constantSizeHeadIcons", 0.0f) != 0.0f)
        return radius * 0.0043f * 480.0f;
    float part = radius / (2.0f * TEAMMATES_DEPTH * TEAMMATES_TAN_HALF_FOV);
    float minPart = scale * ownerdraw_getDvarFloat("cg_headIconMinScreenRadius", 0.02f);
    return (part > minPart ? part : minPart) * 480.0f;
}

/**
 * The head info like head_draw: from the head point up the nation icon, the name, the weapon icon and the weapon name. Every
 * element that is on has its place; only the elements with the value draw (1 = only when visible, 2 = through walls).
 */
static void ownerdraw_teammates_preview_drawHeadInfo(const teammatesPreview_t& preview, const int* values, int draw)
{
    float scale = 0.2f * ownerdraw_getDvarFloat("cg_headNameScale", 1.0f);
    float lineHeight = ownerdraw_teammates_preview_lineHeight(preview, scale);
    float iconHeight = ownerdraw_teammates_preview_lineHeight(preview, 0.2f) * 2.4f * ownerdraw_getDvarFloat("cg_headWeaponIconScale", 1.0f);
    const float alpha = 0.85f;  // of the icons and the weapon name
    vec4_t iconColor = { 1.0f, 1.0f, 1.0f, alpha };

    float x = TEAMMATES_POINT_X;
    float y = TEAMMATES_POINT_Y - ownerdraw_getDvarFloat("cg_headOffset", 0.0f) * TEAMMATES_UNITS;

    // Nation icon of the game, the same size as the game draws it
    float nationHeight = ownerdraw_teammates_preview_iconRadius(ownerdraw_getDvarFloat("cg_scriptIconSize", 0.0f)) * 2.0f;
    if (values[TEAMMATES_ELEMENT_NATION_ICON] && nationHeight > 0.0f) {
        if (values[TEAMMATES_ELEMENT_NATION_ICON] == draw)
            ownerdraw_teammates_preview_drawPic(preview, x - nationHeight / 2.0f, y - nationHeight, nationHeight, nationHeight, iconColor,
                CG_RegisterMaterialNoMip(TEAMMATES_MATERIAL_NATION, MATERIAL_TYPE_DEFAULT));
        y -= nationHeight + 2.0f;
    }

    // Player name in the team color, the same as the x-ray (head_draw)
    if (values[TEAMMATES_ELEMENT_NAME]) {
        if (values[TEAMMATES_ELEMENT_NAME] == draw) {
            vec4_t teamColor;
            xray_getTeamColor(preview.team, teamColor);
            ownerdraw_teammates_preview_drawText(preview, TEAMMATES_PLAYER_NAME, x, y, scale, teamColor);
        }
        y -= lineHeight + 1.0f;
    }

    // The killfeed icon of the weapon, wide
    if (values[TEAMMATES_ELEMENT_WEAPON_ICON] && iconHeight > 0.0f) {
        float iconWidth = iconHeight * 2.0f;
        if (values[TEAMMATES_ELEMENT_WEAPON_ICON] == draw)
            ownerdraw_teammates_preview_drawPic(preview, x - iconWidth / 2.0f, y - iconHeight, iconWidth, iconHeight, iconColor,
                CG_RegisterMaterialNoMip(TEAMMATES_MATERIAL_WEAPON, MATERIAL_TYPE_DEFAULT));
        y -= iconHeight + 1.0f;
    }

    // Weapon name
    if (values[TEAMMATES_ELEMENT_WEAPON_NAME] == draw) {
        char name[64];
        strip_text_codes(SEH_LocalizeTextMessage(TEAMMATES_WEAPON_DISPLAY_NAME, "weapon name", 0), name, sizeof(name));
        ownerdraw_teammates_preview_drawText(preview, name, x, y, scale * 0.8f, iconColor);
    }
}

/** Menu item with the preview of the teammates settings (ownerdraw 407). */
void ownerdraw_teammates_preview_draw(const ownerDraw_t& draw)
{
    // The biggest picture in the rect of the item, centered
    teammatesPreview_t preview;
    preview.scale = draw.w / TEAMMATES_SCENE_WIDTH < draw.h / TEAMMATES_SCENE_HEIGHT ? draw.w / TEAMMATES_SCENE_WIDTH : draw.h / TEAMMATES_SCENE_HEIGHT;
    preview.x = draw.x + (draw.w - TEAMMATES_SCENE_WIDTH * preview.scale) / 2.0f;
    preview.y = draw.y + (draw.h - TEAMMATES_SCENE_HEIGHT * preview.scale) / 2.0f;
    preview.horzAlign = draw.horzAlign;
    preview.vertAlign = draw.vertAlign;
    // The allies, the axis while the row of their x-ray color was the last one hovered (ui_options_cvar, also while its
    // color picker is open)
    preview.team = strcmp(Dvar_GetString("ui_options_cvar"), "cg_xrayColorAxis") == 0 ? TEAM_AXIS : TEAM_ALLIES;

    // The settings of the open page (public, match or spectator) and of the state: a playing player has no x-ray (like CS:GO)
    const char* section = Dvar_GetString("ui_options_section");
    bool settings = strcmp(section, "options_interface_teammates_settings") == 0;
    bool demo = strcmp(section, "options_interface_teammates_demo") == 0;
    bool spectator = demo || strcmp(section, "options_interface_teammates_spectator") == 0;    // sees everybody, with x-ray
    bool match = strcmp(section, "options_interface_teammates_match") == 0;
    bool dead = strcmp(Dvar_GetString("ui_options_previewShown"), "5") == 0;
    const char* all = demo ? "Demo" : "Spectator";
    const char* state = spectator ? all : (dead ? (match ? "DeadMatch" : "Dead") : (match ? "AliveMatch" : "Alive"));
    static const char* elements[TEAMMATES_ELEMENTS] = { "cg_headNationIcon", "cg_headName", "cg_headWeaponIcon", "cg_headWeaponName" };
    int values[TEAMMATES_ELEMENTS];
    int variant = 0;
    if (settings) {
        // The page of the colors and the sizes: everything they change is shown - the glow, the icons and the name
        static const int everything[TEAMMATES_ELEMENTS] = { 2, 2, 2, 0 };
        memcpy(values, everything, sizeof(values));
        variant = 3;
    } else {
        for (int e = 0; e < TEAMMATES_ELEMENTS; e++) {
            char name[64];
            snprintf(name, sizeof(name), "%s%s", elements[e], state);
            values[e] = (int)ownerdraw_getDvarFloat(name, 0.0f);
        }
        if (dead || spectator) {
            const char* xrayState = spectator ? all : (match ? "DeadMatch" : "Dead");
            char name[64];
            snprintf(name, sizeof(name), "cg_xray%s", xrayState);
            int style = (int)ownerdraw_getDvarFloat(name, 0.0f);     // 1 = outline, 2 = glow
            snprintf(name, sizeof(name), "cg_xrayVisible%s", xrayState);
            bool visibleParts = ownerdraw_getDvarFloat(name, 0.0f) != 0.0f;
            if (style == 1 || style == 2)
                variant = (style - 1) * 2 + (visibleParts ? 2 : 1);
        }
    }

    // The x-ray color of the teammate (cg_xrayColorAllies / Axis, else the team color)
    vec4_t xrayColor;
    xray_getTeamColor(preview.team, xrayColor);
    uint8_t color[3];
    for (int c = 0; c < 3; c++) {
        float value = xrayColor[c] < 0.0f ? 0.0f : (xrayColor[c] > 1.0f ? 1.0f : xrayColor[c]);
        color[c] = (uint8_t)(value * 255.0f + 0.5f);
    }

    picture_t* scene = NULL;
    picture_t* wall = NULL;
    if (!ownerdraw_teammates_preview_getScene(variant, color, &scene, &wall)) {
        vec4_t background = { 0.27f, 0.26f, 0.20f, 1.0f };
        ownerdraw_teammates_preview_drawPic(preview, 0.0f, 0.0f, TEAMMATES_SCENE_WIDTH, TEAMMATES_SCENE_HEIGHT, background, shaderWhite);
        ownerdraw_teammates_preview_drawHeadInfo(preview, values, 1);
        ownerdraw_teammates_preview_drawHeadInfo(preview, values, 2);
        return;
    }
    picture_draw(scene, preview.x, preview.y, TEAMMATES_SCENE_WIDTH * preview.scale, TEAMMATES_SCENE_HEIGHT * preview.scale, preview.horzAlign, preview.vertAlign);

    // Only when visible: under the wall. The nation icon alone is the 3D icon of the game (head_getInfo: gameNationIcon), centered
    // 21 world units over the head and hidden by the wall too.
    if (values[TEAMMATES_ELEMENT_NATION_ICON] == 1 && !values[TEAMMATES_ELEMENT_NAME] && !values[TEAMMATES_ELEMENT_WEAPON_ICON] && !values[TEAMMATES_ELEMENT_WEAPON_NAME]) {
        float radius = ownerdraw_teammates_preview_iconRadius(ownerdraw_getDvarFloat("cg_scriptIconSize", 0.0f));
        float headY = TEAMMATES_POINT_Y + 10.0f * TEAMMATES_UNITS;
        float y = headY - (21.0f + ownerdraw_getDvarFloat("cg_headOffset", 0.0f)) * TEAMMATES_UNITS;
        ownerdraw_teammates_preview_drawPic(preview, TEAMMATES_POINT_X - radius, y - radius, radius * 2.0f, radius * 2.0f, colWhite,
            CG_RegisterMaterialNoMip(TEAMMATES_MATERIAL_NATION, MATERIAL_TYPE_DEFAULT));
    } else {
        ownerdraw_teammates_preview_drawHeadInfo(preview, values, 1);
    }
    picture_draw(wall, preview.x + TEAMMATES_WALL_START * preview.scale, preview.y, (TEAMMATES_WALL_END - TEAMMATES_WALL_START) * preview.scale,
        TEAMMATES_SCENE_HEIGHT * preview.scale, preview.horzAlign, preview.vertAlign);

    // Through walls: over the wall
    ownerdraw_teammates_preview_drawHeadInfo(preview, values, 2);

    // Frame around the picture
    vec4_t frameColor = { 0.8f, 0.8f, 0.8f, 0.6f };
    float line = 1.0f / preview.scale;
    ownerdraw_teammates_preview_drawPic(preview, 0.0f, 0.0f, TEAMMATES_SCENE_WIDTH, line, frameColor, shaderWhite);
    ownerdraw_teammates_preview_drawPic(preview, 0.0f, TEAMMATES_SCENE_HEIGHT - line, TEAMMATES_SCENE_WIDTH, line, frameColor, shaderWhite);
    ownerdraw_teammates_preview_drawPic(preview, 0.0f, 0.0f, line, TEAMMATES_SCENE_HEIGHT, frameColor, shaderWhite);
    ownerdraw_teammates_preview_drawPic(preview, TEAMMATES_SCENE_WIDTH - line, 0.0f, line, TEAMMATES_SCENE_HEIGHT, frameColor, shaderWhite);
}
