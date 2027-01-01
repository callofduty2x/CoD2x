/*
 * Sliders (ITEM_TYPE_SLIDER) and their value fields (ITEM_TYPE_DECIMALFIELD) of the menus for cvars that are not one
 * float number.
 *
 * Vanilla: the slider and the value field work with a float cvar. The thumb of a slider of an integer, bool or enum cvar
 * reads the number as a pointer to a text (a crash), the value field shows nothing. A cvar with more numbers
 * (cg_hudChatPosition "5 150") can not be set by a slider at all.
 *
 * CoD2x: the name of the cvar of these items ("dvarfloat" of a menu file) can be
 *
 *   "cg_hudChatPosition[1]"     one number of a cvar with 2 - 4 numbers, counted from 0
 *   "cg_chatTime/1000"          the value of the cvar divided by the number (milliseconds shown as seconds)
 *   "cg_chatTime"               an integer, bool or enum cvar: works like a float one
 *   "1-r_lodScale"              the number minus the value of the cvar: a slider in the other direction (r_lodScale 1 =
 *                               the models of the game, 0 = the best ones: the slider shows 0 - 1, more detail to the right)
 * The forms can be combined: "1-name[index]/divisor" is (1 - the number) / divisor.
 *
 * The engine functions the slider and the value field read and set their cvar with are replaced at their call sites
 * (menu_dvar_patch). An item that reads the cvar itself gets the number as a float cvar that is not registered
 * (menu_dvar_floatDvar), a new value is written into the real cvar.
 */

#include "menu_dvar.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "../shared/cod2_dvars.h"


// The number of a cvar a menu item works with
struct menuDvarNumber_t {
    dvar_t* dvar;       // the cvar, NULL when it does not exist or does not have the number
    int index;          // which number of a cvar with more numbers, -1 = the cvar is one number
    float divisor;      // the item works with the value of the cvar divided by this
    bool reversed;      // the item works with offset minus the value of the cvar (before the divisor)
    float offset;
};

// The float cvar given to the item instead of the real one (valid until the next item asks) and the number it stands for
static dvar_t menu_dvar_floatDvar;
static menuDvarNumber_t menu_dvar_floatDvarNumber;


/** How many numbers the cvar has, 0 when it is not a number. */
static int menu_dvar_getNumberCount(const dvar_t* dvar)
{
    switch (dvar->type) {
        case DVAR_TYPE_BOOL:
        case DVAR_TYPE_FLOAT:
        case DVAR_TYPE_INT:
        case DVAR_TYPE_ENUM:    return 1;
        case DVAR_TYPE_VEC2:    return 2;
        case DVAR_TYPE_VEC3:    return 3;
        case DVAR_TYPE_VEC4:    return 4;
        default:                return 0;
    }
}

/**
 * Reads the cvar name of a menu item ("name", "name[index]", "name/divisor", "name[index]/divisor", "offset-name...").
 * Returns true when the item is handled by CoD2x: the name has an offset, an index or a divisor, or the cvar is an integer, bool or
 * enum. A float or text cvar with a plain name, and a plain name without a cvar, is left to the game (false).
 */
static bool menu_dvar_parseName(const char* name, menuDvarNumber_t* number)
{
    number->dvar = NULL;
    number->index = -1;
    number->divisor = 1.0f;
    number->reversed = false;
    number->offset = 0.0f;
    if (!name)
        return false;

    // "<offset>-name": a cvar name does not start with a digit
    if ((name[0] >= '0' && name[0] <= '9') || name[0] == '.') {
        char* end;
        float offset = strtof(name, &end);
        if (*end == '-' && end[1]) {
            number->reversed = true;
            number->offset = offset;
            name = end + 1;
        }
    }

    // Plain name
    size_t nameLength = strcspn(name, "[/");
    if (!name[nameLength] && !number->reversed) {
        dvar_t* dvar = Dvar_GetDvarByName(name);
        if (!dvar || (dvar->type != DVAR_TYPE_INT && dvar->type != DVAR_TYPE_BOOL && dvar->type != DVAR_TYPE_ENUM))
            return false;
        number->dvar = dvar;
        return true;
    }

    // Name with an index and / or a divisor
    const char* suffix = name + nameLength;
    if (*suffix == '[') {
        number->index = atoi(suffix + 1);
        suffix += strcspn(suffix, "/");
    }
    if (*suffix == '/') {
        float divisor = (float)atof(suffix + 1);
        if (divisor != 0.0f)
            number->divisor = divisor;
    }

    char dvarName[128];
    if (nameLength >= sizeof(dvarName))
        return true;
    memcpy(dvarName, name, nameLength);
    dvarName[nameLength] = '\0';

    dvar_t* dvar = Dvar_GetDvarByName(dvarName);
    if (!dvar)
        return true;

    // An index needs a cvar with more numbers, no index a cvar of one number
    int count = menu_dvar_getNumberCount(dvar);
    if (number->index < 0 ? count == 1 : (count > 1 && number->index < count))
        number->dvar = dvar;
    return true;
}

