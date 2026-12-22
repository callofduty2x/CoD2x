#include "gsc_test.h"

#include "shared.h"
#include "cod2_common.h"
#include "cod2_script.h"
#include "cod2_math.h"
#include "cod2_server.h"

// GSC functions for the automated tests (debug builds only): tests/mods/test_gsc checks with them that values pass
// between the scripts and CoD2x correctly, other test mods use the player methods.

#if DEBUG

/** self test_playerGetName() - the name of the player from the server's client structure. */
void gsc_test_playerGetName(scr_entref_t ref) {
	int id = ref.entnum;

	if ( id >= MAX_CLIENTS )
	{
		Scr_Error(va("entity %d is not a player", id));
		Scr_AddUndefined();
		return;
	}

	client_t *client = &svs_clients[id];
	Scr_AddString(client->name);
}

/**
 * self test_playerSetUserinfo(key, value) - sets a key in the userinfo of the player, as if the client sent it.
 * Test bots have no way to set their userinfo, tests use it for keys like match_login.
 */
void gsc_test_playerSetUserinfo(scr_entref_t ref) {
	int id = ref.entnum;

	if ( id >= MAX_CLIENTS )
	{
		Scr_Error(va("entity %d is not a player", id));
		return;
	}

	client_t *client = &svs_clients[id];
	Info_SetValueForKey(client->userinfo, Scr_GetString(0), Scr_GetString(1));
}

/** test_return*(value) - return the value read with the Scr_Get* function of the type, test_returnArray() returns [10, 20, 30]. */
void gsc_test_returnUndefined() {
	Scr_AddUndefined();
}
void gsc_test_returnBool() {
	Scr_AddBool(Scr_GetInt(0));
}
void gsc_test_returnInt() {
	Scr_AddInt(Scr_GetInt(0));
}
void gsc_test_returnFloat() {
	Scr_AddFloat(Scr_GetFloat(0));
}
void gsc_test_returnString() {
	Scr_AddString(Scr_GetString(0));
}
void gsc_test_returnVector() {
	vec3_t vec;
	Scr_GetVector(0, vec);
	Scr_AddVector(vec);
}
void gsc_test_returnArray() {
	Scr_MakeArray();
	Scr_AddInt(10);
	Scr_AddArray();
	Scr_AddInt(20);
	Scr_AddArray();
	Scr_AddInt(30);
	Scr_AddArray();
}

/**
 * test_getAll(true, 1, 2.222, "variable test string", &"Localized text string", (1, 2, 3), ::func) - reads every
 * parameter type and runs the function. Returns "" when all values are as expected, else what is wrong.
 */
void gsc_test_getAll() {
	unsigned int numParams = Scr_GetNumParam();
	if (numParams < 7) {
		Scr_AddString(va("not enough parameters, expected 7, got %u", numParams));
		return;
	}

	int boolValue = Scr_GetInt(0);
	int intValue = Scr_GetInt(1);
	float floatValue = Scr_GetFloat(2);
	const char* stringValue = Scr_GetString(3);
	const char* localizedStringValue = Scr_GetLocalizedString(4);
	vec3_t vectorValue;
	Scr_GetVector(5, vectorValue);
	void* paramFunction = Scr_GetParamFunction(6);

	const char* error = "";
	if (!boolValue) error = "boolValue is false";
	else if (intValue != 1) error = va("intValue is %d, not 1", intValue);
	else if (floatValue != 2.222f) error = va("floatValue is %g, not 2.222", floatValue);
	else if (strcmp(stringValue, "variable test string") != 0) error = va("stringValue is '%s'", stringValue);
	else if (strcmp(localizedStringValue, "Localized text string") != 0) error = va("localizedStringValue is '%s'", localizedStringValue);
	else if (vectorValue[0] != 1.0 || vectorValue[1] != 2.0 || vectorValue[2] != 3.0)
		error = va("vectorValue is (%g, %g, %g)", vectorValue[0], vectorValue[1], vectorValue[2]);
	else if (paramFunction == NULL) error = "paramFunction is NULL";
	else {
		unsigned short thread_id = Scr_ExecThread((int)paramFunction, 0);
		Scr_FreeThread(thread_id);
	}

	Scr_AddString(error);
}

#endif // DEBUG
