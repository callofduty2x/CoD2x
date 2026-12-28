// http_download.h pulls in mongoose -> winsock2.h, which must be included before windows.h.
#include "http_download.h"

#include "updater_server.h"

#include <stdio.h>
#include <time.h>
#include <string>
#if COD2X_WIN32
    #include <windows.h>
#else
    #include <unistd.h>
#endif

#include "shared.h"
#if COD2X_WIN32
    #include "../mss32/main.h"      // EXE_DIRECTORY_PATH
#else
    #include "../linux/main.h"      // LIB_PATH, LIB_FOLDER_PATH
#endif
#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_net.h"
#include "cod2_cmd.h"
#include "updater_https.h"
#include "zpam.h"
#include "error.h"
#include "files.h"


struct netaddr_s updater_server_address = { NA_INIT, {0}, 0, {0} };

static dvar_t*      sv_update = NULL;
// Debug builds: url the update check of the server is sent to instead of the master server, for a test master server
// ("http://127.0.0.1:8080/api/updater/check"). The command sv_updateCheck checks again right away. See tools/fake_master.py.
#if DEBUG
static dvar_t*      sv_updateUrl = NULL;
#endif
static HttpDownload updater_server_download;                // runs in background, a running match must not freeze
static char         updater_server_downloadingVersion[64];  // version of the running download
static time_t       updater_server_downloadStartTime;
// The DLL / library this process was started from. Not a std::string: on Linux it is set by the constructor of the library
// (preload_init), before the constructors of the global objects run - they would empty it again.
static char         updater_server_fileStamp[64];


// The running DLL / library
static std::string updater_server_getFilePath() {
    return WL(std::string(EXE_DIRECTORY_PATH) + "\\mss32.dll", std::string(LIB_PATH));
}

// With the process id, server instances sharing the folder must not write to the same file
static std::string updater_server_getDownloadPath() {
    return WL(std::string(EXE_DIRECTORY_PATH) + "\\mss32_new_" + std::to_string(GetCurrentProcessId()) + ".dll",
              std::string(LIB_PATH) + ".new." + std::to_string(getpid()));
}

// The file on the disk is not the one this process runs: it was already updated by this process or by another
// instance sharing the folder. Replacing it again would overwrite the backup.
static bool updater_server_isFileReplaced() {
    std::string stamp = files_getStamp(updater_server_getFilePath().c_str());
    return updater_server_fileStamp[0] && !stamp.empty() && stamp != updater_server_fileStamp;
}

/**
 * Writes a line to the console, on Linux also to libCoD2x.so.log, so admins can see what happened to the file.
 * Returns the message.
 */
