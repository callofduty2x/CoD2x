// http_download.h pulls in mongoose -> winsock2.h, which must be included before windows.h.
#include "../shared/http_download.h"

#include "updater.h"
#include "ownerdraw_announcements.h"
#include "ownerdraw_release_notes.h"
#include "ownerdraw_web_image.h"

#include <windows.h>
#include <shellapi.h>
#include <wininet.h>

#include "shared.h"
#include "hwid.h"
#include "system.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_net.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_shared.h"
#include "../shared/updater_https.h"
#include "../shared/error.h"
#include "../shared/files.h"

// A file of an interrupted download or an unused backup is removed after this time
#define UPDATER_FILE_MAX_AGE_SECONDS 3600


#define cl_updateAvailable (*(dvar_t **)(0x0096b644))
#define cl_updateVersion (*(dvar_t **)(0x0096b640))
#define cl_updateOldVersion (*(dvar_t **)(0x0096b64c))
#define cl_updateFiles (*(dvar_t **)(0x0096b5d4))

#define clientState                   (*((clientState_e*)0x00609fe0))
#define demo_isPlaying                (*((int*)0x0064a170))

int                 updater_lastClientState = -1;
int                 updater_lastMainMenuClosed = 0;
bool                updater_waitingForResponse = false;
int                 updater_waitingForResponseRepeats = 0;
DWORD               updater_waitingForResponseTime = 0;
bool                updater_forcedUpdate = false;
HttpDownload        updater_download;                   // server: runs in background, a running match must not freeze
char                updater_downloadingVersion[64];     // server: version of the running download
std::string         updater_dllStamp;                   // the DLL this process was started from
struct netaddr_s    updater_address = { NA_INIT, {0}, 0, {0} };
dvar_t*             sv_update;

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

static void updater_processResponse(int updateAvailable, const char* updateFile, const char* newVersionString);


void updater_showForceUpdateDialog() {
    Com_Error(ERR_DROP, "Update required\n\nA new version of CoD2x must be installed.\nPlease update to version %s.\n", cl_updateVersion->value.string);
}

