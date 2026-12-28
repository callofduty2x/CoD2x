#ifndef ZPAM_H
#define ZPAM_H

#include <string>
#include <vector>
#include <cstddef>

// Automatic zPAM updates of dedicated servers.
//
// The master server sends a manifest in the update check response (see updater_https). New files
// are only added to main/ (the folder may be shared by more server instances), so installing a
// new version does not change any running server. Each process then decides on its own which
// version it loads: zpam_filterIwds() hides the other versions when the iwd files are listed.
// A server switches to the newest version on start, map change or full map_restart, unless a match
// is running. An empty server does not change the map on its own, so it restarts the map itself.
//
// Only servers with zpam<digits>.iwd in main/, without fs_game and with sv_wwwDownload + sv_wwwBaseURL
// are updated, otherwise players could not download the new version.
//
// The engine loads main/ of fs_basepath (the game folder) and of fs_homepath (on Linux ~/.callofduty2
// unless it is set, on Windows the game folder). The updates are installed where the admin installed zPAM,
// the zPAM folder: fs_homepath/main if it has any zPAM iwd, otherwise fs_basepath/main.
//   game folder of a hosting (read-only) + /home/cust1/server1/main/zpam409.iwd  ->  updated in /home/cust1/server1/main
//   one folder with everything, Docker with main/ mounted, Windows               ->  updated in the game folder
// Only the zPAM folder is written. If the server can not write it, zPAM is not updated: the folder is managed
// by its admin, like the game itself. What is loaded is chosen from both folders together, one zpam and one
// map pack: the newest not blocked ones. A file that is in both folders is loaded from fs_homepath.
//
// main/zpam.json of the zPAM folder holds the version installed from the manifest and the blocked versions:
//   {"zpam":"zpam409.iwd","maps":"zpam_maps_v7.iwd","block":["zpam410.iwd"],"updated":1793000000,"blockUpdated":1793000000}
// Without this file (in any of the folders) zPAM iwds are not touched at all. If both folders have one (zPAM
// was installed in the other folder before), the block list that was written later is used.
//
// Rollback of CoD2x: the master answers with the older CoD2x and blocks the zPAM versions it can't run.
// The block list is written right away, before the CoD2x update of the same response is processed,
// so the restarted older CoD2x never loads the blocked version (no update check is needed for that).

struct ZpamManifestFile {
    std::string name;       // "zpam409.iwd" or "zpam_maps_v7.iwd"
    std::string url;
    size_t      size = 0;
    std::string sha256;     // lowercase hex
};

struct ZpamManifest {
    std::vector<ZpamManifestFile> files;
    std::vector<std::string>      block;    // versions that must not be loaded (rollback)
    bool        insecure = false;           // debug builds: from a test master server (sv_updateUrl), its files can be on a local http server
};

// True if this server would be updated (zPAM in a main folder, no fs_game), sv_update 0 must not keep others checking
bool zpam_isUpdateCheckNeeded();
// Installed version for the update check ("zpam409.iwd"), empty if this server does not use zPAM
std::string zpam_getInstalled();

// Main thread: saves the block list right away and installs the manifest in the background.
// Returns false if the block list could not be saved, the CoD2x update of the same response must wait then.
bool zpam_applyManifest(const ZpamManifest& manifest);

// Client: if remoteName is a zPAM iwd from the download list ("main/zpam409.iwd"), returns the URL
// to download it from ("https://cod2x.me/zpam/main/zpam409.iwd"), empty for all other files.
std::string zpam_getDownloadUrl(const char* remoteName);

// Called when iwd files of a directory are listed. Moves the iwd files that should not be loaded
// to the end of the list and returns the new number of files.
int zpam_filterIwds(const char* directory, char** files, int numFiles);
// Called when the file system starts, before the folders are listed: the files to load are chosen again
void zpam_fsStartup();

void zpam_frame();
void zpam_init();

#endif // ZPAM_H
