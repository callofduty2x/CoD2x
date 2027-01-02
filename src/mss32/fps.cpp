/*
 * FPS counter of the game (cg_drawFPS): a mode with just the number, a position and a size.
 *
 * Vanilla draws the counter as a development text of cgame (CG_DrawUpperRight): "125fps(118-131,2)" - the average of the
 * last 32 frames, the slowest and the fastest of them and their deviation - in "fonts/bigDevFont", right aligned to the
 * right top corner of the screen. CoD2x draws the text itself:
 *
 *   cg_drawFPS Number                 new mode (4): just the average, "125"
 *   cg_drawFPS NumberMin              new mode (5): the average and the lowest average of the last second, "125fps(98)" -
 *                                     how far the FPS dropped
 *   cg_drawFPSPositionX / Y           the right top corner of the text in units of the 640x480 screen (640 0 = vanilla,
 *                                     the left part of a screen wider than 4:3 has a negative X)
 *   cg_drawFPSScale                   size of the text (1 = vanilla)
 *
 * The modes Simple, Number and NumberMin are drawn here with the font of the game, at the end of each frame - over the HUD,
 * the menus and the console, also in the menus out of a match, not on the loading screen of a map. The frames are timed by us (cgame times them only in a match).
 * Verbose and Time (the counter with the statistics of the renderer under it) are drawn by the game like before, at their place.
 */

#include "fps.h"

#include <float.h>
#include <limits.h>
#include <string.h>

#include "shared.h"
#include "drawing.h"
#include "font.h"
#include "renderer.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"


#define FPS_FRAMES                  32

// Names of cg_drawFPS: the ones of the game, Number and NumberMin
static const char* fps_modeNames[] = { "Off", "Simple", "Verbose", "Time", "Number", "NumberMin", NULL };

// Lowest number of the counter of NumberMin: the lowest one of each part of a second (GetTickCount / FPS_MIN_PART_MS) of the
// last FPS_MIN_PARTS parts - the last 0.9 - 1 second
#define FPS_MIN_PART_MS             100
#define FPS_MIN_PARTS               10
static int fps_minOfPart[FPS_MIN_PARTS];
static DWORD fps_minParts[FPS_MIN_PARTS];           // the part of each slot; a slot of an older part is not counted
static bool fps_minValid = false;

static dvar_t* fps_drawFPS = NULL;    // cg_drawFPS, the same dvar cgame registers later (its pointer at 0x014b5bcc)
static dvar_t* cg_drawFPSPositionX = NULL;
static dvar_t* cg_drawFPSPositionY = NULL;
static dvar_t* cg_drawFPSScale = NULL;


int fps_getMode()
{
    return fps_drawFPS ? fps_drawFPS->value.integer : FPS_MODE_OFF;
}

/** True for the modes CoD2x draws at the end of the frame (Simple, Number, NumberMin), the game draws the others. */
static bool fps_isDrawnAtEndFrame(int mode)
{
    return mode == FPS_MODE_SIMPLE || mode == FPS_MODE_NUMBER || mode == FPS_MODE_NUMBER_MIN;
}

// Adds the number of this frame and returns the lowest number of the last FPS_MIN_PARTS parts (the current one included)
static int fps_updateMin(int fps)
{
    DWORD part = GetTickCount() / FPS_MIN_PART_MS;
    int slot = (int)(part % FPS_MIN_PARTS);
    if (!fps_minValid || fps_minParts[slot] != part) {
        if (!fps_minValid) {
            for (int i = 0; i < FPS_MIN_PARTS; i++)
                fps_minParts[i] = 0;
            fps_minValid = true;
        }
        fps_minParts[slot] = part;
        fps_minOfPart[slot] = fps;
    } else if (fps < fps_minOfPart[slot]) {
        fps_minOfPart[slot] = fps;
    }

    int lowest = fps;
    for (int i = 0; i < FPS_MIN_PARTS; i++) {
        if (part - fps_minParts[i] < FPS_MIN_PARTS && fps_minOfPart[i] < lowest)
            lowest = fps_minOfPart[i];
    }
    return lowest;
}