bool updater_downloadDLL(const char *url, const char *downloadPath, char *errorBuffer, size_t errorBufferSize, int retryCount = 0) {
    // Initialize WinINet
    HINTERNET hInternet = InternetOpenA("CoD2x " APP_VERSION " Update Downloader", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    if (!hInternet) {
        snprintf(errorBuffer, errorBufferSize, "Failed to initialize WinINet.");
        return false;
    }

    // Open URL
    HINTERNET hFile = InternetOpenUrlA(hInternet, url, NULL, 0, INTERNET_FLAG_RELOAD, 0);
    if (!hFile) {
        snprintf(errorBuffer, errorBufferSize, "Failed to open URL '%s'.", url);
        InternetCloseHandle(hInternet);
        return false;
    }

    // Check HTTP status code
    DWORD statusCode = 0;
    DWORD statusCodeSize = sizeof(statusCode);
    if (!HttpQueryInfoA(hFile, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusCodeSize, NULL)) {
        snprintf(errorBuffer, errorBufferSize, "Failed to query HTTP status code for URL '%s'.", url);
        InternetCloseHandle(hFile);
        InternetCloseHandle(hInternet);
        return false;
    }

    // Handle HTTP errors (e.g., 404 Not Found)
    if (statusCode != 200) {
        snprintf(errorBuffer, errorBufferSize, "HTTP error %lu encountered for URL '%s'.", statusCode, url);
        InternetCloseHandle(hFile);
        InternetCloseHandle(hInternet);
        return false;
    }

    // Retrieve expected file size from the Content-Length header.
    DWORD contentLength = 0;
    DWORD contentLengthSize = sizeof(contentLength);
    if (!HttpQueryInfoA(hFile, HTTP_QUERY_CONTENT_LENGTH | HTTP_QUERY_FLAG_NUMBER, &contentLength, &contentLengthSize, NULL)) {
        snprintf(errorBuffer, errorBufferSize, "Failed to retrieve content length for URL '%s'.", url);
        InternetCloseHandle(hFile);
        InternetCloseHandle(hInternet);
        return false;
    }

    // Create file using CreateFile
    HANDLE hLocalFile = CreateFileA(
        downloadPath,
        GENERIC_WRITE,           // Write access
        FILE_SHARE_READ,         // Allow read sharing
        NULL,                    // Default security
        CREATE_ALWAYS,           // Create new file or overwrite
        FILE_ATTRIBUTE_NORMAL,   // Normal file
        NULL                     // No template
    );

    if (hLocalFile == INVALID_HANDLE_VALUE) {
        snprintf(errorBuffer, errorBufferSize, "Failed to create file at '%s'.", downloadPath);
        InternetCloseHandle(hFile);
        InternetCloseHandle(hInternet);
        return false;
    }

    // Download and write data
    char buffer[4096];
    DWORD bytesRead;
    DWORD bytesWritten;
    DWORD totalBytesDownloaded = 0;

    while (InternetReadFile(hFile, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0) {
        totalBytesDownloaded += bytesRead;
        if (!WriteFile(hLocalFile, buffer, bytesRead, &bytesWritten, NULL)) {
            snprintf(errorBuffer, errorBufferSize, "Failed to write to file '%s'.", downloadPath);
            CloseHandle(hLocalFile);
            InternetCloseHandle(hFile);
            InternetCloseHandle(hInternet);
            return false;
        }

        if (bytesWritten != bytesRead) {
            snprintf(errorBuffer, errorBufferSize, "Mismatch in bytes read and written to file '%s'.", downloadPath);
            CloseHandle(hLocalFile);
            InternetCloseHandle(hFile);
            InternetCloseHandle(hInternet);
            return false;
        }
    }

    // Validate the download integrity
    if (totalBytesDownloaded != contentLength) {
        CloseHandle(hLocalFile);
        InternetCloseHandle(hFile);
        InternetCloseHandle(hInternet);

        // Try again
        retryCount++;

        if (retryCount > 3) {
            snprintf(errorBuffer, errorBufferSize, "File download incomplete: expected %lu bytes, got %lu bytes.", contentLength, totalBytesDownloaded);
            return false; // Too many retries
        }

        return updater_downloadDLL(url, downloadPath, errorBuffer, errorBufferSize, retryCount);
    }

    // Clean up
    CloseHandle(hLocalFile);
    InternetCloseHandle(hFile);
    InternetCloseHandle(hInternet);

    return true; // Success
}


// Path of the file next to the executable
static std::string updater_getDllPath(const char* fileName) {
    return std::string(EXE_DIRECTORY_PATH) + "\\" + fileName;
}

// Server: with the process id, server instances sharing the folder must not write to the same file
static std::string updater_getServerDownloadPath() {
    return updater_getDllPath(("mss32_new_" + std::to_string(GetCurrentProcessId()) + ".dll").c_str());
}

// The DLL on the disk is not the one this process runs: it was already updated by this process or by
// another instance sharing the folder.
static bool updater_isDllReplaced() {
    std::string stamp = files_getStamp(updater_getDllPath("mss32.dll").c_str());
    return !updater_dllStamp.empty() && !stamp.empty() && stamp != updater_dllStamp;
}

// Swaps the running DLL with the downloaded file
static bool updater_swapDllFile(const char *dllFilePathNew, char *errorBuffer, size_t errorBufferSize) {
    std::string oldPath = updater_getDllPath("mss32_old.dll");
    std::string currentPath = updater_getDllPath("mss32.dll");
    const char* dllFilePathCurrent = currentPath.c_str();

    // Rename the existing DLL. An instance that was not restarted since the last update still runs
    // mss32_old.dll, the file can't be replaced then.
    if (!MoveFileEx(dllFilePathCurrent, oldPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        oldPath = updater_getDllPath(("mss32_old_" + std::to_string(GetCurrentProcessId()) + ".dll").c_str());

        if (!MoveFileEx(dllFilePathCurrent, oldPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            snprintf(errorBuffer, errorBufferSize, "Error renaming DLL from '%s' to '%s' (error %lu).", dllFilePathCurrent, oldPath.c_str(), GetLastError());

            return false;
        }
    }
    const char* dllFilePathOld = oldPath.c_str();

    // Rename the new DLL to the original name
    if (!MoveFileEx(dllFilePathNew, dllFilePathCurrent, FALSE)) {
        snprintf(errorBuffer, errorBufferSize, "Error copying new DLL from '%s' to '%s' (error %lu).", dllFilePathNew, dllFilePathCurrent, GetLastError());
        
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

// Replaces the running DLL with the downloaded file, or discards it if another instance was faster
bool updater_replaceDllFile(const char *dllFilePathNew, char *errorBuffer, size_t errorBufferSize) {
    FileLock lock = files_lockFolder(EXE_DIRECTORY_PATH, "update");

    bool ok;
    if (updater_isDllReplaced()) {
        remove(dllFilePathNew); // another instance was faster
        ok = true;
    } else if (lock != FILE_LOCK_NONE) {
        ok = updater_swapDllFile(dllFilePathNew, errorBuffer, errorBufferSize);
    } else {
        // Another instance is installing it right now, or the lock can not be created - the next check tries again
        remove(dllFilePathNew);
        snprintf(errorBuffer, errorBufferSize, "Failed to lock the game folder to replace the DLL.");
        ok = false;
    }

    if (lock != FILE_LOCK_NONE)
        files_unlockFolder(lock);
    return ok;
}


bool updater_downloadAndReplaceDllFile(const char *url, char *errorBuffer, size_t errorBufferSize) {
    std::string newPath = updater_getDllPath("mss32_new.dll");
    if (!updater_downloadDLL(url, newPath.c_str(), errorBuffer, errorBufferSize))
        return false;

    return updater_replaceDllFile(newPath.c_str(), errorBuffer, errorBufferSize);
}


/** Called when the DLL is unloaded, the thread would continue in the old code. */
void updater_unload() {
    updater_download.cancel();
}


// Server: called every frame, finishes the background download when it ends
static void updater_processDownload() {
    HttpDownload::State state = updater_download.getState();
    if (state == HttpDownload::Idle || state == HttpDownload::Running)
        return;

    updater_download.join();

    std::string newPath = updater_getServerDownloadPath();
    char errorBuffer[1024];
    std::string error;
    if (state == HttpDownload::Failed) {
        error = "Download failed: " + updater_download.getError();
    } else if (!updater_download.isComplete()) {
        error = "Download failed: received " + std::to_string(updater_download.getDownloaded()) + " of " + std::to_string(updater_download.getTotal()) + " bytes";
    } else if (updater_replaceDllFile(newPath.c_str(), errorBuffer, sizeof(errorBuffer))) {
        Com_Printf("Successfully downloaded and replaced file.\n");
        Com_Printf("The update will take effect after the next server restart.\n");
        return;
    } else {
        error = std::string("Failed to replace file: ") + errorBuffer;
    }

    Com_Printf("%s\n", error.c_str());
    error_report(ERROR_KIND_COD2X_UPDATE, std::string("CoD2x update ") + updater_downloadingVersion + " not installed: " + error);

    // Tried again with the next update check
    remove(newPath.c_str());
}


bool updater_resolveServerAddress() {
    // Resolve the Auto-Update server address if not already resolved
    if (updater_address.type == NA_INIT)
    {
        Com_DPrintf("Resolving AutoUpdate Server %s...\n", SERVER_UPDATE_URI);
        if (!NET_StringToAdr(SERVER_UPDATE_URI, &updater_address))
        {
            Com_Printf("\nFailed to resolve AutoUpdate server %s.\n", SERVER_UPDATE_URI);
            return false;
        }

        updater_address.port = BigShort(SERVER_UPDATE_PORT); // Swap the port bytes

        Com_DPrintf("AutoUpdate resolved to %s\n", NET_AdrToString(updater_address));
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

    if (dedicated->value.boolean == 0) // Client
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

    if (dedicated->value.boolean == 0) // Client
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



    bool status = NET_OutOfBandPrint(NS_CLIENT, updater_address, udpPayload);

    updater_waitingForResponse = true;
    updater_waitingForResponseTime = GetTickCount();

    Com_Printf("-----------------------------------\n");

    return status;
}


// This function is called when the game receives a response from the Auto-Update server
// Original func: 0x0040ef9c CL_UpdateInfoPacket()
void updater_updatePacketResponse(struct netaddr_s addr)
{
    if (updater_address.type == NA_BAD) {
        Com_DPrintf("Auto-Updater has bad address\n");
        return;
    }

    Com_DPrintf("Auto-Updater response from %s\n", NET_AdrToString(addr));

    if (NET_CompareBaseAdrSigned(&updater_address, &addr))
    {
        Com_DPrintf("Received update packet from unexpected IP.\n");
        return;
    }

    updater_processResponse(atol(Cmd_Argv(1)), Cmd_Argv(2), Cmd_Argv(3));
}


// Process the update check response (from UDP or HTTPS)
static void updater_processResponse(int updateAvailable, const char* updateFile, const char* newVersionString)
{
    Com_Printf("-----------------------------------\n");

    updater_waitingForResponse = false;
    updater_waitingForResponseRepeats = 0;

    hwid_clearRegistryFromHWIDChange();

    if (updateAvailable) {
        Com_Printf("CoD2x: Update available: %s -> %s\n", APP_VERSION, newVersionString);

        // Server
        if (dedicated->value.boolean > 0) {
            if (updater_isDllReplaced()) {
                Com_Printf("The update will take effect after the next server restart.\n");
            } else if (updater_download.getState() == HttpDownload::Idle) {
                Com_Printf("Downloading file '%s' in background.\n", updateFile);
                snprintf(updater_downloadingVersion, sizeof(updater_downloadingVersion), "%s", newVersionString);
                updater_download.start(updateFile, updater_getServerDownloadPath(), "MZ");
            }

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

        if (dedicated->value.boolean == 0) {
            Dvar_SetBool(cl_updateAvailable, 0);
        }
    }

    Com_Printf("-----------------------------------\n");
}


static bool updater_isServerUpdateEnabled() {
    return sv_update->value.boolean && sv_running->value.boolean;
}

// Called on the main thread when the HTTPS update check has finished
static void updater_processHttpsResult(const UpdaterHttpsResult& result)
{
    bool applyUpdate = dedicated->value.boolean == 0 || updater_isServerUpdateEnabled();

    if (result.ok) {
        // A CoD2x downgrade must not be installed before the zPAM versions it can't run are blocked
        bool zpamSafe = zpam_applyManifest(result.zpam);

        // Client: events and announcements for the panel of the main menu, changes of the update for the update dialog
        if (dedicated->value.boolean == 0) {
            // Pictures downloaded with the check are shown together with the text
            for (const auto* items : { &result.events, &result.announcements }) {
                for (const UpdaterContentItem& item : *items)
                    ownerdraw_web_image_add(item.imageUrl.c_str(), item.imageData);
            }
            ownerdraw_announcements_setContent(result.events, result.announcements);
            ownerdraw_release_notes_setChangeList(result.changeList);
        }

        if (applyUpdate && zpamSafe)
            updater_processResponse(result.available, result.url.c_str(), result.version.c_str());
        return;
    }

    Com_Printf("Auto-Updater: Request failed: %s\n", result.error.c_str());

    // The UDP response has no change list
    if (dedicated->value.boolean == 0)
        ownerdraw_release_notes_setChangeList(std::vector<std::string>());

    // Fallback to the legacy UDP request (the master server logs UDP requests from new versions as HTTPS failures)
    if (applyUpdate && !result.periodic) {
        Com_Printf("Auto-Updater: Trying UDP...\n");
        updater_sendRequest();
    }
}


// This function is called when the user confirms the update dialog
// Original func: 0x0053bc40
void updater_dialogConfirmed() {
    char errorBuffer[1024];
    bool ok = updater_downloadAndReplaceDllFile(cl_updateFiles->value.string, errorBuffer, sizeof(errorBuffer));
    if (ok) {
        // Restart the application with command line arguments
        ShellExecute(NULL, "open", EXE_PATH, EXE_COMMAND_LINE, NULL, SW_SHOWNORMAL);
        ExitProcess(0);
    } else {
        error_report(ERROR_KIND_COD2X_UPDATE, std::string("CoD2x update ") + cl_updateVersion->value.string + " not installed: " + errorBuffer);
        Com_Error(ERR_DROP, "Failed to download and replace file.\n\n%s", errorBuffer);
    }
}



// zPAM is checked on server start even if no map is running yet
static bool updater_isServerCheckEnabled() {
    return updater_isServerUpdateEnabled() || zpam_isUpdateCheckNeeded();
}

void updater_checkForUpdate() {
    // Client always, server only if there is something to apply
    if (dedicated->value.boolean == 0 || updater_isServerCheckEnabled()) {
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

    updater_processDownload();

    // Running dedicated server checks for updates regularly
    if (dedicated->value.boolean > 0 && updater_https_isPeriodicCheckDue() && updater_isServerCheckEnabled()) {
        updater_sendHttpsRequest(true);
    }

    updater_lastClientState = clientState;
    updater_lastMainMenuClosed = cg.isMainMenuClosed; // Update last main menu closed state
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void updater_init() {
    sv_update = Dvar_RegisterBool("sv_update", true, (dvarFlags_e)(DVAR_CHANGEABLE_RESET));

    #if DEBUG
    cl_updateTestFile = Dvar_RegisterString("cl_updateTestFile", "", (dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    #endif

    // Interrupted downloads and backups of instances that were restarted since, a file in use can't be removed
    files_removeOld(EXE_DIRECTORY_PATH, "mss32_new", ".dll", UPDATER_FILE_MAX_AGE_SECONDS);
    files_removeOld(EXE_DIRECTORY_PATH, "mss32_old_", ".dll", UPDATER_FILE_MAX_AGE_SECONDS);
}

/** Called before the entry point is called. Used to patch the memory. */
void updater_patch() {

    updater_dllStamp = files_getStamp(updater_getDllPath("mss32.dll").c_str());

    // Hook function that was called when update UDP packet was received from update server
    patch_call(0x0040ef9c, (unsigned int)&updater_updatePacketResponse);
    // Hook function was was called when user confirm the update dialog (it previously open url)
    patch_jump(0x0053bc40, (unsigned int)&updater_dialogConfirmed);

    // Original call to function that sends request to update server (CL_Init, before the renderer is loaded)
    patch_call(0x0041162f, (unsigned int)&updater_startupCheck);

}