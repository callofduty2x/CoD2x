/*
 * Localized messages of scripts on the server - iprintln(&"MOD_KILLED", attacker, victim, 3), setClientCvar("ui_x",
 * &"MOD_TEXT", value), setHintString, announcement, sayAll, kick, ...
 *
 * How the game works: Scr_ConstructMessageString makes one string of the parameters, the client translates it
 * (SEH_LocalizeTextMessage): a localized parameter is a key of a .str file, 0x14 is put before it (not before the first
 * parameter); a plain parameter (string, number, player entity "name^7") is a text, 0x15 is put before it. The client
 * replaces the placeholders "&&1", "&&2", ... of the translated text with the parameters after it, in order, one per
 * piece between the markers; pieces without a placeholder left are added at the end.
 *
 * Vanilla bug: 0x15 is put only before a plain parameter that follows a localized one (or starts the message), so plain
 * parameters in a row are one piece and fill one placeholder:
 *   iprintln(&"MOD_SCORE", "Allies", 3, 5)       "&&1 lead &&2:&&3"
 *   vanilla:  "MOD_SCORE\x15Allies35"            -> "Allies35 lead &&2:&&3"
 *   CoD2x:    "MOD_SCORE\x15Allies\x153\x155"    -> "Allies lead 3:5"
 * The game's own hq.gsc has this bug (MP_MAXHOLDTIME_MINUTESANDSECONDS with team, minutes, seconds).
 *
 * CoD2x (servers since LOCALIZATION_PROTOCOL, g_cod2x):
 *   - every plain parameter gets its own 0x15 and fills its own placeholder, also an empty one ("" fills it with nothing)
 *   - undefined parameters are left out, the elements of an array (indexes 0 .. size - 1) are parameters in their order
 *     iprintln(&"MOD_LIST", names) with names = ["a", "b"] is iprintln(&"MOD_LIST", "a", "b")
 *   - a nested message: localizedMessage(&"MOD_PART", params...) makes the value "\x17MOD_PART\x15param\x18", one
 *     parameter of another message - its key is translated and its own placeholders filled with its own parameters.
 *     A message gets more than 9 parameters this way, a part of it can be chosen by the script.
 *   - no warning about letters in plain parameters (vanilla: "Non-localized ... string is not allowed to have letters")
 *   - a string that is exactly the name of a connected player is that player: iprintln(&"MP_JOINED_AXIS", self.name), the
 *     way of the stock scripts and nearly every mod, is iprintln(&"MP_JOINED_AXIS", self) - the name without its text
 *     codes, "^7" after it. Only a whole parameter: self.name + " text" stays as it is.
 * The client translates them the CoD2x way on these servers (src/mss32/language_message.cpp). Clients of older protocols
 * can not connect to these servers, demos of them are played right only by clients since this protocol.
 * Older protocols (g_cod2x < LOCALIZATION_PROTOCOL, a listen server set to an older protocol) make the vanilla string.
 */

#include "localization.h"

#include <string.h>
#include <ctype.h>
#include <stdio.h>

#include "shared.h"
#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_script.h"
#include "game.h"


// The string of a localized message that is being made
typedef struct localization_message_s
{
    char* string;
    unsigned int limit;
    unsigned int len;
    const char* errorContext;
    bool cod2x;                 // the CoD2x way, false = vanilla
    bool previousLocalized;     // vanilla: the previous parameter was localized (0x15 is put before a plain parameter)
} localization_message_t;


// True if the server makes localized messages the CoD2x way and the clients translate them so (server and client)
bool localization_isCoD2x()
{
    return g_cod2x && g_cod2x->value.integer >= LOCALIZATION_PROTOCOL;
}

// True if the text is a localized message with parameters: it has the markers put between the parameters
bool localization_hasMarkers(const char* text)
{
    for (const char* p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == LOCALIZATION_MARKER_LOCALIZED || c == LOCALIZATION_MARKER_PLAIN || c == LOCALIZATION_MARKER_OPEN)
            return true;
    }
    return false;
}

