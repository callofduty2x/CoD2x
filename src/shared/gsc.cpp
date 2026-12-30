#include "gsc.h"

#include <stdarg.h> // va_list, va_start, va_end

#include "shared.h"
#include "gsc_test.h"
#include "gsc_match.h"
#include "gsc_http.h"
#include "gsc_websocket.h"
#include "gsc_player.h"
#include "gsc_hudelem.h"
#include "gsc_context_menu.h"
#include "gsc_scoreboard.h"
#include "gsc_struct.h"
#include "gsc_teams.h"
#include "localization.h"
#include "playercolor.h"
#include "cod2_cmd.h"
#include "cod2_common.h"
#include "cod2_script.h"
#include "cod2_math.h"
#include "cod2_server.h"
#include "server.h"
#include "server_data.h"
#include "match.h"
#include "http_client.h"



int codecallback_OnStopGameType = 0;
bool gsc_allowOneTimeLevelChange = false;


// Array of custom methods for entities
scr_method_t scriptMethods[] =
{
	#if DEBUG
	{"test_playerGetName", gsc_test_playerGetName, 0},
	{"test_playerSetUserinfo", gsc_test_playerSetUserinfo, 0},
	#endif

	{"getIp", gsc_player_getip, 0},
	{"getHWID", gsc_player_playerGetHWID, 0},
	{"getCDKeyHash", gsc_player_playerGetCDKeyHash, 0},
	{"getLanguage", gsc_player_getLanguage, 0},
	{"getAuthorizationStatus", gsc_player_playerGetAuthorizationStatus, 0},

	{"getViewOrigin", gsc_player_getViewOrigin, 0},
	{"getStance", gsc_player_getStance, 0},
	{"isUsingTurret", gsc_player_isUsingTurret, 0},
	{"getPing", gsc_player_getPing, 0},
	{"setPlayerColor", gsc_player_setPlayerColor, 0},
	{"getPlayerColor", gsc_player_getPlayerColor, 0},

	{"matchPlayerGetData", gsc_match_playerGetData, 0},
	{"matchPlayerSetData", gsc_match_playerSetData, 0},
	{"matchPlayerIsAllowed", gsc_match_playerIsAllowed, 0},

	{"teamsSetTeam", gsc_teams_playerSetTeam, 0},
	{"scoreboardSetColumnValue",gsc_scoreboard_playerSetColumnValue, 0},
	{"scoreboardSetBackground", gsc_scoreboard_playerSetBackground, 0},
	{"contextMenuSetState", gsc_context_menu_playerSetState, 0},

	{NULL, NULL, 0} // Terminator
};

// Array of custom script functions
scr_function_t scriptFunctions[] = {

	#if DEBUG
	{"test_returnUndefined", gsc_test_returnUndefined, 0},
	{"test_returnBool", gsc_test_returnBool, 0},
	{"test_returnInt", gsc_test_returnInt, 0},
	{"test_returnFloat", gsc_test_returnFloat, 0},
	{"test_returnString", gsc_test_returnString, 0},
	{"test_returnVector", gsc_test_returnVector, 0},
	{"test_returnArray", gsc_test_returnArray, 0},
	{"test_getAll", gsc_test_getAll, 0},
	#endif

	{"stripColorCodes", gsc_player_stripColorCodes, 0},
	{"localizedMessage", localization_localizedMessage, 0},

	{"http_fetch", gsc_http_fetch, 0},

	{"websocket_connect", gsc_websocket_connect, 0},
	{"websocket_sendText", gsc_websocket_sendText, 0},
	{"websocket_close", gsc_websocket_close, 0},

	{"matchUploadData", gsc_match_uploadData, 0},
	{"matchSetData", gsc_match_setData, 0},
	{"matchGetData", gsc_match_getData, 0},
	{"matchRedownloadData", gsc_match_redownloadData, 0},
	{"matchClearData", gsc_match_clearData, 0},
	{"matchIsActivated", gsc_match_isActivated, 0},
	{"matchCancel", gsc_match_cancel, 0},
	{"matchFinish", gsc_match_finish, 0},

	{"teamsReset", gsc_teams_reset, 0},
	{"teamsAdd", gsc_teams_add, 0},
	{"teamsGet", gsc_teams_get, 0},
	{"teamsRemove", gsc_teams_remove, 0},

	{"scoreboardReset",gsc_scoreboard_reset, 0},
	{"scoreboardAddColumnText", gsc_scoreboard_addColumnText, 0},
	{"scoreboardAddColumnIcon", gsc_scoreboard_addColumnIcon, 0},
	{"scoreboardAddColumnNick", gsc_scoreboard_addColumnNick, 0},
	{"scoreboardAddColumnPing", gsc_scoreboard_addColumnPing, 0},
	{"scoreboardAddBackground", gsc_scoreboard_addBackground, 0},
	{"scoreboardSetSort", gsc_scoreboard_setSort, 0},
	{"scoreboardSetTeamOrder", gsc_scoreboard_setTeamOrder, 0},
	{"scoreboardSetWidth", gsc_scoreboard_setWidth, 0},
	{"scoreboardSetFontSize", gsc_scoreboard_setFontSize, 0},
	{"scoreboardSetFooter", gsc_scoreboard_setFooter, 0},
	{"scoreboardSetContextMenu", gsc_scoreboard_setContextMenu, 0},
	{"scoreboardAddRow", gsc_scoreboard_addRow, 0},
	{"scoreboardSetRowValue", gsc_scoreboard_setRowValue, 0},
	{"scoreboardSetRowBackground", gsc_scoreboard_setRowBackground, 0},
	{"scoreboardRemoveRow", gsc_scoreboard_removeRow, 0},
	{"scoreboardShowProgress", gsc_scoreboard_showProgress, 0},
	{"scoreboardAddProgress", gsc_scoreboard_addProgress, 0},
	{"scoreboardClearProgress", gsc_scoreboard_clearProgress, 0},
	{"scoreboardSaveSnapshot", gsc_scoreboard_saveSnapshot, 0},
	{"scoreboardRemoveSnapshots", gsc_scoreboard_removeSnapshots, 0},

	{"contextMenuReset", gsc_context_menu_reset, 0},
	{"contextMenuAddItem", gsc_context_menu_addItem, 0},

	{NULL, NULL, 0}
};