std::string updater_server_log(const char* format, ...) {
    char message[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    Com_Printf("%s\n", message);
    #if COD2X_LINUX
    updater_logToFile(message);
    #endif

    return message;
}


/**
 * Replaces the running DLL / library with the downloaded file, or discards it if another instance was faster.
 * The running process keeps the old file open.
 */
bool updater_server_replaceFile(const char* newPath, std::string* error) {
    FileLock lock = files_lockFolder(WL(EXE_DIRECTORY_PATH, LIB_FOLDER_PATH), "update");

    bool ok;
    if (updater_server_isFileReplaced()) {
        #if COD2X_LINUX
        updater_server_log("'%s' was replaced by another server instance", LIB_PATH);
        #endif
        remove(newPath); // another instance was faster
        ok = true;
    } else if (lock != FILE_LOCK_NONE) {
        ok = updater_swapFile(newPath, error);
    } else {
        // Another instance is installing it right now, or the folder can not be locked - the next check tries again
        remove(newPath);
        *error = WL(std::string("Failed to lock the game folder to replace the DLL."),
                    std::string("Failed to lock the folder of ") + LIB_PATH + " to replace it");
        ok = false;
    }

    if (lock != FILE_LOCK_NONE)
        files_unlockFolder(lock);
    return ok;
}


// Starts the download of the new file in background
static void updater_server_startDownload(const char* url, const char* version) {
    std::string newPath = updater_server_getDownloadPath();

    #if COD2X_WIN32
    Com_Printf("Downloading file '%s' in background.\n", url);
    #else
    updater_logHold(version);
    updater_server_log("==== Update Started ===============================================");
    updater_server_log("Current Version: %s", APP_VERSION);
    updater_server_log("New Version:     %s", version);
    updater_server_log("Url:             %s", url);
    updater_server_log("Destination:     %s", newPath.c_str());
    #endif

    snprintf(updater_server_downloadingVersion, sizeof(updater_server_downloadingVersion), "%s", version);
    updater_server_downloadStartTime = time(NULL);
    // Debug builds with sv_updateUrl: the file of a local test master server (http) is taken too
    updater_server_download.start(url, newPath, WL("MZ", "\x7f" "ELF"), updater_server_getTestUrl().empty());
}

/** Server: an update is available, the download starts unless it is already running or installed. */
void updater_server_startUpdate(const char* url, const char* version) {
    if (updater_server_isFileReplaced()) {
        Com_Printf(WL("The update will take effect after the next server restart.\n", "New version will be loaded after application restart.\n"));
    } else if (updater_server_download.getState() == HttpDownload::Idle) {
        updater_server_startDownload(url, version);
    }
}

// Finishes the background download when it ends
static void updater_server_processDownload() {
    HttpDownload::State state = updater_server_download.getState();
    if (state == HttpDownload::Idle || state == HttpDownload::Running)
        return;

    updater_server_download.join();

    #if COD2X_LINUX
    updater_server_log("Downloaded:      %u bytes in %d seconds", (unsigned int)updater_server_download.getDownloaded(), (int)(time(NULL) - updater_server_downloadStartTime));
    #endif

    std::string newPath = updater_server_getDownloadPath();
    std::string error;
    if (state == HttpDownload::Failed) {
        error = updater_server_log("Download failed: %s", updater_server_download.getError().c_str());
    } else if (!updater_server_download.isComplete()) {
        error = updater_server_log("Download failed: received %u of %u bytes", (unsigned int)updater_server_download.getDownloaded(), (unsigned int)updater_server_download.getTotal());
    } else if (!updater_server_replaceFile(newPath.c_str(), &error)) {
        #if COD2X_WIN32
        error = "Failed to replace file: " + error;
        Com_Printf("%s\n", error.c_str());
        #endif
    } else {
        #if COD2X_WIN32
        Com_Printf("Successfully downloaded and replaced file.\n");
        Com_Printf("The update will take effect after the next server restart.\n");
        #else
        updater_server_log("Update %s installed, it will be loaded after application restart", updater_server_downloadingVersion);
        updater_server_log("===================================================================");
        updater_logRelease();
        #endif
        return;
    }

    // Tried again with the next update check
    remove(newPath.c_str());
    #if COD2X_LINUX
    updater_server_log("Update %s not installed", updater_server_downloadingVersion);
    updater_server_log("===================================================================");
    updater_logDrop();
    #endif
    error_report(ERROR_KIND_COD2X_UPDATE, std::string("CoD2x update ") + updater_server_downloadingVersion + " not installed: " + error);
}


// True for a url of cod2x.me. Compared as a text up to the first slash of the path, so a user name, a port, upper case
// or a longer host name is refused.
static bool updater_server_isOwnUrl(const char* url) {
    if (!HttpClient::is_valid_url(url))
        return false;
    for (const char* prefix : { "https://cod2x.me/", "http://cod2x.me/" }) {
        if (strncmp(url, prefix, strlen(prefix)) == 0)
            return true;
    }
    return false;
}

// This function is called when the game receives a response from the Auto-Update server
// Original func: 0x0040ef9c CL_UpdateInfoPacket()
void updater_server_updatePacketResponse(struct netaddr_s addr)
{
    if (updater_server_address.type == NA_BAD) {
        Com_DPrintf("Auto-Updater has bad address\n");
        return;
    }

    Com_DPrintf("Auto-Updater response from %s\n", NET_AdrToString(addr));

    if (NET_CompareBaseAdrSigned(&updater_server_address, &addr))
    {
        Com_DPrintf("Received update packet from unexpected IP.\n");
        return;
    }

    // Anybody can send this packet with a false address of the sender, a valid certificate of the host in the url
    // says nothing then. Ignored like no response.
    int updateAvailable = atol(Cmd_Argv(1));
    if (updateAvailable && !updater_server_isOwnUrl(Cmd_Argv(2))) {
        Com_Printf("Auto-Updater: Update refused, the UDP response has a url outside of cod2x.me: '%s'\n", Cmd_Argv(2));
        return;
    }

    updater_processResponse(updateAvailable, Cmd_Argv(2), Cmd_Argv(3));
}


bool updater_server_isUpdateEnabled() {
    return sv_update->value.boolean && sv_running->value.boolean;
}

// zPAM is checked on server start even if no map is running yet
bool updater_server_isCheckEnabled() {
    return updater_server_isUpdateEnabled() || zpam_isUpdateCheckNeeded();
}

#if DEBUG
// Console command "sv_updateCheck": a running server checks for updates right away
static void updater_server_cmdUpdateCheck() {
    updater_https_requestCheck();
}
#endif

std::string updater_server_getTestUrl() {
    #if DEBUG
    if (sv_updateUrl)
        return sv_updateUrl->value.string;
    #endif
    return "";
}

/** Called on the main thread when the HTTPS update check has finished. A Windows client always applies the result. */
void updater_server_processHttpsResult(const UpdaterHttpsResult& result)
{
    bool applyUpdate = (COD2X_WIN32 && dedicated->value.integer == 0) || updater_server_isUpdateEnabled();

    if (result.ok) {
        // A CoD2x downgrade must not be installed before the zPAM versions it can't run are blocked
        bool zpamSafe = zpam_applyManifest(result.zpam);

        if (applyUpdate && zpamSafe)
            updater_processResponse(result.available, result.url.c_str(), result.version.c_str());
        return;
    }

    Com_Printf(WL("Auto-Updater: Request failed: %s\n", "CoD2x: Failed to check for updates: %s\n"), result.error.c_str());

    // Fallback to the legacy UDP request (the master server logs UDP requests from new versions as HTTPS failures)
    if (applyUpdate && !result.periodic) {
        Com_Printf(WL("Auto-Updater: Trying UDP...\n", "Trying UDP...\n"));
        updater_sendRequest();
    }
}


/** Called every frame. */
void updater_server_frame() {
    updater_server_processDownload();
}

/** Called when the DLL is unloaded, the thread of the download would continue in the old code. */
void updater_server_unload() {
    updater_server_download.cancel();
}

/** Called only once on game start after common inicialization. */
void updater_server_init() {
    sv_update = Dvar_RegisterBool("sv_update", true, (dvarFlags_e)(DVAR_CHANGEABLE_RESET));

    #if DEBUG
    sv_updateUrl = Dvar_RegisterString("sv_updateUrl", "", (dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    Cmd_AddCommand("sv_updateCheck", updater_server_cmdUpdateCheck);
    #endif

    // Interrupted downloads, the process id in the name is different after a restart (Windows: also the file of the client)
    #if COD2X_WIN32
    files_removeOld(EXE_DIRECTORY_PATH, "mss32_new", ".dll", UPDATER_SERVER_FILE_MAX_AGE_SECONDS);
    #else
    const char* libName = strrchr(LIB_PATH, '/');
    std::string prefix = std::string(libName ? libName + 1 : LIB_PATH) + ".new.";
    files_removeOld(LIB_FOLDER_PATH, prefix.c_str(), "", UPDATER_SERVER_FILE_MAX_AGE_SECONDS);
    #endif
}

/** Called before the entry point is called. */
void updater_server_patch() {
    snprintf(updater_server_fileStamp, sizeof(updater_server_fileStamp), "%s", files_getStamp(updater_server_getFilePath().c_str()).c_str());
}
