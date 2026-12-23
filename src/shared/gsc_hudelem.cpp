/*
 * Hud elements with localized texts with parameters (CoD2x, servers since LOCALIZATION_PROTOCOL):
 *   hud setText(&"MOD_SCORE", &"MOD_ALLIES", 3, 5);
 *
 * How the game works: setText(&"KEY") puts the index of the localized string "KEY" (configstrings
 * CS_LOCALIZED_STRINGS + 1 .. 255, precacheString) into hudelem::text, the client translates the configstring of the
 * index. Only precached strings can be used after the start of the map, so a text with values needs a precached
 * string for every combination.
 *
 * CoD2x: with parameters the text is made like the message of iprintln (localization.cpp, "KEY\x15value") and is put
 * into a free configstring of the localized strings, the client translates it like a game message, into the language
 * of each player (language_message.cpp). Only the key must be precached.
 *   - the same text uses the same configstring (strcmp, the vanilla lookup ignores the case)
 *   - a text that no hud element uses any more is replaced by the next new text, or emptied to GSC_HUDELEM_FREE_TEXT
 *     (a timer that changes every second keeps one configstring)
 *   - the configstrings stay without holes: the lookup of the precached strings (G_FindConfigstringIndex) stops at the
 *     first empty one, so a text is never set to ""
 *   - the texts are sent to every client in the gamestate (MAX_GAMESTATE_CHARS): all texts in use have at most
 *     GSC_HUDELEM_TEXTS_BYTES_MAX bytes
 *   - no configstring left, or too many bytes: an error is printed, the hud element shows the key without the values
 *   - every configstring change is a reliable command to every client, and a client has only 128 of them in flight
 *     (more drops it: "reliable command was cycled out"). The changes have a budget of GSC_HUDELEM_WRITES_MAX that
 *     refills by GSC_HUDELEM_WRITES_PER_SECOND; a text over the budget is hidden (text 0) and set in the next frames.
 * A map change clears the configstrings, a map_restart keeps them (texts no hud element uses are reused).
 * Without parameters, or on an older protocol, setText is the original.
 */

#include "gsc_hudelem.h"

#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_script.h"
#include "cod2_server.h"
#include "localization.h"


#define GSC_HUDELEM_LOCALIZED_STRINGS_MAX   256     // configstrings of the localized strings, index 0 is not used
#define GSC_HUDELEM_TEXTS_BYTES_MAX         65536   // bytes of all texts with parameters in use (the gamestate has 128 KB)
#define GSC_HUDELEM_FREE_TEXT               "\x15"  // a configstring of a text no hud element uses: not empty (no hole), shows nothing
#define GSC_HUDELEM_WRITES_MAX              32      // configstring changes at once (a client has 128 reliable commands)
#define GSC_HUDELEM_WRITES_PER_SECOND       32      // refill of the budget
#define GSC_HUDELEM_PENDING_DURATION        1       // hudelem::duration (not used by a text) of an element whose text waits for the
                                                    // budget: 0 in a new element, so it does not get the text of a freed one

static xmethod_t gsc_hudelem_setText_original = NULL;

static int gsc_hudelem_writes = GSC_HUDELEM_WRITES_MAX;     // configstring changes left in the budget
static int gsc_hudelem_writesTime = 0;                      // svs_time of the last refill
static char* gsc_hudelem_pending[MAX_HUDELEMS];             // texts waiting for the budget, by hud element (text 0 meanwhile)
static int gsc_hudelem_pendingCount = 0;


// Refills the budget of configstring changes by the time since the last refill
static void gsc_hudelem_refillWrites()
{
	int elapsed = svs_time - gsc_hudelem_writesTime;
	if (elapsed < 0 || elapsed >= 1000) { // a new svs_time, or a second without changes
		gsc_hudelem_writes = GSC_HUDELEM_WRITES_MAX;
		gsc_hudelem_writesTime = svs_time;
		return;
	}
	int refill = elapsed * GSC_HUDELEM_WRITES_PER_SECOND / 1000;
	if (refill <= 0)
		return;
	gsc_hudelem_writes += refill;
	if (gsc_hudelem_writes > GSC_HUDELEM_WRITES_MAX)
		gsc_hudelem_writes = GSC_HUDELEM_WRITES_MAX;
	gsc_hudelem_writesTime += refill * 1000 / GSC_HUDELEM_WRITES_PER_SECOND;
}

