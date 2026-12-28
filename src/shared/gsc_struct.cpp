/*
 * Settings the scripts give as fields of a structure:
 *
 *   level.kills = scoreboardAddColumnText("kills");      // gsc_struct_create()
 *   level.kills.width = 26;                              // read later by gsc_struct_getFields()
 *
 * The structure is an ordinary one of the scripts (as from spawnstruct()). CoD2x keeps its own reference to it, so it exists also when the
 * script has it only in a local variable. All references must be released before the script system is shut down (gsc_struct_release).
 *
 * Names of the fields: the scripts have the variables under numbers ("canonical strings"), the names exist only while the scripts are
 * compiled. They are saved at the end of the compilation (Scr_EndLoadScripts).
 */

#include "gsc_struct.h"

#include <ctype.h>
#include <stdlib.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>

#include "shared.h"
#include "cod2_common.h"
#include "data_format.h"
#include "localization.h"


#define GSC_STRUCT_WARNINGS_MAX     100     // different ones, a wrong value can be another one in every frame

static std::unordered_map<unsigned int, std::string> gsc_struct_fieldNames;     // name of the variable -> lowercase name of the field
static std::set<std::string> gsc_struct_warnings;                               // already printed, the fields are read again and again


/** Creates a structure and returns it from the called function to the script. The id is valid until gsc_struct_release(). */
unsigned int gsc_struct_create()
{
    Scr_AddStruct();
    unsigned int id = scrVmPub_top->u.pointerValue;
    AddRefToObject(id);
    return id;
}

/** Returns the structure created before from the called function to the script. */
void gsc_struct_return(unsigned int id)
{
    // The place on the stack is made for a new structure, which is replaced and freed
    Scr_AddStruct();
    unsigned int temporary = scrVmPub_top->u.pointerValue;
    AddRefToObject(id);
    scrVmPub_top->u.pointerValue = id;
    RemoveRefToObject(temporary);
}

void gsc_struct_release(unsigned int id)
{
    RemoveRefToObject(id);
}

VariableValue gsc_struct_getParamValue(unsigned int param)
{
    VariableValue value = {};
    if (param < Scr_GetNumParam())
        value = *(scrVmPub_top - param);
    return value;
}

/** The structure given as the parameter, 0 when it is something else. */
unsigned int gsc_struct_getParam(unsigned int param)
{
    VariableValue value = gsc_struct_getParamValue(param);
    if (value.type != VAR_POINTER || (scrVarGlob[value.u.pointerValue].status & VAR_MASK) != VAR_STRUCT)
        return 0;
    return value.u.pointerValue;
}

/** withUndefined = also the fields the script has set to a variable that is not defined, to print a mistake. */
std::vector<gscStructField_t> gsc_struct_getFields(unsigned int id, bool withUndefined)
{
    std::vector<gscStructField_t> fields;
    for (unsigned int variable = FindNextSibling(id); variable; variable = FindNextSibling(variable)) {
        auto name = gsc_struct_fieldNames.find(scrVarGlob[variable].status >> 8);
        if (name == gsc_struct_fieldNames.end())
            continue;
        gscStructField_t field;
        field.name = name->second;
        field.value.u.pointerValue = scrVarGlob[variable].u.pointerValue;
        field.value.type = (int)(scrVarGlob[variable].status & VAR_MASK);
        if (withUndefined || field.value.type != VAR_UNDEFINED)
            fields.push_back(field);
    }
    return fields;
}


/** Text of the value: a string (also localizedMessage()), a localized string &"KEY" the client translates, a number. "" for other types. */
std::string gsc_struct_getText(const VariableValue& value)
{
    switch (value.type) {
        case VAR_STRING:    return SL_ConvertToString(value.u.stringValue);
        case VAR_ISTRING:   return std::string(1, LOCALIZATION_MARKER_LOCALIZED) + SL_ConvertToString(value.u.stringValue);
        case VAR_INTEGER:   return va("%d", value.u.intValue);
        case VAR_FLOAT:     return va("%.1f", value.u.floatValue);
        default:            return "";
    }
}

