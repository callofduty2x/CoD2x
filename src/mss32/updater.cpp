// http_download.h pulls in mongoose -> winsock2.h, which must be included before windows.h.
#include "../shared/http_download.h"

#include "updater.h"
#include "ownerdraw_announcements.h"
#include "ownerdraw_release_notes.h"
#include "ownerdraw_web_image.h"

#include <windows.h>
#include <shellapi.h>

#include "shared.h"
#include "freeze.h"
#include "hwid.h"
#include "system.h"
#include "system_trace.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_net.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_shared.h"
#include "../shared/updater_https.h"
#include "../shared/updater_server.h"
#include "../shared/error.h"
#include "../shared/files.h"

#define UPDATER_DOWNLOAD_MAX_RETRIES 3      // client: an incomplete file is downloaded again


#define cl_updateAvailable (*(dvar_t **)(0x0096b644))
#define cl_updateVersion (*(dvar_t **)(0x0096b640))
#define cl_updateOldVersion (*(dvar_t **)(0x0096b64c))
#define cl_updateFiles (*(dvar_t **)(0x0096b5d4))

static int          updater_lastClientState = -1;
static int          updater_lastMainMenuClosed = 0;
static bool         updater_waitingForResponse = false;
static int          updater_waitingForResponseRepeats = 0;
static DWORD        updater_waitingForResponseTime = 0;
static bool         updater_forcedUpdate = false;

// Client: the check of CL_Init was sent (updater_startupCheck), the first main menu does not send another one
static bool         updater_startupCheckSent = false;

// Debug builds: JSON file used as the response of the update check of the client, the master server is not asked
// (path relative to the game folder). To test the update dialog and the panel of the main menu:
//   +set cl_updateTestFile ../../tests/announcements/content.json
#if DEBUG
static dvar_t*      cl_updateTestFile = NULL;
#endif

extern dvar_t *cl_hwid;
extern dvar_t *cl_hwid2;
extern char hwid_old[33];
extern char hwid_regid[33];
extern char hwid_changed_diff[1024];
extern int hwid_changed_count;


static void updater_showForceUpdateDialog() {
    Com_Error(ERR_DROP, "Update required\n\nA new version of CoD2x must be installed.\nPlease update to version %s.\n", cl_updateVersion->value.string);
}

// Client: downloads the DLL, blocks until it is done (the update dialog waits for it). An incomplete file is
// downloaded again.
static bool updater_downloadDll(const char *url, const char *downloadPath, bool verify, char *errorBuffer, size_t errorBufferSize) {
    HttpDownload download;
    for (int retry = 0; ; retry++) {
        if (!download.download(url, downloadPath, "MZ", verify) && !download.isInterrupted()) {
            snprintf(errorBuffer, errorBufferSize, "Failed to download '%s': %s.", url, download.getError().c_str());
            return false;
        }

        if (download.getTotal() == 0) {
            snprintf(errorBuffer, errorBufferSize, "Failed to retrieve content length for URL '%s'.", url);
            return false;
        }

        if (download.isComplete())
            return true;

        if (retry >= UPDATER_DOWNLOAD_MAX_RETRIES) {
            snprintf(errorBuffer, errorBufferSize, "File download incomplete: expected %u bytes, got %u bytes.", (unsigned int)download.getTotal(), (unsigned int)download.getDownloaded());
            return false;
        }
    }
}


// Path of the file next to the executable
static std::string updater_getDllPath(const char* fileName) {
    return std::string(EXE_DIRECTORY_PATH) + "\\" + fileName;
}