// Changes a configstring of the localized strings, from the budget
static void gsc_hudelem_setConfigstring(int index, const char* text)
{
	gsc_hudelem_writes--;
	SV_SetConfigstring(CS_LOCALIZED_STRINGS + index, text);
}

// Removes the waiting text of the hud element
static void gsc_hudelem_clearPending(int entnum)
{
	if (!gsc_hudelem_pending[entnum])
		return;
	free(gsc_hudelem_pending[entnum]);
	gsc_hudelem_pending[entnum] = NULL;
	gsc_hudelem_pendingCount--;
}


// Marks the localized strings that hud elements use (their text and label)
static void gsc_hudelem_markUsed(bool used[GSC_HUDELEM_LOCALIZED_STRINGS_MAX])
{
	memset(used, 0, sizeof(bool) * GSC_HUDELEM_LOCALIZED_STRINGS_MAX);

	for (int i = 0; i < MAX_HUDELEMS; i++) {
		const hudelem* elem = &g_hudelems[i].elem;
		if (elem->type == HE_TYPE_FREE)
			continue;
		if (elem->text > 0 && elem->text < GSC_HUDELEM_LOCALIZED_STRINGS_MAX)
			used[elem->text] = true;
		if (elem->label > 0 && elem->label < GSC_HUDELEM_LOCALIZED_STRINGS_MAX)
			used[elem->label] = true;
	}
}

// The index of the localized string of a text with parameters: the same text, else a text no hud element uses, else the
// first free configstring. 0 (and an error is printed) when none is left, -1 when the budget of changes is used up.
static int gsc_hudelem_getTextIndex(const char* text)
{
	gsc_hudelem_refillWrites();

	// The configstrings are used from 1 without holes: the same text, else the first empty one
	int firstEmpty = 0;
	for (int i = 1; i < GSC_HUDELEM_LOCALIZED_STRINGS_MAX; i++) {
		const char* string = SV_GetConfigstring(CS_LOCALIZED_STRINGS + i);
		if (!string[0]) {
			firstEmpty = i;
			break;
		}
		if (strcmp(string, text) == 0)
			return i;
	}

	if (gsc_hudelem_writes <= 0)
		return -1;

	bool used[GSC_HUDELEM_LOCALIZED_STRINGS_MAX];
	gsc_hudelem_markUsed(used);

	// Texts no hud element uses: the first one is replaced, the others are emptied (smaller gamestate) while the budget
	// keeps one change for the new text
	int reuse = 0;
	size_t bytesUsed = 0;
	int last = firstEmpty ? firstEmpty : GSC_HUDELEM_LOCALIZED_STRINGS_MAX;
	for (int i = 1; i < last; i++) {
		const char* string = SV_GetConfigstring(CS_LOCALIZED_STRINGS + i);
		if (!localization_hasMarkers(string))
			continue; // a precached string, not a text with parameters
		if (used[i]) {
			bytesUsed += strlen(string);
			continue;
		}
		if (!reuse)
			reuse = i;
		else if (gsc_hudelem_writes > 1 && strcmp(string, GSC_HUDELEM_FREE_TEXT) != 0)
			gsc_hudelem_setConfigstring(i, GSC_HUDELEM_FREE_TEXT);
	}

	size_t len = strlen(text);
	if (bytesUsed + len > GSC_HUDELEM_TEXTS_BYTES_MAX) {
		Com_Printf("^1ERROR: setText: the hud texts with parameters have %d bytes, at most %d are allowed: \"%s\"\n",
			(int)(bytesUsed + len), GSC_HUDELEM_TEXTS_BYTES_MAX, text);
		return 0;
	}

	int index = reuse ? reuse : firstEmpty;
	if (!index) {
		Com_Printf("^1ERROR: setText: all %d localized strings are used (precacheString and hud texts with parameters): \"%s\"\n",
			GSC_HUDELEM_LOCALIZED_STRINGS_MAX - 1, text);
		return 0;
	}

	gsc_hudelem_setConfigstring(index, text);
	return index;
}