void fps_drawString(int mode, int fps, int fpsMin, int fpsMax, int deviation, float originX, float originY, float unitX, float unitY)
{
    fontHandle_t* font = font_getDevFont();
    if (!font)
        return;

    char text[64];
    if (mode == FPS_MODE_NUMBER)
        snprintf(text, sizeof(text), "%i", fps);
    else if (mode == FPS_MODE_NUMBER_MIN)
        snprintf(text, sizeof(text), "%ifps(%i)", fps, fpsMin);
    else
        snprintf(text, sizeof(text), "%ifps(%i-%i,%i)", fps, fpsMin, fpsMax, deviation);

    // CG_DrawDevString (the renderer functions of gfx_funcs): the text ends at the right side and its baseline is its height under the top; the font is scaled
    // like the 640x480 screen
    static const vec4_t color = { 1.0f, 1.0f, 1.0f, 0.75f }; // colorWhiteFaded
    float scale = cg_drawFPSScale->value.decimal;
    float width = (float)gfx_funcs_R_TextWidth(text, 0, font) * scale;
    float height = (float)gfx_funcs_R_TextHeight(font) * scale;

    gfx_funcs_R_DrawText(text, INT_MAX, font,
        originX + (cg_drawFPSPositionX->value.decimal - width) * unitX,
        originY + (cg_drawFPSPositionY->value.decimal + height) * unitY,
        unitX * scale, unitY * scale, color, 0);
}

// Times of the last FPS_FRAMES frames in milliseconds, measured at the end of each frame (also in the menus out of a match):
// exact for Number and NumberMin, in whole milliseconds of a millisecond clock for Simple - like the game measures them, so Simple
// shows the numbers of the original counter (the slowest and the fastest frame are 1000 / whole milliseconds: 200, 250, 333...)
static float fps_frameTimes[FPS_FRAMES];
static float fps_frameTimesMs[FPS_FRAMES];
static int fps_frameIndex = 0;
static int fps_frameCount = 0;
static long long fps_lastFrame;

// Called before the frontend R_EndFrame (after the HUD, the menus and the console): the counter of the modes Simple, Number and
// NumberMin over everything, in a match and in the menus
static void fps_endFrame()
{
    long long now = qpc_getTicks();
    if (fps_lastFrame != 0) {
        fps_frameTimes[fps_frameIndex] = (float)qpc_ticksToMsecPrecise(now - fps_lastFrame);
        // Whole milliseconds of the two times, like the game clock counts them
        fps_frameTimesMs[fps_frameIndex] = (float)(qpc_ticksToMsec(now) - qpc_ticksToMsec(fps_lastFrame));
        fps_frameIndex = (fps_frameIndex + 1) % FPS_FRAMES;
        if (fps_frameCount < FPS_FRAMES)
            fps_frameCount++;
    }
    fps_lastFrame = now;

    // Not on the loading screen of a map (connecting .. primed, UI_DrawConnectScreen). Its long frames are forgotten, the counter
    // starts again with the frames of the match.
    if (clientState >= CLIENT_STATE_CONNECTING && clientState < CLIENT_STATE_ACTIVE) {
        fps_frameCount = 0;
        fps_minValid = false;
        return;
    }

    int mode = fps_getMode();
    if (mode != FPS_MODE_NUMBER_MIN)
        fps_minValid = false; // the lowest number starts again when the mode is turned on
    if (!fps_isDrawnAtEndFrame(mode))
        return;
    if (fps_frameCount < FPS_FRAMES || !cg_drawFPSScale)
        return;

    // Like CG_DrawUpperRight: the average of the frames, the slowest and the fastest one and the average deviation
    const float* times = mode == FPS_MODE_SIMPLE ? fps_frameTimesMs : fps_frameTimes;
    float sum = 0.0f, shortest = FLT_MAX, longest = 0.0f;
    for (int i = 0; i < FPS_FRAMES; i++) {
        float time = times[i];
        sum += time;
        if (time < shortest) shortest = time;
        if (time > longest) longest = time;
    }
    float average = sum / (float)FPS_FRAMES;
    float deviation = 0.0f;
    for (int i = 0; i < FPS_FRAMES; i++) {
        float difference = times[i] - average;
        deviation += difference < 0.0f ? -difference : difference;
    }
    float least = mode == FPS_MODE_SIMPLE ? 1.0f : 0.001f; // like the game: a frame of 0 milliseconds as 1
    if (average < least / (float)FPS_FRAMES) average = least / (float)FPS_FRAMES;
    if (shortest < least) shortest = least;
    if (longest < least) longest = least;

    int fps = (int)(1000.0f / average + 0.5f);
    int fpsMin = mode == FPS_MODE_NUMBER_MIN ? fps_updateMin(fps) : (int)(1000.0f / longest + 0.5f);

    // Like the game: relative to the right top corner of the viewable screen
    screenRect_t unit = drawing_screenRect(-640.0f, 0.0f, 1.0f, 1.0f, HORIZONTAL_ALIGN_RIGHT, VERTICAL_ALIGN_TOP);
    fps_drawString(mode, fps, fpsMin, (int)(1000.0f / shortest + 0.5f), (int)(deviation / (float)FPS_FRAMES + 0.5f),
        unit.x, unit.y, unit.w, unit.h);
}

