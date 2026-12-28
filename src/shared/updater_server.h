#ifndef UPDATER_SERVER_H
#define UPDATER_SERVER_H

#include <string>

#include "shared.h"
#include "updater_https.h"

struct netaddr_s;

// Server side of the updater, the same on Windows and Linux: the result of the update check (HTTPS with the
// legacy UDP request as a fallback), the download of the new DLL / library in the background and its replace.
// The client (mss32/updater.cpp) uses the response of the UDP request and the replace of the file too.

// A file of an interrupted download or an unused backup is removed after this time
#define UPDATER_SERVER_FILE_MAX_AGE_SECONDS 3600

extern struct netaddr_s updater_server_address;     // of the legacy UDP update check, set by updater_sendRequest

bool updater_server_isUpdateEnabled();
bool updater_server_isCheckEnabled();
std::string updater_server_getTestUrl();    // debug builds: sv_updateUrl, empty otherwise
void updater_server_processHttpsResult(const UpdaterHttpsResult& result);
void updater_server_updatePacketResponse(struct netaddr_s addr);
void updater_server_startUpdate(const char* url, const char* version);
bool updater_server_replaceFile(const char* newPath, std::string* error);
std::string updater_server_log(const char* format, ...);
void updater_server_frame();
void updater_server_unload();
void updater_server_init();
void updater_server_patch();

// Implemented by updater.cpp of each platform
bool updater_sendRequest();     // the legacy UDP update check
void updater_processResponse(int updateAvailable, const char* updateFile, const char* newVersionString);    // result of the UDP or HTTPS check
bool updater_swapFile(const char* newPath, std::string* error);     // replaces the running DLL / library with the downloaded file
#if COD2X_LINUX
// The log file libCoD2x.so.log, see updater_server_log
void updater_logToFile(const char* message);
void updater_logHold(const char* version);
void updater_logRelease();
void updater_logDrop();
#endif

#endif