// Array of custom callbacks
callback_t callbacks[] =
{
	// Callback to do any action before current level is exited after map change / restart / kill
	{ &codecallback_OnStopGameType, 	"maps/mp/gametypes/_callbacksetup", "CodeCallback_StopGameType", false},
};

// This function is called when scripts are being compiled and function names are being resolved.
xfunction_t Scr_GetCustomFunction(const char **fname, int *fdev)
{
	// Try to find original function
	xfunction_t m = Scr_GetFunction(fname, fdev);

	// Original functions extended by CoD2x
	if ( m && !strcasecmp(*fname, "kick") )
		return gsc_player_kick_override(m);

	if ( m )
		return m;

	// Try to find new custom function
	for ( int i = 0; scriptFunctions[i].name; i++ )
	{
		if ( strcasecmp(*fname, scriptFunctions[i].name) )
			continue;

		scr_function_t func = scriptFunctions[i];
		*fname = func.name;
		*fdev = func.developer;
		return func.call;
	}

	return NULL;
}

// This function is called when scripts are being compiled and method names are being resolved.
xmethod_t Scr_GetCustomMethod(const char **fname, qboolean *fdev)
{
	// Try to find original method
	xmethod_t m = Scr_GetMethod(fname, fdev);
	if ( m )
		return m;

	// Try to find new custom method
	for ( int i = 0; scriptMethods[i].name; i++ )
	{
		if ( strcasecmp(*fname, scriptMethods[i].name) )
			continue;

		scr_method_t func = scriptMethods[i];

		*fname = func.name;
		*fdev = func.developer;

		return func.call;
	}

	return NULL;
}

// Called when CodeCallback_StartGameType is called
void gsc_onStartGameType() {
	match_onStartGameType();
}
unsigned short CodeCallback_StartGameType_Win32(int paramcount) {
	int handle; ASM( movr, handle, "eax" );
	gsc_onStartGameType();
	unsigned short ret;
	ASM_CALL(RETURN_SHORT(ret), 0x00482080, 1, EAX(handle), PUSH(paramcount));
	return ret;
}
void CodeCallback_StartGameType_Linux() {
	gsc_onStartGameType();
	ASM_CALL(RETURN_VOID, 0x08118322);
}


// Loading callback handles from scripts
void GScr_LoadGameTypeScript() {
	// Load original callbacks
	ASM_CALL(RETURN_VOID, ADDR(0x00503f90, 0x08110286), 0);

	// Load new custom callbacks
	for (size_t i = 0; i < sizeof(callbacks)/sizeof(callbacks[0]); i++)
	{
		callback_t *cb = &callbacks[i];
		*cb->variable = Scr_GetFunctionHandle(cb->scriptName, cb->functionName, cb->isNeeded);
	}
}

