#include "updater.h"

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <time.h>
#include <string>

#include "shared.h"
#include "../shared/common.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_net.h"
#include "../shared/updater_https.h"
#include "../shared/updater_server.h"


static bool updater_logHeld = false;          // the attempt repeats the last logged failure, see updater_logHold()
static std::string updater_logPending;        // lines of a held attempt


static std::string updater_getLogPath() {
    return std::string(LIB_PATH) + ".log";
}

static void updater_logWrite(const char* text) {
    FILE* f = fopen(updater_getLogPath().c_str(), "a");
    if (!f)
        return;
    fputs(text, f);
    fclose(f);
}

/** Line of updater_server_log for libCoD2x.so.log, so admins can see what happened to the file. */
void updater_logToFile(const char* message) {
    char timeText[32];
    time_t now = time(NULL);
    strftime(timeText, sizeof(timeText), "%Y-%m-%d %H:%M:%S", localtime(&now));

    std::string line = std::string(timeText) + "  " + message + "\n";
    if (updater_logHeld)
        updater_logPending += line;
    else
        updater_logWrite(line.c_str());
}

/**
 * A failing update is tried with every update check, the log must not grow with each attempt.
 * If the log already ends with a failure of this version, the attempt is held back: it is written
 * by updater_logRelease() when something new happens, a failure is dropped by updater_logDrop().
 * The log is read so it also works after a server restart.
 */
void updater_logHold(const char* version) {
    char tail[512] = {0};
    FILE* f = fopen(updater_getLogPath().c_str(), "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        fseek(f, size > (long)sizeof(tail) - 1 ? size - ((long)sizeof(tail) - 1) : 0, SEEK_SET);
        size_t length = fread(tail, 1, sizeof(tail) - 1, f);
        tail[length] = '\0';
        fclose(f);
    }

    char failure[128];
    snprintf(failure, sizeof(failure), "Update %s not installed", version);
    updater_logHeld = strstr(tail, failure) != NULL;
    updater_logPending.clear();
}

void updater_logRelease() {
    updater_logWrite(updater_logPending.c_str());
    updater_logPending.clear();
    updater_logHeld = false;
}

void updater_logDrop() {
    updater_logPending.clear();
    updater_logHeld = false;
}

/** Replaces the library with the downloaded file (updater_server_replaceFile). The running process keeps the old file open. */
bool updater_swapFile(const char* libNew, std::string* error) {
    std::string libOld = std::string(LIB_PATH) + "." + APP_VERSION + ".old";

    struct stat st;
    if (stat(LIB_PATH, &st) == 0)
        chmod(libNew, st.st_mode);

    if (rename(LIB_PATH, libOld.c_str()) != 0) {
        *error = updater_server_log("Failed to rename '%s' to '%s': %s", LIB_PATH, libOld.c_str(), strerror(errno));
        return false;
    }
    updater_server_log("Backup:          %s", libOld.c_str());

    if (rename(libNew, LIB_PATH) != 0) {
        *error = updater_server_log("Failed to rename '%s' to '%s': %s", libNew, LIB_PATH, strerror(errno));
        if (rename(libOld.c_str(), LIB_PATH) == 0) {
            updater_server_log("Restored '%s' from the backup", LIB_PATH);
        } else {
            *error += ". " + updater_server_log("Failed to restore '%s' from the backup: %s", LIB_PATH, strerror(errno));
            updater_logRelease(); // the library is missing, this is always written
        }
        return false;
    }
    updater_server_log("Replaced:        %s", LIB_PATH);

    return true;
}


// Sends the HTTPS update check (runs on a background thread). A dedicated server has no HWID/install id.
// If it fails, the UDP request is sent as a fallback.
static void updater_sendHttpsRequest(bool periodic) {
    UpdaterHttpsRequest request;
    request.type = "server";
    request.periodic = periodic;
    request.testUrl = updater_server_getTestUrl();

    if (updater_https_checkForUpdate(request)) {
        Com_Printf("Checking for updates...\n");
    }
}

/** The legacy UDP update check, the fallback of a failed HTTPS check. */
bool updater_sendRequest() {
    Com_DPrintf("Resolving AutoUpdate Server %s...\n", SERVER_UPDATE_URI);
    if (!NET_StringToAdr(SERVER_UPDATE_URI, &updater_server_address))
    {
        Com_Printf("\nFailed to resolve AutoUpdate server %s.\n", SERVER_UPDATE_URI);
        return 0;
    }

    updater_server_address.port = BigShort(SERVER_UPDATE_PORT); // Swap the port bytes

    Com_DPrintf("AutoUpdate resolved to %s\n", NET_AdrToString(updater_server_address));

    Com_Printf("Checking for updates...\n");

    // Send the request to the Auto-Update server
    const char* udpPayload = "getUpdateInfo2 \"CoD2x MP\" \"" APP_VERSION "\" \"linux-i386\" \"server\"";

    bool status = NET_OutOfBandPrint(NS_CLIENT, updater_server_address, udpPayload);

    Com_Printf("-----------------------------------\n");

    return status;
}

/** Process the update check response (from UDP or HTTPS) */
void updater_processResponse(int updateAvailable, const char* updateFile, const char* newVersionString)
{
    Com_Printf("-----------------------------------\n");

    if (updateAvailable) {
        Com_Printf("CoD2x: Update available: %s -> %s\n", APP_VERSION, newVersionString);

        updater_server_startUpdate(updateFile, newVersionString);

    } else {
        Com_Printf("CoD2x: No updates available.\n");
    }

    Com_Printf("-----------------------------------\n");
}


void updater_checkForUpdate() {
    if (updater_server_isCheckEnabled()) {
        updater_sendHttpsRequest(false);
    }
}


/** Called every frame. Processes the result of the HTTPS update check (the request runs on a background thread). */
void updater_frame() {
    UpdaterHttpsResult result;
    if (updater_https_pollResult(&result)) {
        updater_server_processHttpsResult(result);
    }

    updater_server_frame();

    if (updater_https_isPeriodicCheckDue() && updater_server_isCheckEnabled()) {
        updater_sendHttpsRequest(true);
    }
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void updater_init() {
    updater_server_init();
}


/** Called before the entry point is called. Used to patch the memory. */
void updater_patch() {
    updater_server_patch();
}
