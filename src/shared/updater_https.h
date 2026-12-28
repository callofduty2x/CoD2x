#ifndef UPDATER_HTTPS_H
#define UPDATER_HTTPS_H

#include <string>
#include <vector>

#include "zpam.h"

// HTTPS update check (JSON over HTTPS), the main source of update checks. The legacy UDP request
// (getUpdateInfo2/3) is sent by the updater only as a fallback when the HTTPS check fails; the master
// server logs UDP requests from versions with the HTTPS updater, so HTTPS failures are visible there.
//
// The request runs on a background thread so it never blocks the caller. The result is handed
// back to the main thread via updater_https_pollResult(), which must be called every frame;
// all game state (cvars, dialogs, downloads) is changed only from the main thread.

// Request data. Only game/version/os decide the update; the rest is logged by the server
// (update_logs). Identity fields are only filled for a client, a dedicated server leaves them empty.
struct UpdaterHttpsRequest {
    std::string type;           // "client" or "server"
    bool        periodic = false;   // started by the timer of a running server, returned in the result
    std::string cdkeyHash;      // MD5 of the CD key
    std::string regid;          // install id
    bool        hasHwid = false;
    int         hwid = 0;       // short HWID
    std::string hwid2;          // MD5 HWID
    std::string hwid2Old;       // previous HWID2 when it changed
    bool        hasHwid2DiffCnt = false;
    int         hwid2DiffCnt = 0;
    std::string hwid2Diff;      // description of what changed in HWID2
    std::string systemInfo;     // short system info string
    std::string testResponseFile;   // test: this JSON file is the response, the master server is not asked (path relative to the game folder)
    std::string testUrl;            // test: asked instead of the master server, without a certificate check; its zPAM files can be on a http server
    bool        downloadImages = false; // client: the pictures of the content are downloaded with the check (UpdaterContentItem::imageData)
};

// Item of the content the master server sends with the update check: an event or an announcement, shown
// in the main menu of the client (mss32/ownerdraw_announcements.cpp). Fields the server sends as null are empty.
struct UpdaterContentItem {
    std::string title;
    std::string body;           // markdown text
    std::string url;            // web page with more
    std::string imageUrl;       // picture (uncompressed BMP)
    std::string imageData;      // the file of the picture when it was downloaded with the check (UpdaterHttpsRequest::downloadImages)
    std::string startsAt;       // ISO 8601 dates, the server sends only the items that are active now
    std::string endsAt;
    std::string publishedAt;
};

// Result of a finished update check.
struct UpdaterHttpsResult {
    bool        ok = false;     // false = request failed / rejected / unparsable (see 'error')
    bool        periodic = false;
    std::string error;
    int         available = 0;  // 0 = none, 1 = optional update, 2 = forced update
    std::string url;            // URL of the file to download
    std::string version;        // version string of the available update
    std::vector<std::string> changeList;    // changes of all versions between this and the available one, a line each, newest first
    ZpamManifest zpam;          // zPAM files for servers, empty if not sent
    std::vector<UpdaterContentItem> events;         // content for the main menu, empty if not sent
    std::vector<UpdaterContentItem> announcements;
};

// Starts an update check in the background. Returns false if a check is already running.
bool updater_https_checkForUpdate(const UpdaterHttpsRequest& request);

// Main thread: returns true and fills 'out' once when a started check has finished.
bool updater_https_pollResult(UpdaterHttpsResult* out);

// Main thread: returns true when a running dedicated server should check for updates again.
bool updater_https_isPeriodicCheckDue();

#if DEBUG
// Main thread: the next updater_https_isPeriodicCheckDue() returns true (command sv_updateCheck)
void updater_https_requestCheck();
#endif

#endif // UPDATER_HTTPS_H