/** Swaps the running DLL with the downloaded file (updater_server_replaceFile). */
bool updater_swapFile(const char *dllFilePathNew, std::string* error) {
    char errorBuffer[1024];
    std::string oldPath = updater_getDllPath("mss32_old.dll");
    std::string currentPath = updater_getDllPath("mss32.dll");
    const char* dllFilePathCurrent = currentPath.c_str();

    // Rename the existing DLL. An instance that was not restarted since the last update still runs
    // mss32_old.dll, the file can't be replaced then.
    if (!MoveFileEx(dllFilePathCurrent, oldPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        oldPath = updater_getDllPath(("mss32_old_" + std::to_string(GetCurrentProcessId()) + ".dll").c_str());

        if (!MoveFileEx(dllFilePathCurrent, oldPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            snprintf(errorBuffer, sizeof(errorBuffer), "Error renaming DLL from '%s' to '%s' (error %lu).", dllFilePathCurrent, oldPath.c_str(), GetLastError());
            *error = errorBuffer;
            return false;
        }
    }
    const char* dllFilePathOld = oldPath.c_str();

    // Rename the new DLL to the original name
    if (!MoveFileEx(dllFilePathNew, dllFilePathCurrent, FALSE)) {
        snprintf(errorBuffer, sizeof(errorBuffer), "Error copying new DLL from '%s' to '%s' (error %lu).", dllFilePathNew, dllFilePathCurrent, GetLastError());
        *error = errorBuffer;

        // Attempt to restore the original DLL name
        MoveFileEx(dllFilePathOld, dllFilePathCurrent, MOVEFILE_REPLACE_EXISTING);
        return false;
    }

    // Schedule the deletion of the old DLL
    // Since the DLL is locked by the application, we can't delete it immediately
    if (!MoveFileEx(dllFilePathOld, NULL, MOVEFILE_DELAY_UNTIL_REBOOT)) {
        // Since its possible to execute only with admin rights, dont show error
        //snprintf(errorBuffer, errorBufferSize, "Error scheduling old DLL deletion: '%s'.", dllFilePathOld);
        //return false;
    }

    return true;
}


static bool updater_downloadAndReplaceDllFile(const char *url, bool verify, char *errorBuffer, size_t errorBufferSize) {
    std::string newPath = updater_getDllPath("mss32_new.dll");
    if (!updater_downloadDll(url, newPath.c_str(), verify, errorBuffer, errorBufferSize))
        return false;

    std::string error;
    if (!updater_server_replaceFile(newPath.c_str(), &error)) {
        snprintf(errorBuffer, errorBufferSize, "%s", error.c_str());
        return false;
    }
    return true;
}


/** Called when the DLL is unloaded, the thread would continue in the old code. */
void updater_unload() {
    updater_server_unload();
}


static bool updater_resolveServerAddress() {
    // Resolve the Auto-Update server address if not already resolved
    if (updater_server_address.type == NA_INIT)
    {
        Com_DPrintf("Resolving AutoUpdate Server %s...\n", SERVER_UPDATE_URI);
        if (!NET_StringToAdr(SERVER_UPDATE_URI, &updater_server_address))
        {
            Com_Printf("\nFailed to resolve AutoUpdate server %s.\n", SERVER_UPDATE_URI);
            return false;
        }

        updater_server_address.port = BigShort(SERVER_UPDATE_PORT); // Swap the port bytes

        Com_DPrintf("AutoUpdate resolved to %s\n", NET_AdrToString(updater_server_address));
    }
    return true;
}



// Sends the HTTPS update check with the same data as the UDP request (runs on a background thread).
// If it fails, the UDP request is sent as a fallback. downloadImages: the pictures of the content are downloaded too.
// Returns false when a check is already running.
static bool updater_sendHttpsRequest(bool periodic, bool downloadImages = false) {
    UpdaterHttpsRequest request;
    request.periodic = periodic;
    request.downloadImages = downloadImages;

    if (dedicated->value.integer == 0) // Client
    {
        char CDKeyHash[34];
        CL_BuildMd5StrFromCDKey(CDKeyHash);

        request.type = "client";
        request.cdkeyHash = CDKeyHash;
        request.regid = hwid_regid;
        request.hasHwid = true;
        request.hwid = cl_hwid ? cl_hwid->value.integer : 0;
        request.hwid2 = cl_hwid2 ? cl_hwid2->value.string : "";
        request.hwid2Old = hwid_old;
        request.hasHwid2DiffCnt = true;
        request.hwid2DiffCnt = hwid_changed_count;
        request.hwid2Diff = hwid_changed_diff;
        request.systemInfo = SYS_VERSION_INFO;
        #if DEBUG
        if (cl_updateTestFile)
            request.testResponseFile = cl_updateTestFile->value.string;
        #endif
    } else {
        request.type = "server";
        request.testUrl = updater_server_getTestUrl();
    }

    if (!updater_https_checkForUpdate(request))
        return false;
    Com_Printf("Auto-Updater: Checking for updates...\n");
    return true;
}

// This function is called on startup to check for updates
// Original func: 0x0041162f
bool updater_sendRequest() {

    // Resolve the Auto-Update server address if not already resolved
    updater_resolveServerAddress();

    Com_Printf("Auto-Updater: Checking for updates...\n");

    char udpPayload[4096];

    if (dedicated->value.integer == 0) // Client
    {
        int hwid = cl_hwid ? cl_hwid->value.integer : 0;
        const char* hwid2 = cl_hwid2 ? cl_hwid2->value.string : "";

        char CDKeyHash[34];
        CL_BuildMd5StrFromCDKey(CDKeyHash);

        char hwid_changed_diff_escaped[1024] = {};
        // Escape the hwid_changed_diff for use in the UDP payload
        for (size_t i = 0; i < sizeof(hwid_changed_diff) - 1 && hwid_changed_diff[i] != '\0'; ++i) {
            if (hwid_changed_diff[i] == '"') {
                hwid_changed_diff_escaped[i] = '\'';
            } else {
                hwid_changed_diff_escaped[i] = hwid_changed_diff[i];
            }
        }

        char data[2048] = {0};
        snprintf(data, sizeof(data), "\"%s\" \"%s\" \"%i\" \"%s\" \"%s\" \"%i\" \"%s\" \"%s\"",
            CDKeyHash, hwid_regid, hwid, hwid2, hwid_old, hwid_changed_count, hwid_changed_diff_escaped, SYS_VERSION_INFO);

        // Base64 encode the data
        char encodedData[2800] = {0};
        int base64status = base64_encode((const uint8_t*)data, strlen(data), encodedData, sizeof(encodedData));
        if (base64status < 0) {
            SHOW_ERROR("Failed to encode data for Auto-Update request.");
            exit(1);
        }

        // Calculate the CRC16 of the data
        uint16_t crc = crc16_ccitt((const uint8_t*)encodedData, strlen(encodedData));

        // Format the UDP payload
        snprintf(udpPayload, sizeof(udpPayload),
            "getUpdateInfo3 \"CoD2x MP\" \"" APP_VERSION "\" \"win-x86\" \"client\" \"%04x\" \"%s\"\n",
            crc, encodedData);

    } else {
        // Server
        snprintf(udpPayload, sizeof(udpPayload),
            "getUpdateInfo2 \"CoD2x MP\" \"" APP_VERSION "\" \"win-x86\" \"server\"\n");
    }



    bool status = NET_OutOfBandPrint(NS_CLIENT, updater_server_address, udpPayload);

    updater_waitingForResponse = true;
    updater_waitingForResponseTime = GetTickCount();

    Com_Printf("-----------------------------------\n");

    return status;
}


/** Process the update check response (from UDP or HTTPS) */
void updater_processResponse(int updateAvailable, const char* updateFile, const char* newVersionString)
{
    Com_Printf("-----------------------------------\n");

    updater_waitingForResponse = false;
    updater_waitingForResponseRepeats = 0;

    hwid_clearRegistryFromHWIDChange();

    if (updateAvailable) {
        Com_Printf("CoD2x: Update available: %s -> %s\n", APP_VERSION, newVersionString);

        // Server
        if (dedicated->value.integer > 0) {
            updater_server_startUpdate(updateFile, newVersionString);

        // Client
        } else {
            Dvar_SetBool(cl_updateAvailable, 1);
            Dvar_SetString(cl_updateFiles, updateFile);
            Dvar_SetString(cl_updateVersion, newVersionString);
            Dvar_SetString(cl_updateOldVersion, APP_VERSION);

            // Forced update
            if (updateAvailable == 2) {
                updater_forcedUpdate = true;

                if (dedicated->value.integer == 0 && clientState > CLIENT_STATE_DISCONNECTED && clientState < CLIENT_STATE_CONNECTED && demo_isPlaying == 0) {
                    updater_showForceUpdateDialog();
                }
            }
        }

    } else {
        Com_Printf("CoD2x: No updates available.\n");

        if (dedicated->value.integer == 0) {
            Dvar_SetBool(cl_updateAvailable, 0);
        }
    }

    Com_Printf("-----------------------------------\n");
}


// Called on the main thread when the HTTPS update check has finished
static void updater_processHttpsResult(const UpdaterHttpsResult& result)
{
    // Client: events and announcements for the panel of the main menu, changes of the update for the update dialog
    if (dedicated->value.integer == 0) {
        if (result.ok) {
            // Pictures downloaded with the check are shown together with the text
            for (const auto* items : { &result.events, &result.announcements }) {
                for (const UpdaterContentItem& item : *items)
                    ownerdraw_web_image_add(item.imageUrl.c_str(), item.imageData);
            }
            ownerdraw_announcements_setContent(result.events, result.announcements);
            ownerdraw_release_notes_setChangeList(result.changeList);
        } else {
            // The UDP response has no change list
            ownerdraw_release_notes_setChangeList(std::vector<std::string>());
        }
    }

    updater_server_processHttpsResult(result);
}


/**
 * Client: replaces mss32.dll with the one of another version (an update or a chosen version), the game has to be restarted then.
 * Blocks until it is downloaded. Returns only when it is installed, else it ends in Com_Error.
 * verify: false only for a test master server (http).
 */
void updater_install(const char* url, const char* version, bool verify) {
    char errorBuffer[1024];
    freeze_setMainThreadBlocked(true); // no frames during the download, it can take minutes
    bool ok = updater_downloadAndReplaceDllFile(url, verify, errorBuffer, sizeof(errorBuffer));
    freeze_setMainThreadBlocked(false);
    if (!ok) {
        error_report(ERROR_KIND_COD2X_UPDATE, std::string("CoD2x update ") + version + " not installed: " + errorBuffer);
        Com_Error(ERR_DROP, "Failed to download and replace file.\n\n%s", errorBuffer);
    }
}

/** Client: starts the game again with the same command line and ends this one. */
void updater_restartGame() {
    ShellExecute(NULL, "open", EXE_PATH, EXE_COMMAND_LINE, NULL, SW_SHOWNORMAL);
    system_trace_stop(); // of a running lagometer recording, it can not be stopped when the process ends
    ExitProcess(0);
}

// This function is called when the user confirms the update dialog
// Original func: 0x0053bc40
static void updater_dialogConfirmed() {
    updater_install(cl_updateFiles->value.string, cl_updateVersion->value.string);
    updater_restartGame();
}



static void updater_checkForUpdate() {
    // Client always, server only if there is something to apply
    if (dedicated->value.integer == 0 || updater_server_isCheckEnabled()) {
        updater_sendHttpsRequest(false);
    }
}


/**
 * Client: the first check, sent by CL_Init where the original game asked its update server - before the renderer is
 * loaded and the main menu is shown. Loading the game takes a while, the text and the pictures of the main menu are
 * usually downloaded meanwhile and shown with its first frame. Replaces the call of AutoUpdateServer (0x0041162f).
 */
static void updater_startupCheck() {
    updater_startupCheckSent = updater_sendHttpsRequest(false, true);
}

/** Called on renderer load (also after vid_restart) */
void updater_renderer() {
    updater_lastClientState = -1; // Reset last client state to ensure we check for updates on next frame
}

/** Called every frame on frame start. */
void updater_frame() {
    // If the forced update is available and player leaves main menu, show error
    if (updater_forcedUpdate && dedicated->value.integer == 0 && clientState > CLIENT_STATE_DISCONNECTED && clientState < CLIENT_STATE_CONNECTED && demo_isPlaying == 0) {
        updater_showForceUpdateDialog();
    }

    // If player disconnect (so main menu is opened), check for updates again
    if (clientState != updater_lastClientState && clientState == CLIENT_STATE_DISCONNECTED) {
        updater_waitingForResponseRepeats = 0;
        if (updater_startupCheckSent)
            updater_startupCheckSent = false; // the first main menu, checked by CL_Init
        else
            updater_checkForUpdate(); // Check for updates again
    }

    // If we opened main menu while we were connected to the server, check for updates
    if (clientState == CLIENT_STATE_ACTIVE && !cg.isMainMenuClosed && cg.isMainMenuClosed != updater_lastMainMenuClosed) {
        updater_waitingForResponseRepeats = 0;
        updater_checkForUpdate(); // Check for updates again
    }

    // We did not receive a response from the Auto-Update server within 5 seconds
    if (updater_waitingForResponse && (GetTickCount() - updater_waitingForResponseTime) > 5000 && updater_waitingForResponseRepeats < 5) {
        Com_Printf("Auto-Updater: Request timed out.\n");
        // Check again for updates
        updater_waitingForResponse = false;
        updater_waitingForResponseRepeats++;
        updater_checkForUpdate();
    }

    // Result of the HTTPS update check (the request runs on a background thread)
    UpdaterHttpsResult httpsResult;
    if (updater_https_pollResult(&httpsResult)) {
        updater_processHttpsResult(httpsResult);
    }

    updater_server_frame();

    // Running dedicated server checks for updates regularly
    if (dedicated->value.integer > 0 && updater_https_isPeriodicCheckDue() && updater_server_isCheckEnabled()) {
        updater_sendHttpsRequest(true);
    }

    updater_lastClientState = clientState;
    updater_lastMainMenuClosed = cg.isMainMenuClosed; // Update last main menu closed state
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void updater_init() {
    updater_server_init();

    #if DEBUG
    cl_updateTestFile = Dvar_RegisterString("cl_updateTestFile", "", (dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    #endif

    // Backups of instances that were restarted since, a file in use can't be removed
    files_removeOld(EXE_DIRECTORY_PATH, "mss32_old_", ".dll", UPDATER_SERVER_FILE_MAX_AGE_SECONDS);
}

/** Called before the entry point is called. Used to patch the memory. */
void updater_patch() {

    updater_server_patch();

    // Hook function that was called when update UDP packet was received from update server
    patch_call(0x0040ef9c, (unsigned int)&updater_server_updatePacketResponse);
    // Hook function was was called when user confirm the update dialog (it previously open url)
    patch_jump(0x0053bc40, (unsigned int)&updater_dialogConfirmed);

    // Original call to function that sends request to update server (CL_Init, before the renderer is loaded)
    patch_call(0x0041162f, (unsigned int)&updater_startupCheck);

}