// Sets the text with parameters to the hud element; over the budget of changes it is hidden until the next frames
static void gsc_hudelem_setTextIndex(int entnum, const char* text)
{
	hudelem* elem = &g_hudelems[entnum].elem;
	int index = gsc_hudelem_getTextIndex(text);
	if (index > 0)
		elem->text = index;
	if (index >= 0)
		return;

	elem->text = 0;
	gsc_hudelem_pending[entnum] = strdup(text);
	if (gsc_hudelem_pending[entnum]) {
		gsc_hudelem_pendingCount++;
		elem->duration = GSC_HUDELEM_PENDING_DURATION;
	}
}


/**
 * hud setText(&"KEY" [, params...])
 * Original method extended with parameters like iprintln: strings, numbers, players, localized strings,
 * localizedMessage values; "" fills its placeholder with nothing, undefined is left out, an array gives its elements.
 * Only &"KEY" must be precached. Without parameters (or on an older protocol) it is the original method.
 */
static void gsc_hudelem_setText(scr_entref_t ref)
{
	unsigned int count = Scr_GetNumParam();

	// The original: checks the element and the key (precached), clears the settings of other types, sets the key
	if (gsc_hudelem_setText_original)
		gsc_hudelem_setText_original(ref);

	if (ref.classnum != 1 || ref.entnum >= MAX_HUDELEMS)
		return; // the original raised the error

	// A text waiting for the budget is replaced by this one
	gsc_hudelem_clearPending(ref.entnum);

	if (count < 2 || !localization_isCoD2x() || Scr_GetType(0) != VAR_ISTRING)
		return;

	char text[LOCALIZATION_MESSAGE_MAX];
	if (!localization_constructMessage(0, count - 1, "hud elem text", text, sizeof(text)))
		return;

	// All parameters were left out (undefined): the key alone, as the original set it
	if (!localization_hasMarkers(text))
		return;

	gsc_hudelem_setTextIndex(ref.entnum, text);
}

// The method of hud elements of the name, when scripts are compiled (Scr_GetMethod, inlined in the Windows build):
// setText is extended by CoD2x
// 00526d80    xmethod_t HudElem_GetMethod(char const** pName)
static xmethod_t HudElem_GetMethod(const char** pName)
{
	// Call the original function
	xmethod_t method;
	ASM_CALL(RETURN(method), ADDR(0x00526d80, 0x081047fe), 1, PUSH(pName));

	// CoD2x: setText with parameters
	if (method && strcasecmp(*pName, "setText") == 0) { // the names of the table are lowercase ("settext")
		gsc_hudelem_setText_original = method;
		return gsc_hudelem_setText;
	}
	// CoD2x: End

	return method;
}


/** Called every frame: sets the texts waiting for the budget of configstring changes. */
void gsc_hudelem_frame()
{
	if (gsc_hudelem_pendingCount == 0)
		return;

	bool running = sv_running && sv_running->value.boolean;
	for (int i = 0; i < MAX_HUDELEMS && gsc_hudelem_pendingCount > 0; i++) {
		char* text = gsc_hudelem_pending[i];
		if (!text)
			continue;

		// Still the hidden text of the setText (not freed or reused, no other text or type since, no new map)
		hudelem* elem = &g_hudelems[i].elem;
		if (!running || elem->type != HE_TYPE_TEXT || elem->text != 0 || elem->duration != GSC_HUDELEM_PENDING_DURATION) {
			gsc_hudelem_clearPending(i);
			continue;
		}

		int index = gsc_hudelem_getTextIndex(text);
		if (index < 0)
			return; // the budget is used up, the next frame
		if (index > 0)
			elem->text = index;
		elem->duration = 0;
		gsc_hudelem_clearPending(i);
	}
}

/** Called before the entry point is called. Used to patch the memory. */
void gsc_hudelem_patch()
{
	patch_call(ADDR(0x0050d3c1, 0x08117e48), (unsigned int)HudElem_GetMethod); // Scr_GetMethod
	#if COD2X_WIN32
	patch_call(0x0046e9ed, (unsigned int)HudElem_GetMethod); // the method calls of the compiler (Scr_GetMethod inlined)
	#endif
}