// Counts the script programs, a new one is loaded with every map
static int gsc_scriptId = 0;

/** Id of the running script program. Keep it with a function of the script that is called later (a web response). */
int gsc_getScriptId() {
	return gsc_scriptId;
}

/**
 * True if a function of the script program with this id can be called. A function is only a position in the program: after
 * a map change another function can be there. After a round restart (map_restart(true)) the program is the same.
 */
bool gsc_isCallbackValid(int scriptId) {
	return scriptId == gsc_scriptId && Scr_IsSystemActive();
}


// Called on map restart / fast restart (bComplete is 1), and for gsc map restart with persist variables (bComplete is 0)
void Scr_ShutdownSystem(uint8_t sys, int bComplete) {
	Com_Printf("Shutting down script system (complete: %d)\n", bComplete);

	if (bComplete)
		gsc_scriptId++;

	gsc_scoreboard_onScriptShutdown(bComplete != 0);
	gsc_context_menu_onScriptShutdown(bComplete != 0);
	gsc_teams_onScriptShutdown(bComplete != 0);
	playercolor_onScriptShutdown(bComplete != 0);
	gsc_struct_onScriptShutdown();

	WL(
		ASM_CALL(RETURN_VOID, 0x00482870, 1, PUSH(bComplete)),
		ASM_CALL(RETURN_VOID, 0x08084522, 2, PUSH(sys), PUSH(bComplete))
	)
}
void Scr_ShutdownSystem_Win32(int bComplete) {
	Scr_ShutdownSystem(0, bComplete);
}


/**
 * Called before a map change, restart or shutdown that can be triggered from a script or a command.
 * Returns true to proceed, false to cancel the operation. Return value is ignored when shutdown is true.
 * @param fromScript true if map change was triggered from a script, false if from a command.
 * @param bComplete true if map change or restart is complete, false if it's a round restart so persistent variables are kept.
 * @param shutdown true if the server is shutting down, false otherwise.
 * @param source the source of the map change or restart.
 */
bool gsc_beforeMapChangeOrRestart(bool fromScript, bool bComplete, bool shutdown, sv_map_change_source_e source) {
	
	bool allowMapChange = true;

	// Call the OnStopGameType callback if it exists
	if (codecallback_OnStopGameType && Scr_IsSystemActive())
	{
		// Convert source to string
		const char* sourceStr = sv_map_change_source_to_string(source);

		Com_DPrintf("------- StopGameType(fromScript: %d, bComplete: %d, shutdown: %d, source: %s) -------\n", fromScript, bComplete, shutdown, sourceStr);
		Scr_AddString(sourceStr);
		Scr_AddBool(shutdown);
		Scr_AddBool(bComplete);
		Scr_AddBool(fromScript);
		Scr_AddExecThread(codecallback_OnStopGameType, 4);
		
		const char* typeName = Scr_GetTypeName(0);
		if (typeName != NULL && strcmp(typeName, "int") == 0) { // function might return undefined
			int returnValue = Scr_GetInt(0);		
			if (returnValue == 0) {
				allowMapChange = false;
			}
		}

		Scr_ClearOutParams();

		Com_DPrintf("------- StopGameType returned allowMapChange: %d -------\n", allowMapChange);
	}

	if (!allowMapChange && shutdown == false && gsc_allowOneTimeLevelChange == false) {
		Com_Printf("Map change is disabled (prevented by script)\n");
		return false;
	}

	gsc_allowOneTimeLevelChange = false;

	return true;
}


// Extended obituary(victim, attacker, sWeapon, sMeansOfDeath [, icon1, icon2, icon3, icon4]):
// the icons are shaders precached with precacheShader (wallbang, no-scope, headshot, ...), undefined or "" is
// skipped. The CoD2x client then shows the weapon icon and the icons behind it - also with a headshot or melee,
// where vanilla shows only the icon of the means of death (pass "killiconheadshot" to keep it), see
// CL_DeathMessagePrint in text.cpp.
// Only the mod turns it on: without icons (old mods) the event is left as vanilla and every client shows the
// vanilla killfeed. Vanilla clients do not read the fields:
//   es->weapon      (7 bits)  weapon index, also when eventParm is 0x80 + means of death (melee, headshot, ...)
//   es->obituaryIcons (dmgFlags, 32 bits) shader index (CS_SHADERS, 1 .. 127) of the icons, 8 bits each, icon1 in the lowest
#define OBITUARY_ICONS_MAX 4