/** The number the item works with, 0 without the cvar. */
static float menu_dvar_getValue(const menuDvarNumber_t* number)
{
    const dvar_t* dvar = number->dvar;
    if (!dvar)
        return 0.0f;

    float value;
    switch (dvar->type) {
        case DVAR_TYPE_BOOL:    value = dvar->value.boolean ? 1.0f : 0.0f; break;
        case DVAR_TYPE_FLOAT:   value = dvar->value.decimal; break;
        case DVAR_TYPE_INT:
        case DVAR_TYPE_ENUM:    value = (float)dvar->value.integer; break;
        default:                value = dvar->value.vec4[number->index]; break; // the numbers of vec2, vec3 and vec4
    }
    if (number->reversed)
        value = number->offset - value;
    return value / number->divisor;
}

/** The value of the cvar for a number of the item, the reverse of menu_dvar_getValue. */
static float menu_dvar_toCvarValue(const menuDvarNumber_t* number, float value)
{
    value *= number->divisor;
    return number->reversed ? number->offset - value : value;
}

/** Sets the value into the cvar (into its number the item works with); nothing without the cvar. */
static void menu_dvar_setCvarValue(const menuDvarNumber_t* number, float value)
{
    dvar_t* dvar = number->dvar;
    if (!dvar)
        return;

    char text[128];
    switch (dvar->type) {
        case DVAR_TYPE_FLOAT:
            snprintf(text, sizeof(text), "%g", value);
            break;
        case DVAR_TYPE_BOOL:
        case DVAR_TYPE_INT:
        case DVAR_TYPE_ENUM:
            snprintf(text, sizeof(text), "%d", (int)floorf(value + 0.5f));
            break;
        default: { // vec2, vec3, vec4: the other numbers stay
            int count = menu_dvar_getNumberCount(dvar);
            int length = 0;
            for (int i = 0; i < count && length < (int)sizeof(text); i++)
                length += snprintf(text + length, sizeof(text) - length, i ? " %g" : "%g", i == number->index ? value : dvar->value.vec4[i]);
            break;
        }
    }

    Dvar_SetFromStringFromSource(dvar, text, 0);
}

/** Sets the number of the item (a text, like the game sets the cvar of a slider) into its cvar; nothing without the cvar. */
static void menu_dvar_setValue(const menuDvarNumber_t* number, const char* string)
{
    menu_dvar_setCvarValue(number, menu_dvar_toCvarValue(number, (float)atof(string)));
}

/**
 * The cvar of the name of a menu item in any of its forms ("name", "name[1]", "name/1000", "1-name") and which of its numbers
 * the item works with: index -1 = the whole cvar. NULL when the cvar does not exist or does not have the number.
 */
dvar_t* menu_dvar_getCvar(const char* name, int* index)
{
    menuDvarNumber_t number;
    *index = -1;
    if (!menu_dvar_parseName(name, &number))
        return name ? Dvar_GetDvarByName(name) : NULL;     // a plain float or text cvar
    *index = number.index;
    return number.dvar;
}


/**
 * Called instead of Dvar_GetDvarByName by the slider (place of the thumb, click and drag) and the value field: the
 * number of the item as a float cvar.
 */
// 004373a0    struct dvar_s* Dvar_GetDvarByName(char* name)
static dvar_t* menu_dvar_getDvarByName(const char* name)
{
    menuDvarNumber_t number;
    if (!menu_dvar_parseName(name, &number))
        return Dvar_GetDvarByName(name);

    menu_dvar_floatDvarNumber = number;
    memset(&menu_dvar_floatDvar, 0, sizeof(menu_dvar_floatDvar));
    menu_dvar_floatDvar.name = name;
    menu_dvar_floatDvar.type = DVAR_TYPE_FLOAT;
    menu_dvar_floatDvar.value.decimal = menu_dvar_getValue(&number);
    return &menu_dvar_floatDvar;
}