// Raises a script error for the parameter, returns false
static bool localization_error(unsigned int param, const char* error)
{
    Scr_ParamError(param, error);
    return false;
}

// Depth of a nested message value "\x17KEY\x15param\x18" (2 when it has a nested message in it, ...), 0 if the text is
// not one (the markers must open with a key, be balanced and end at the end of the text)
int localization_getNestedDepth(const char* text)
{
    if (!text || (unsigned char)text[0] != LOCALIZATION_MARKER_OPEN)
        return 0;

    int depth = 0;
    int maxDepth = 0;
    for (const char* p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == LOCALIZATION_MARKER_NOCOUNT)
            return 0;
        if (c == LOCALIZATION_MARKER_OPEN) {
            unsigned char next = (unsigned char)p[1];
            if (next == '\0' || (next >= LOCALIZATION_MARKER_LOCALIZED && next <= LOCALIZATION_MARKER_CLOSE))
                return 0; // a key must follow
            depth++;
            if (depth > maxDepth)
                maxDepth = depth;
        } else if (c == LOCALIZATION_MARKER_CLOSE) {
            depth--;
            if (depth < 0 || (depth == 0 && p[1] != '\0'))
                return 0;
        }
    }
    return depth == 0 ? maxDepth : 0;
}

// Adds a parameter: its marker (0 = none) and its text. Markers in the text become '.', a nested message (raw) is copied.
static bool localization_append(localization_message_t* msg, unsigned int param, char marker, const char* text, bool raw)
{
    unsigned int len = (unsigned int)strlen(text);

    if (msg->len + (marker ? 1 : 0) + len + 1 >= msg->limit)
        return localization_error(param, va("%s is too long. Max length is %i\n", msg->errorContext, msg->limit));

    if (marker)
        msg->string[msg->len++] = marker;

    unsigned char lastMarker = msg->cod2x ? LOCALIZATION_MARKER_CLOSE : LOCALIZATION_MARKER_NOCOUNT;
    for (unsigned int i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (!raw && c >= LOCALIZATION_MARKER_LOCALIZED && c <= lastMarker)
            c = '.';
        msg->string[msg->len++] = (char)c;
    }
    msg->string[msg->len] = '\0';
    return true;
}

// A key of a .str file: "&\"MOD_KILLED\"" (alpha-numeric characters and underscores)
static bool localization_appendLocalized(localization_message_t* msg, unsigned int param, const char* key)
{
    size_t len = strlen(key);
    if (len > 1) {
        for (size_t i = 0; i < len; i++) {
            if (!isalnum((unsigned char)key[i]) && key[i] != '_')
                return localization_error(param, va("Illegal localized string reference: %s must contain only alpha-numeric characters and underscores", key));
        }
    }

    // The first parameter has no marker
    if (!localization_append(msg, param, msg->len > 0 ? LOCALIZATION_MARKER_LOCALIZED : 0, key, false))
        return false;

    msg->previousLocalized = true;
    return true;
}

// A plain text: a string, a number, a player name
static bool localization_appendPlain(localization_message_t* msg, unsigned int param, const char* text)
{
    // CoD2x: every plain parameter gets its marker, so it fills its own placeholder (vanilla merged them)
    char marker = (msg->cod2x || msg->previousLocalized) ? LOCALIZATION_MARKER_PLAIN : 0;
    // CoD2x: End

    if (!localization_append(msg, param, marker, text, false))
        return false;

    msg->previousLocalized = false;
    return true;
}

// The name of a player, "name^7"
static bool localization_appendPlayerName(localization_message_t* msg, unsigned int param, const char* name)
{
    // CoD2x: player names are colored only on the scoreboard
    char cleanName[64];
    strip_text_codes(name, cleanName, sizeof(cleanName));

    // The spaces that were next to the codes at the ends of the name ("$7 ^7@+Reaper $7" -> " Reaper ")
    char* start = cleanName;
    if (msg->cod2x) {
        while (*start == ' ')
            start++;
        size_t len = strlen(start);
        while (len > 0 && start[len - 1] == ' ')
            start[--len] = '\0';
    }
    // CoD2x: End

    // Not va(): the callers hold the command of the message in a buffer of va(), two names would overwrite it
    char text[sizeof(cleanName) + 2];
    snprintf(text, sizeof(text), "%s^7", start);
    return localization_appendPlain(msg, param, text);
}