static void Obituary_SetExtendedIcons(gentity_t* ent)
{
	int icons = 0;
	int count = 0;
	unsigned int numParams = Scr_GetNumParam();
	for (unsigned int i = 4; i < numParams && count < OBITUARY_ICONS_MAX; i++) {
		if (Scr_GetType(i) == 0) // undefined
			continue;
		const char* shader = Scr_GetString(i);
		if (!shader[0])
			continue;
		icons |= (G_ShaderIndex(shader) & 0xff) << (8 * count);
		count++;
	}
	if (!icons)
		return;

	ent->s.weapon = G_GetWeaponIndexForName(Scr_GetString(2)) & 0x7f;
	ent->s.obituaryIcons = icons;
}

// 0050ff70    struct gentity_s* G_TempEntity(float const* origin, int32_t event)
// Hooked only in GScr_Obituary, for the EV_OBITUARY event entity.
gentity_t* GScr_Obituary_G_TempEntity(const float* origin, int event)
{
	// Call the original function
	gentity_t* ent = G_TempEntity(origin, event);

	// CoD2x: weapon and extra icons for the killfeed of CoD2x clients
	Obituary_SetExtendedIcons(ent);
	// CoD2x: End

	return ent;
}


// 004fe890    void ClientDisconnect(int32_t clientNum)
// Hooked in SV_FreeClient (Linux 0808e1ea), the only place that calls it: a client left, his slot can have another one in the same frame.
static void ClientDisconnect(int clientNum)
{
	// Call the original function (runs CodeCallback_PlayerDisconnect of the scripts)
	ASM_CALL(RETURN_VOID, ADDR(0x004fe890, 0x080f94ce), 1, PUSH(clientNum));

	// CoD2x: Nothing of him is left for the next one in the slot
	gsc_scoreboard_onClientDisconnect(clientNum);
	gsc_context_menu_onClientDisconnect(clientNum);
	gsc_teams_onClientDisconnect(clientNum);
	playercolor_onClientDisconnect(clientNum);
	server_data_onClientDisconnect(clientNum);
	// CoD2x: End
}


// Command "mr <serverId> <menu index> <response>" of a client: the scripts get it as the notify "menuresponse"
// 00503920    void Cmd_MenuResponse_f(void* ent)
static void Cmd_MenuResponse_f(gentity_t* ent)
{
	// CoD2x: A clicked item of a context menu
	if (Cmd_Argc() == 4 && gsc_context_menu_isResponse(Cmd_Argv(3))) {
		if (!gsc_context_menu_checkResponse(cmd_argv[3])) {
			Com_DPrintf("Context menu: the clicked player has left, '%s' is ignored\n", Cmd_Argv(3));
			return;
		}
		gsc_scoreboard_sendSoon();	// what the script changes by it
	}
	// CoD2x: End

	// Call the original function
	ASM_CALL(RETURN_VOID, ADDR(0x00503920, 0x08100d16), 1, PUSH(ent));
}


/** Called every frame on frame start. */
void gsc_frame() {
	gsc_player_frame();
	gsc_hudelem_frame();
	gsc_http_frame();
	gsc_websocket_frame();
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void gsc_init() {
	gsc_http_init();
	gsc_websocket_init();
}

/** Called before the entry point is called. Used to patch the memory. */
void gsc_patch()
{
    patch_call(ADDR(0x46E7BF, 0x08070BE7), (int)Scr_GetCustomFunction);
    patch_call(ADDR(0x46EA03, 0x08070E0B), (int)Scr_GetCustomMethod);
	patch_call(ADDR(0x5043fa, 0x0811048c), (int)GScr_LoadGameTypeScript);
	patch_call(ADDR(0x00507e9b, 0x08113186), (int)GScr_Obituary_G_TempEntity); // GScr_Obituary
	gsc_hudelem_patch();
	gsc_struct_patch();
	patch_call(ADDR(0x00503c03, 0x08100f81), (int)Cmd_MenuResponse_f); // ClientCommand
	patch_call(ADDR(0x00453b7d, 0x0808e21b), (int)ClientDisconnect); // SV_FreeClient
	patch_call(ADDR(0x004fc874, 0x08109572), (int)WL(Scr_ShutdownSystem_Win32, Scr_ShutdownSystem));

	WL(
		patch_call(0x004fc79a, (unsigned int)CodeCallback_StartGameType_Win32),
		patch_call(0x08109499, (unsigned int)CodeCallback_StartGameType_Linux);
	);
}