/**
 * Called instead of Dvar_SetFromStringFromSource by the slider, with the value of the place the player clicked or dragged
 * the thumb to: the float cvar the slider got from menu_dvar_getDvarByName sets the number into the real cvar.
 */
// 00438cf0    int32_t Dvar_SetFromStringFromSource(struct dvar_s* dvar @ esi, char* string, int32_t source)
static void menu_dvar_setFromStringFromSource(dvar_t* dvar, const char* string, int32_t source)
{
    if (dvar == &menu_dvar_floatDvar)
        menu_dvar_setValue(&menu_dvar_floatDvarNumber, string);
    else
        Dvar_SetFromStringFromSource(dvar, string, source);
}

static void menu_dvar_setFromStringFromSource_Win32(const char* string, int32_t source)
{
    dvar_t* dvar;
    ASM( movr, dvar, "esi" );

    menu_dvar_setFromStringFromSource(dvar, string, source);
}

/**
 * The number of the item as a text. Called instead of Dvar_GetValue_String_Safe by the slider (arrow keys), and for the value
 * that is typed (editfield_number.cpp).
 */
// 004375f0    char* Dvar_GetValue_String_Safe(char* name)
const char* menu_dvar_getValueStringSafe(const char* name)
{
    menuDvarNumber_t number;
    if (!menu_dvar_parseName(name, &number))
        return Dvar_GetValue_String_Safe(name);

    static char text[32];
    snprintf(text, sizeof(text), "%g", menu_dvar_getValue(&number));
    return text;
}

/** Called instead of Dvar_SetFromStringByName by the slider (arrow keys): the number of the item is set into its cvar. */
// 00439150    struct dvar_s* Dvar_SetFromStringByName(char* name, char* string)
static void menu_dvar_setFromStringByName(const char* name, const char* string)
{
    menuDvarNumber_t number;
    if (!menu_dvar_parseName(name, &number))
        Dvar_SetFromStringByName(name, string);
    else
        menu_dvar_setValue(&number, string);
}


/**
 * Sets a number the player typed into the cvar of the menu item. A number out of the limits of the cvar (not of the slider:
 * sensitivity 0.5 can be typed, its slider starts at 1) is set to the nearest allowed one, the game would refuse it.
 */
void menu_dvar_setTypedValue(const char* name, float value)
{
    menuDvarNumber_t number;
    if (!menu_dvar_parseName(name, &number))
        number.dvar = name ? Dvar_GetDvarByName(name) : NULL;   // a plain float cvar
    const dvar_t* dvar = number.dvar;
    if (!dvar)
        return;

    float min, max;
    switch (dvar->type) {
        case DVAR_TYPE_BOOL:    min = 0.0f; max = 1.0f; break;
        case DVAR_TYPE_INT:     min = (float)dvar->limits.integer.min; max = (float)dvar->limits.integer.max; break;
        case DVAR_TYPE_ENUM:    min = 0.0f; max = (float)(dvar->limits.enumeration.stringCount - 1); break;
        case DVAR_TYPE_FLOAT:
        case DVAR_TYPE_VEC2:
        case DVAR_TYPE_VEC3:
        case DVAR_TYPE_VEC4:    min = dvar->limits.decimal.min; max = dvar->limits.decimal.max; break;
        default:                return;
    }

    menu_dvar_setCvarValue(&number, fmaxf(min, fminf(menu_dvar_toCvarValue(&number, value), max)));
}


/** Called before the entry point is called. Used to patch the memory. */
void menu_dvar_patch()
{
    // 0053c250: place of the thumb of a slider
    patch_call(0x0053c29b, (unsigned int)menu_dvar_getDvarByName);

    // 0053dd20: click on a slider, drag of the thumb
    patch_call(0x0053de20, (unsigned int)menu_dvar_getDvarByName);
    patch_call(0x0053de46, (unsigned int)menu_dvar_setFromStringFromSource_Win32);

    // 0053df80: keys of a slider - the value is read, then set by the left or the right arrow
    patch_call(0x0053dfe7, (unsigned int)menu_dvar_getValueStringSafe);
    patch_call(0x0053e048, (unsigned int)menu_dvar_setFromStringByName);
    patch_call(0x0053e082, (unsigned int)menu_dvar_setFromStringByName);

    // 0053fb80: text of a value field (ITEM_TYPE_DECIMALFIELD)
    patch_call(0x0053fbd2, (unsigned int)menu_dvar_getDvarByName);
}