// A player entity
static bool localization_appendEntity(localization_message_t* msg, unsigned int param, gentity_t* ent)
{
    if (!ent->client)
        return localization_error(param, "Entity is not a player");

    return localization_appendPlayerName(msg, param, ((gclient_t*)ent->client)->name);
}

// True if the text is exactly the name of a client: connecting, connected, or disconnecting (the script callback
// PlayerDisconnect is called before the client is cleared)
static bool localization_isPlayerName(const char* text)
{
    if (!text[0])
        return false;

    for (int i = 0; i < sv_maxclients->value.integer; i++) {
        const gclient_t* client = (const gclient_t*)g_entities[i].client;
        if (client && client->connected && strcmp(client->name, text) == 0)
            return true;
    }
    return false;
}

// A string parameter: plain text, or a nested message (localizedMessage)
static bool localization_appendString(localization_message_t* msg, unsigned int param, const char* text)
{
    // A nested message is copied as it is, its markers say where it starts and ends
    if (msg->cod2x && localization_getNestedDepth(text) > 0)
        return localization_append(msg, param, 0, text, true);

    // The markers of vanilla are an error like in vanilla. The CoD2x markers 0x17 / 0x18 were plain bytes for vanilla and
    // stay allowed (old mods run the same): they become '.' in localization_append.
    for (const char* p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= LOCALIZATION_MARKER_LOCALIZED && c <= LOCALIZATION_MARKER_NOCOUNT)
            return localization_error(param, va("bad escape character (%i) present in string", c));
    }

    // Vanilla: letters in a plain parameter are reported, the strings should be localized
    if (!msg->cod2x) {
        for (const char* p = text; *p; p++) {
            if (!isalpha((unsigned char)*p))
                continue;
            if (loc_warningsAsErrors->value.boolean)
                Com_Error(ERR_LOCALIZATION, "non-localized %s strings are not allowed to have letters in them: \"%s\"", msg->errorContext, text);
            else
                Com_Printf("^3WARNING: Non-localized %s string is not allowed to have letters in it. Must be changed over to a localized string: \"%s\"\n", msg->errorContext, text);
            break;
        }
    }

    return localization_appendPlain(msg, param, text);
}

// Adds a value: a parameter of the script function or an element of an array parameter (CoD2x)
static bool localization_appendValue(localization_message_t* msg, unsigned int param, const VariableValue* value, bool inArray)
{
    char number[128];

    switch (value->type)
    {
        case VAR_UNDEFINED:
            return true; // left out

        case VAR_ISTRING:
            return localization_appendLocalized(msg, param, SL_ConvertToString(value->u.stringValue));

        case VAR_STRING:
        {
            const char* text = SL_ConvertToString(value->u.stringValue);
            if (localization_isPlayerName(text))
                return localization_appendPlayerName(msg, param, text);
            return localization_appendString(msg, param, text);
        }

        // Converted like the engine converts them to a string (Scr_CastString)
        case VAR_INTEGER:
            snprintf(number, sizeof(number), "%i", value->u.intValue);
            return localization_appendPlain(msg, param, number);
        case VAR_FLOAT:
            snprintf(number, sizeof(number), "%g", value->u.floatValue);
            return localization_appendPlain(msg, param, number);
        case VAR_VECTOR:
            snprintf(number, sizeof(number), "(%g, %g, %g)", value->u.vectorValue[0], value->u.vectorValue[1], value->u.vectorValue[2]);
            return localization_appendPlain(msg, param, number);

        case VAR_POINTER:
        {
            unsigned int objectId = value->u.pointerValue & 0xffff;
            scrVariable_t* object = &scrVarGlob[objectId];
            int objectType = object->status & VAR_MASK;

            if (objectType == VAR_ENTITY) {
                unsigned int classnum = object->status >> 8;
                unsigned int entnum = object->u.o.size;
                if (classnum != 0 || entnum >= MAX_GENTITIES)
                    return localization_error(param, "not an entity");
                return localization_appendEntity(msg, param, &g_entities[entnum]);
            }

            if (objectType == VAR_ARRAY && !inArray) {
                unsigned int size = object->u.o.size;
                for (unsigned int i = 0; i < size; i++) {
                    unsigned int id = FindArrayVariable(objectId, i);
                    if (!id)
                        continue;
                    VariableValue element;
                    element.u.intValue = scrVarGlob[id].u.intValue;
                    element.type = scrVarGlob[id].status & VAR_MASK;
                    if (!localization_appendValue(msg, param, &element, true))
                        return false;
                }
                return true;
            }

            return localization_error(param, inArray ?
                "an array in a localized message can have strings, localized strings, numbers and players (an array in it is not allowed)" :
                "a localized message can have strings, localized strings, numbers, players and arrays of them");
        }

        default:
            return localization_error(param, va("type %i is not allowed in a localized message", value->type));
    }
}