// 004c7710    int32_t CG_DrawFPS(int32_t arg1 @ ecx)
// Called by CG_Draw2D every frame: the snapshot text (cg_drawSnapshot) and the FPS counter (cg_drawFPS, CG_DrawUpperRight).
// The name is ours, the function has none.
static void CG_DrawFPS(int32_t arg1)
{
    // CoD2x: the modes Simple, Number and NumberMin are drawn at the end of the frame (fps_endFrame), the game does not draw its counter then
    int mode = fps_getMode();
    bool own = fps_isDrawnAtEndFrame(mode);
    if (own)
        fps_drawFPS->value.integer = FPS_MODE_OFF;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004c7710, 0, ECX(arg1));

    // CoD2x: the mode back
    if (own)
        fps_drawFPS->value.integer = mode;
    // CoD2x: End
}

static void CG_DrawFPS_Win32()
{
    int32_t arg1;
    ASM( movr, arg1, "ecx" );

    CG_DrawFPS(arg1);
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void fps_init()
{
    enum dvarFlags_e flags = (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET);
    // From the right edge of the screen, 640 is the edge: the left part of a wide screen is under 0
    cg_drawFPSPositionX = Dvar_RegisterFloat("cg_drawFPSPositionX", 640.0f, 640.0f - DRAWING_MAX_SCREEN_WIDTH, 640.0f, flags);
    cg_drawFPSPositionY = Dvar_RegisterFloat("cg_drawFPSPositionY", 0.0f, 0.0f, 480.0f, flags);
    cg_drawFPSScale = Dvar_RegisterFloat("cg_drawFPSScale", 1.0f, 0.25f, 4.0f, flags);

    // cg_drawFPS is registered by cgame (CG_RegisterDvars 0x004be007: enum, default "Off", these flags) at the first map load
    // only - until then it is a string dvar made by "seta cg_drawFPS Simple" of the config, which Dvar_GetInt reads as
    // atol("Simple") = 0 (Off). Registered here the same way (the names of fps_patch), so it is an enum also in the menus
    // before the first map: the config is executed before this (Com_Init before CL_Init), Dvar_RegisterEnum converts its
    // text by the names; a later seta sets the enum by its name, the registration of cgame keeps the value.
    fps_drawFPS = Dvar_RegisterEnum("cg_drawFPS", fps_modeNames, FPS_MODE_OFF, flags);

    renderer_addEndFrameCallback(fps_endFrame);
}

/** Called before the entry point is called. Used to patch the memory. */
void fps_patch()
{
    patch_call(0x004cbde7, (unsigned int)CG_DrawFPS_Win32); // CG_Draw2D

    // CG_RegisterDvars: Dvar_RegisterEnum("cg_drawFPS", cg_drawFpsNames, ...) with our names
    patch_int32(0x004be002 + 1, (int32_t)fps_modeNames);
}
