/*
 * Color of the crosshair.
 *
 * Vanilla: the crosshair of a weapon (the 4 side pieces of the reticle and its center, 004c9500 - and the crosshair of a
 * locked view, 004c8da0) gets its color from 004c8d50: white, green with the pm_flags bit 0x100000, the opacity
 * cg_crosshairAlpha. The spread makes it more transparent later (004c91e0, at least cg_crosshairAlphaMin).
 *
 * CoD2x: the white is the color cg_crosshairColor of the player ("r g b", 0 .. 1, saved in the config; Options - Interface -
 * HUD has a color picker and the preview shows the crosshair). The green stays.
 */

#include "crosshair.h"

#include <stdio.h>
#include <stdlib.h>

#include "shared.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"


#define cg_crosshairAlpha   (*((dvar_t**)0x014c3668))     // registered by cgame (CG_RegisterDvars)

static dvar_t* cg_crosshairColor = NULL;    // "r g b" 0 .. 1, the color of the crosshair instead of white


/** The color of the crosshair: cg_crosshairColor (white when it is empty or not a color) and cg_crosshairAlpha. */
void crosshair_getColor(float* rgba)
{
    rgba[0] = rgba[1] = rgba[2] = 1.0f;
    if (cg_crosshairColor && cg_crosshairColor->value.string) {
        float rgb[3];
        if (sscanf(cg_crosshairColor->value.string, "%f %f %f", &rgb[0], &rgb[1], &rgb[2]) == 3) {
            for (int i = 0; i < 3; i++)
                rgba[i] = rgb[i] < 0.0f ? 0.0f : rgb[i] > 1.0f ? 1.0f : rgb[i];
        }
    }
    // Before the first match cgame has not registered cg_crosshairAlpha yet: a text of the config, or missing (1)
    rgba[3] = 1.0f;
    dvar_t* alpha = cg_crosshairAlpha ? cg_crosshairAlpha : Dvar_GetDvarByName("cg_crosshairAlpha");
    if (alpha && alpha->type == DVAR_TYPE_FLOAT)
        rgba[3] = alpha->value.decimal;
    else if (alpha && alpha->type == DVAR_TYPE_STRING && alpha->value.string && alpha->value.string[0])
        rgba[3] = (float)atof(alpha->value.string);
}

/** Color of the crosshair, alpha = how much the crosshair is shown (1 - the fade of aiming down the sights). */
// 004c8d50    void CG_GetCrosshairColor(float* color @ eax, float alpha)
static void crosshair_setColor(float* color, float alpha)
{
    if (cg.predictedPlayerState.pm_flags & 0x100000) {
        // Vanilla: green
        color[0] = 0.25f;
        color[1] = 1.0f;
        color[2] = 0.25f;
    } else {
        crosshair_getColor(color);
    }
    color[3] = alpha * cg_crosshairAlpha->value.decimal;
}

static void crosshair_setColor_Win32(float alpha)
{
    float* color;
    int32_t weaponIndex;
    ASM( movr, color, "eax" );
    ASM( movr, weaponIndex, "edx" );

    crosshair_setColor(color, alpha);

    // The original function changes only eax and ecx and the compiler of the game counted on it: the crosshair of a
    // locked view (004c8da0) holds the weapon index in edx over the call and reads bg_weaponDefs[edx] right after it.
    // Without this the game crashed at 004c8e2a when that crosshair was drawn.
    ASM( mov, "edx", weaponIndex );
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void crosshair_init()
{
    cg_crosshairColor = Dvar_RegisterString("cg_crosshairColor", "1 1 1", (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
}

/** Called before the entry point is called. Used to patch the memory. */
void crosshair_patch()
{
    patch_call(0x004c95d7, (unsigned int)crosshair_setColor_Win32);  // the crosshair of the weapon (004c9500)
    patch_call(0x004c8e1e, (unsigned int)crosshair_setColor_Win32);  // the crosshair of a locked view (004c8da0)
}