// Adds a parameter of the script function
static bool localization_appendParam(localization_message_t* msg, unsigned int param)
{
    if (param >= scrVmPub_outparamcount)
        return localization_error(param, va("parameter %d does not exist", param + 1));

    VariableValue* value = scrVmPub_top - param;

    // CoD2x: undefined parameters, arrays, nested messages and player names
    if (msg->cod2x) {
        if (value->type == VAR_UNDEFINED || value->type == VAR_ISTRING || value->type == VAR_STRING || value->type == VAR_POINTER)
            return localization_appendValue(msg, param, value, false);
        // Numbers are converted by the engine, like vanilla
        return localization_appendString(msg, param, Scr_GetString(param));
    }
    // CoD2x: End

    if (value->type == VAR_ISTRING)
        return localization_appendLocalized(msg, param, Scr_GetLocalizedString(param));

    if (value->type == VAR_POINTER && (scrVarGlob[value->u.pointerValue & 0xffff].status & VAR_MASK) == VAR_ENTITY)
        return localization_appendValue(msg, param, value, false);

    // Everything else is cast to a string (the engine raises the error of a type that can not be)
    return localization_appendString(msg, param, Scr_GetString(param));
}

// Makes the string of the parameters from firstParmIndex to lastParmIndex, the client translates it.
// False after a script error (string has the parameters before it).
static bool localization_construct(bool cod2x, int firstParmIndex, int lastParmIndex, const char* errorContext, char* string, unsigned int stringLimit)
{
    localization_message_t msg = {};
    msg.string = string;
    msg.limit = stringLimit;
    msg.errorContext = errorContext;
    msg.cod2x = cod2x;
    msg.previousLocalized = true;

    string[0] = '\0';
    for (int i = firstParmIndex; i <= lastParmIndex; i++) {
        if (!localization_appendParam(&msg, i))
            return false;
    }
    return true;
}


// The string of a localized message of a script function: iprintln, iprintlnbold, setClientCvar, setHintString,
// announcement, sayAll, ... (the parameters from firstParmIndex to lastParmIndex)
// 00504700    void Scr_ConstructMessageString(int32_t firstParmIndex @ eax, int32_t lastParmIndex, char* errorContext, char* string, uint32_t stringLimit)
void Scr_ConstructMessageString(int firstParmIndex, int lastParmIndex, const char* errorContext, char* string, unsigned int stringLimit)
{
    // CoD2x: the CoD2x way on servers since LOCALIZATION_PROTOCOL
    bool cod2x = localization_isCoD2x();
    // CoD2x: End

    if (!localization_construct(cod2x, firstParmIndex, lastParmIndex, errorContext, string, stringLimit))
        return;

    // CoD2x: setClientCvar("ui_x", &"KEY") - a key alone gets the marker, so the client knows it is a key and the menu
    // item that shows the cvar translates it (vanilla: the bare "KEY" is shown)
    size_t len = strlen(string);
    if (cod2x && len > 0 && len + 2 < stringLimit && strcmp(errorContext, "Client Dvar Value") == 0 &&
        Scr_GetType(firstParmIndex) == VAR_ISTRING && !localization_hasMarkers(string))
    {
        memmove(string + 1, string, len + 1);
        string[0] = LOCALIZATION_MARKER_LOCALIZED;
    }
    // CoD2x: End
}