/** False when the value is not a number (a text with a number is one: the cvars are texts). "nan" and "inf" are not numbers. */
bool gsc_struct_getNumber(const VariableValue& value, double* number)
{
    if (value.type == VAR_INTEGER) {
        *number = value.u.intValue;
        return true;
    }
    if (value.type == VAR_FLOAT) {
        *number = value.u.floatValue;
        return std::isfinite(*number);
    }
    return value.type == VAR_STRING && gsc_struct_parseNumber(SL_ConvertToString(value.u.stringValue), number);
}

/** False when the whole text is not a number. "nan" and "inf" are not: they can not be compared or converted to int. */
bool gsc_struct_parseNumber(const char* text, double* number)
{
    char* end;
    *number = strtod(text, &end);
    return end != text && !*end && std::isfinite(*number);
}

bool gsc_struct_getBool(const VariableValue& value)
{
    double number;
    return gsc_struct_getNumber(value, &number) && number != 0.0;
}

/** A word in lowercase ("left", "team", ...). */
std::string gsc_struct_getOption(const VariableValue& value)
{
    std::string text = gsc_struct_getText(value);
    for (char& c : text)
        c = (char)tolower((unsigned char)c);
    return text;
}

/** True when the text can be a name the script gives to something: letters, digits and '_', at least one. */
bool gsc_struct_isName(const std::string& text)
{
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return isalnum((unsigned char)c) || c == '_'; });
}

/** Sets the option when the value is one of the allowed words (lowercase), else it is kept and false is returned. */
bool gsc_struct_readOption(const VariableValue& value, std::initializer_list<const char*> allowed, std::string* option)
{
    std::string text = gsc_struct_getOption(value);
    if (std::none_of(allowed.begin(), allowed.end(), [&](const char* word) { return text == word; }))
        return false;
    *option = text;
    return true;
}

/** Sets the color ("rrggbb") when the value is a vector (r, g, b) 0 .. 1, else it is kept and false is returned. */
bool gsc_struct_readColor(const VariableValue& value, std::string* color)
{
    if (value.type != VAR_VECTOR)
        return false;
    *color = data_format_makeColor(value.u.vectorValue);
    return true;
}

/**
 * Prints a mistake in the settings, every one only once until the scripts are started again. Texts of the scripts must be printed into it by
 * "%.100s": the buffer of va() has 1024 characters and a longer text is an error that stops the server.
 */
void gsc_struct_warn(const char* text)
{
    if (gsc_struct_warnings.size() < GSC_STRUCT_WARNINGS_MAX && gsc_struct_warnings.insert(text).second)
        Com_Printf("^3%s\n", text);
}

void gsc_struct_onScriptShutdown()
{
    gsc_struct_warnings.clear();
}


// The end of the compilation of the scripts: frees the names of the fields
// 00474fa0    void Scr_EndLoadScripts()
static void Scr_EndLoadScripts()
{
    // CoD2x: Save the names of the fields
    gsc_struct_fieldNames.clear();
    const uint16_t* names = scrCompileGlob_canonicalStrings;
    for (int i = 1; names && i < 0x10000; i++) {
        if (!names[i])
            continue;
        const char* string = SL_ConvertToString(i);
        if (string && string[0])
            gsc_struct_fieldNames[names[i]] = string;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, ADDR(0x00474fa0, 0x08076460));
}

/** Called before the entry point is called. Used to patch the memory. */
void gsc_struct_patch()
{
    WL(
        patch_jump(0x00504414, (unsigned int)Scr_EndLoadScripts),   // GScr_LoadScripts, a tail call at its end
        patch_call(0x081104a0, (unsigned int)Scr_EndLoadScripts)    // GScr_LoadScripts
    );
}