void Scr_ConstructMessageString_Win32(int lastParmIndex, const char* errorContext, char* string, unsigned int stringLimit)
{
    int firstParmIndex;
    ASM( movr, firstParmIndex, "eax" );
    Scr_ConstructMessageString(firstParmIndex, lastParmIndex, errorContext, string, stringLimit);
}


// A localized message of the parameters from firstParmIndex to lastParmIndex the CoD2x way, like iprintln makes it on
// servers since LOCALIZATION_PROTOCOL ("KEY\x15param"). False after a script error.
bool localization_constructMessage(int firstParmIndex, int lastParmIndex, const char* errorContext, char* string, unsigned int stringLimit)
{
    if (!localization_construct(true, firstParmIndex, lastParmIndex, errorContext, string, stringLimit)) {
        string[0] = '\0';
        return false;
    }
    return true;
}

// A nested message of the parameters from firstParmIndex to lastParmIndex (the first one is the key):
// "\x17KEY\x15param\x18". Always the CoD2x way. False after a script error.
bool localization_constructNestedMessage(int firstParmIndex, int lastParmIndex, const char* errorContext, char* string, unsigned int stringLimit)
{
    string[0] = '\0';
    if (stringLimit < 4)
        return false;

    // Between the two markers
    if (!localization_constructMessage(firstParmIndex, lastParmIndex, errorContext, string + 1, stringLimit - 2))
        return false;

    size_t len = strlen(string + 1);
    string[0] = LOCALIZATION_MARKER_OPEN;
    string[1 + len] = LOCALIZATION_MARKER_CLOSE;
    string[2 + len] = '\0';

    int depth = localization_getNestedDepth(string);
    if (depth <= 0 || depth > LOCALIZATION_MAX_DEPTH) {
        string[0] = '\0';
        Scr_Error(va("%s: a localized message can have at most %i levels of nested messages", errorContext, LOCALIZATION_MAX_DEPTH));
        return false;
    }
    return true;
}


/**
 * localizedMessage(&"KEY", params...)
 * A localized message as one parameter of another localized message: its key is translated by the client and its own
 * placeholders &&1 .. &&9 are filled with its own parameters (strings, numbers, players, localized strings, arrays,
 * other localizedMessage values; undefined ones are left out).
 *   iprintln(&"MOD_ROUND_RESULT", localizedMessage(&"MOD_TEAM_WON", game["allies"]), 3, 2);
 * The value is a string with markers ("\x17KEY\x15param\x18") - use it only as a parameter of a localized message
 * (iprintln, iprintlnbold, setClientCvar, setHintString, announcement, kick), elsewhere it shows the markers.
 * At most LOCALIZATION_MAX_DEPTH levels and LOCALIZATION_MESSAGE_MAX - 1 bytes with the markers.
 */
void localization_localizedMessage()
{
    unsigned int count = Scr_GetNumParam();
    if (count < 1 || Scr_GetType(0) != VAR_ISTRING) {
        Scr_Error("localizedMessage(&\"KEY\", params...): the first parameter must be a localized string");
        return;
    }

    char string[LOCALIZATION_MESSAGE_MAX];
    if (!localization_constructNestedMessage(0, count - 1, "localizedMessage", string, sizeof(string)))
        return;

    Scr_AddString(string);
}


/** Called before the entry point is called. Used to patch the memory. */
void localization_patch()
{
    patch_jump(ADDR(0x00504700, 0x08110720), (unsigned int)WL(Scr_ConstructMessageString_Win32, Scr_ConstructMessageString));
}
