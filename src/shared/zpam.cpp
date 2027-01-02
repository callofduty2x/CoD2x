// http_download.h pulls in mongoose -> winsock2.h, which must be included before windows.h.
#include "http_download.h"
#include "json.h"

#include "zpam.h"
#include "shared.h"

#if COD2X_WIN32
    #include <windows.h>
#else
    #include <unistd.h>
#endif
#include <dirent.h>
#include <sys/stat.h>
#include <algorithm>
#include <climits>
#include <cstdio>
#include <ctime>
#include <map>
#include <string>
#include <vector>
#include <thread>
#include <atomic>

#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_cmd.h"
#include "cod2_file.h"
#include "cod2_shared.h"
#include "cod2_server.h"
#include "match.h"
#include "error.h"
#include "files.h"
#include "install_dir.h"


#define ZPAM_PREFIX             "zpam"
#define ZPAM_MAPS_PREFIX        "zpam_maps_v"
#define ZPAM_WWW_BASE_URL       "https://cod2x.me/zpam"
#define ZPAM_STATE_FILE         "zpam.json"
#define ZPAM_IDLE_TIME_MS       60000                   // server must be empty for this long before switching
#define ZPAM_CLEANUP_AGE_SEC    (7 * 24 * 60 * 60)      // old versions are kept this long for other server instances

// The two groups of zPAM iwd files, one file of each is loaded
#define ZPAM_GROUPS             2
static const char* const zpam_prefixes[ZPAM_GROUPS] = { ZPAM_PREFIX, ZPAM_MAPS_PREFIX };

// Content of main/zpam.json
struct ZpamState {
    std::string zpam;
    std::string maps;
    std::vector<std::string> block;
    long long updated = 0;          // when the versions or the block list changed, old versions are removed 7 days later
    long long blockUpdated = 0;     // when the block list changed: with a file in two folders the newer list is used
};

static dvar_t* sv_updateZpam = NULL;

// Versions loaded by this process (other instances sharing main/ can have different ones)
static std::string zpam_loaded[ZPAM_GROUPS];

// This process does not run the newest version
static bool zpam_switchPending = false;
static uint64_t zpam_idleSince = 0;

// What is loaded is chosen once for all the main folders when the file system starts, the engine then lists
// the folders one after the other. A file that another server instance adds in between must not change it.
static bool zpam_selectionValid = false;
static bool zpam_selectionManaged = false;                      // a zpam.json exists, the files are chosen
static std::vector<std::string> zpam_selectionDirs;             // the main folders, lowest priority first
static std::vector<std::vector<std::string>> zpam_selectionNames;   // zPAM iwd files of each folder
static std::string zpam_selected[ZPAM_GROUPS];                  // the file to load, empty = all files of the group
static bool zpam_selectedKept[ZPAM_GROUPS];                     // it was already passed to the engine in one folder

// Background install. The result is written by the worker before Done and read by the main thread before Idle.
enum ZpamWorkerState { ZPAM_WORKER_IDLE, ZPAM_WORKER_RUNNING, ZPAM_WORKER_DONE };
static std::atomic<int> zpam_workerState(ZPAM_WORKER_IDLE);
static std::string zpam_workerError;
static std::string zpam_workerInstalled;


// The number a release has instead of the number of a test version, so a release is newer than its test versions
#define ZPAM_RELEASE            999

// "zpam409.iwd" with prefix "zpam" returns 409999, the test version "zpam409_test2.iwd" returns 409002 (newer than
// zpam408.iwd, older than zpam409.iwd), -1 if the name has a different format
static int zpam_parseVersion(const char* name, const char* prefix) {
    size_t prefixLen = strlen(prefix);
    if (I_strnicmp(name, prefix, prefixLen) != 0)
        return -1;

    const char* p = name + prefixLen;
    if (!isdigit((unsigned char)*p))
        return -1;

    int version = atoi(p);
    while (isdigit((unsigned char)*p))
        p++;

    int test = ZPAM_RELEASE;
    if (I_strnicmp(p, "_test", 5) == 0 && isdigit((unsigned char)p[5])) {
        p += 5;
        test = atoi(p);
        while (isdigit((unsigned char)*p))
            p++;
    }

    if (Q_stricmp(p, ".iwd") != 0 || version > 2000000 || test > ZPAM_RELEASE)
        return -1;

    return version * (ZPAM_RELEASE + 1) + test;
}

static bool zpam_isIwdName(const char* name) {
    return zpam_parseVersion(name, ZPAM_PREFIX) >= 0 || zpam_parseVersion(name, ZPAM_MAPS_PREFIX) >= 0;
}

static bool zpam_isSameName(const std::string& a, const std::string& b) {
    return Q_stricmp(a.c_str(), b.c_str()) == 0;
}

static bool zpam_isInList(const std::string& name, const std::vector<std::string>& list) {
    for (const std::string& item : list) {
        if (zpam_isSameName(name, item))
            return true;
    }
    return false;
}

// Newest not blocked version from the list of file names, optionally only versions below 'below'
static std::string zpam_findNewest(const char* prefix, const std::vector<std::string>& names, const std::vector<std::string>& block, int below = INT_MAX) {
    std::string newest;
    int newestVersion = -1;
    for (const std::string& name : names) {
        int version = zpam_parseVersion(name.c_str(), prefix);
        if (version > newestVersion && version < below && !zpam_isInList(name, block)) {
            newest = name;
            newestVersion = version;
        }
    }
    return newest;
}

static std::string zpam_path(const std::string& dirPath, const std::string& name) {
    return dirPath + WL("\\", "/") + name;
}

// The engine builds the path of a folder with its own separators, compared like the engine does
static bool zpam_isSamePath(const std::string& a, const std::string& b) {
    return FS_FilenameCompare(a.c_str(), b.c_str()) == 0;
}


// The main folders the engine loads iwd files from, in its order: a file of a later folder is found first.
// On Windows fs_homepath is fs_basepath unless it is set, there is only one folder then.
static std::vector<std::string> zpam_getMainDirs() {
    std::vector<std::string> dirs;
    for (const char* pathDvar : { "fs_cdpath", "fs_basepath", "fs_homepath" }) {
        std::string dir = install_dir_getMainOf(pathDvar);
        if (dir.empty())
            continue;

        bool known = false;
        for (const std::string& other : dirs) {
            if (zpam_isSamePath(other, dir))
                known = true;
        }
        if (!known)
            dirs.push_back(dir);
    }
    return dirs;
}

// zPAM iwd files of the folder
static std::vector<std::string> zpam_listIwds(const std::string& dirPath) {
    std::vector<std::string> names;
    DIR* dir = opendir(dirPath.c_str());
    if (!dir)
        return names;

    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        if (zpam_isIwdName(ent->d_name))
            names.push_back(ent->d_name);
    }
    closedir(dir);
    return names;
}

// zPAM iwd files of all the folders, a name that is in more folders only once
static std::vector<std::string> zpam_listAllIwds(const std::vector<std::string>& dirs, std::vector<std::vector<std::string>>* namesOfDirs = NULL) {
    std::vector<std::string> all;
    for (const std::string& dir : dirs) {
        std::vector<std::string> names = zpam_listIwds(dir);
        for (const std::string& name : names) {
            if (!zpam_isInList(name, all))
                all.push_back(name);
        }
        if (namesOfDirs)
            namesOfDirs->push_back(names);
    }
    return all;
}

// The folder zPAM is installed in, where the updates are written (fs_cod2xInstallPath, install_dir.h): fs_basepath/main,
// fs_homepath/main if the game folder can not be written (the read-only game folder of a hosting). Also when the
// admin has the zPAM in the other folder: the newest version of both is loaded.
static std::string zpam_getZpamDir() {
    return install_dir_getMain();
}


static bool zpam_readState(const std::string& dirPath, ZpamState* state) {
    std::string path = zpam_path(dirPath, ZPAM_STATE_FILE);
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;

    char content[8192];
    size_t size = fread(content, 1, sizeof(content) - 1, f);
    fclose(f);
    content[size] = '\0';

    char buf[256];
    if (json_get_str(content, "$.zpam", buf, sizeof(buf))) state->zpam = buf;
    if (json_get_str(content, "$.maps", buf, sizeof(buf))) state->maps = buf;

    double number = 0;
    if (json_get_num(content, "$.updated", &number)) state->updated = (long long)number;

    // A file without the time of the block list: the list was written with the rest
    state->blockUpdated = state->updated;
    if (json_get_num(content, "$.blockUpdated", &number)) state->blockUpdated = (long long)number;

    json_get_str_array(content, "$.block", &state->block);

    return !state->zpam.empty();
}

// The state that decides what is loaded. Only the zPAM folder is written, but the other folder can have a file
// from the time zPAM was installed there: then the block list that was written later is used, so a block the
// master server has removed since does not stay in a file that can not be written anymore.
// Returns false if no folder has the file, zPAM iwd files are not touched then.
static bool zpam_readEffectiveState(const std::vector<std::string>& dirs, ZpamState* state) {
    bool found = false;
    for (const std::string& dir : dirs) {
        ZpamState current;
        if (!zpam_readState(dir, &current))
            continue;
        if (!found || current.blockUpdated >= state->blockUpdated)
            *state = current;
        found = true;
    }
    return found;
}

// Atomically replaces the file, so other server instances see either the old or the new one
static bool zpam_replaceFile(const std::string& from, const std::string& to) {
    #if COD2X_WIN32
        return MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    #endif
    #if COD2X_LINUX
        return rename(from.c_str(), to.c_str()) == 0;
    #endif
}

static bool zpam_writeState(const std::string& dirPath, const ZpamState& state) {
    std::string path = zpam_path(dirPath, ZPAM_STATE_FILE);
    std::string tempPath = path + ".tmp";

    FILE* f = fopen(tempPath.c_str(), "wb");
    if (!f)
        return false;

    fprintf(f, "{\"zpam\":\"%s\",\"maps\":\"%s\",\"block\":[", json_escape_string(state.zpam).c_str(), json_escape_string(state.maps).c_str());
    for (size_t i = 0; i < state.block.size(); i++) {
        fprintf(f, "%s\"%s\"", i > 0 ? "," : "", json_escape_string(state.block[i]).c_str());
    }
    fprintf(f, "],\"updated\":%lld,\"blockUpdated\":%lld}\n", state.updated, state.blockUpdated);
    bool written = !ferror(f);
    if (fclose(f) != 0)
        written = false;

    // A cut file must not replace the good one, without it all versions would be loaded
    if (!written || !zpam_replaceFile(tempPath, path)) {
        remove(tempPath.c_str());
        return false;
    }
    return true;
}


// SHA-256 of the file as lowercase hex, empty if it can not be read
static std::string zpam_hashFile(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return "";

    mg_sha256_ctx sha;
    mg_sha256_init(&sha);

    // On the heap: this runs on a background thread, the whole stack of a thread is only 64 KB in CoD2MP_s.exe
    std::vector<unsigned char> buffer(65536);
    size_t length;
    while ((length = fread(buffer.data(), 1, buffer.size(), f)) > 0) {
        mg_sha256_update(&sha, buffer.data(), length);
    }
    fclose(f);

    unsigned char digest[32];
    mg_sha256_final(digest, &sha);

    char hex[65];
    mg_snprintf(hex, sizeof(hex), "%M", mg_print_hex, (int)sizeof(digest), digest);
    return hex;
}

// SHA-256 of a file that is already in a main folder. The map pack has about 180 MB and every update check asks
// for it, so the hash is kept until the file is replaced. Runs only on the background thread.
static std::string zpam_hashInstalledFile(const std::string& path) {
    static std::map<std::string, std::pair<std::string, std::string>> known; // path -> stamp, hash

    std::string stamp = files_getStamp(path.c_str());
    auto it = known.find(path);
    if (it != known.end() && it->second.first == stamp)
        return it->second.second;

    std::string hash = zpam_hashFile(path);
    known[path] = std::make_pair(stamp, hash);
    return hash;
}

// The file of the manifest is in one of the main folders. Also the content is compared: a folder the server does
// not write (the game folder of a hosting) can have another or a damaged file of this name and size.
static bool zpam_isFileInstalled(const std::vector<std::string>& dirs, const ZpamManifestFile& file) {
    for (const std::string& dir : dirs) {
        std::string path = zpam_path(dir, file.name);
        struct stat st;
        if (stat(path.c_str(), &st) == 0 && (size_t)st.st_size == file.size && zpam_hashInstalledFile(path) == file.sha256)
            return true;
    }
    return false;
}

// Downloads the file and verifies its size and hash. Runs on the background thread.
static bool zpam_downloadFile(const ZpamManifestFile& file, const std::string& outputPath, bool verifyTls, std::string* error) {
    HttpDownload download;
    std::string result;

    if (!download.download(file.url, outputPath, "PK", verifyTls))
        result = file.name + ": " + download.getError();
    else if (download.getDownloaded() != file.size)
        result = file.name + ": received " + std::to_string(download.getDownloaded()) + " of " + std::to_string(file.size) + " bytes";
    else if (file.sha256 != zpam_hashFile(outputPath))
        result = file.name + ": hash mismatch";

    if (!result.empty()) {
        remove(outputPath.c_str());
        *error = result;
        return false;
    }
    return true;
}

// Removes versions of the zPAM folder that no server instance should need anymore. Runs on the background thread.
// Deleting can fail on Windows if another instance has the file open, it is tried again next time.
static void zpam_cleanup(const std::string& zpamDir, const ZpamState& state, const std::vector<std::string>& loaded) {
    if (time(NULL) - state.updated < ZPAM_CLEANUP_AGE_SEC)
        return;

    std::vector<std::string> names = zpam_listIwds(zpamDir);

    std::vector<std::string> keep = loaded;
    for (const char* prefix : zpam_prefixes) {
        std::string newest = zpam_findNewest(prefix, names, state.block);
        keep.push_back(newest);
        keep.push_back(zpam_findNewest(prefix, names, state.block, zpam_parseVersion(newest.c_str(), prefix)));
    }

    for (const std::string& name : names) {
        if (!zpam_isInList(name, keep))
            remove(zpam_path(zpamDir, name).c_str());
    }
}

// Downloads the files that are in no main folder into the zPAM folder, next to their final name with the .part suffix
static bool zpam_downloadMissing(const std::vector<std::string>& dirs, const std::string& zpamDir, const ZpamManifest& manifest,
                                 std::vector<const ZpamManifestFile*>* downloaded, std::string* error) {
    for (const ZpamManifestFile& file : manifest.files) {
        if (zpam_isFileInstalled(dirs, file))
            continue;

        logger_add("[ZPAM] Downloading %s", file.url.c_str());
        if (!zpam_downloadFile(file, zpam_path(zpamDir, file.name) + ".part", !manifest.insecure, error))
            return false;
        downloaded->push_back(&file);
    }
    return true;
}

// Moves the downloaded files into the zPAM folder. The mappack goes first, new zPAM might need new maps.
static bool zpam_moveDownloaded(const std::string& zpamDir, const std::vector<const ZpamManifestFile*>& downloaded, std::string* installed, std::string* error) {
    for (const char* prefix : { ZPAM_MAPS_PREFIX, ZPAM_PREFIX }) {
        for (const ZpamManifestFile* file : downloaded) {
            if (zpam_parseVersion(file->name.c_str(), prefix) < 0)
                continue;

            std::string path = zpam_path(zpamDir, file->name);
            if (!zpam_replaceFile(path + ".part", path)) {
                *error = "Failed to move " + file->name + " into " + zpamDir;
                return false;
            }
            *installed += (installed->empty() ? "" : ", ") + file->name;
        }
    }
    return true;
}

// Writes the state of the manifest into the zPAM folder. The file (and its time) is kept if nothing changed.
// The block list is written by zpam_saveBlock() before the install, it is only taken from the manifest
// when no folder has a file yet. A slow install of an older manifest must not overwrite a newer block list.
static bool zpam_saveState(const std::vector<std::string>& dirs, const std::string& zpamDir, const ZpamManifest& manifest, ZpamState* state, std::string* error) {
    for (const ZpamManifestFile& file : manifest.files) {
        if (zpam_parseVersion(file.name.c_str(), ZPAM_PREFIX) >= 0)      state->zpam = file.name;
        if (zpam_parseVersion(file.name.c_str(), ZPAM_MAPS_PREFIX) >= 0) state->maps = file.name;
    }

    ZpamState current, effective;
    bool hasCurrent = zpam_readState(zpamDir, &current);
    if (hasCurrent) {
        state->block = current.block;
        state->blockUpdated = current.blockUpdated;
    } else if (zpam_readEffectiveState(dirs, &effective)) {
        state->block = effective.block;             // of the other folder, zPAM was installed there before
        state->blockUpdated = effective.blockUpdated;
    } else {
        state->block = manifest.block;
        state->blockUpdated = time(NULL);
    }

    if (hasCurrent && current.zpam == state->zpam && current.maps == state->maps) {
        state->updated = current.updated;
        return true;
    }

    state->updated = time(NULL);
    if (!zpam_writeState(zpamDir, *state)) {
        *error = "Failed to write " ZPAM_STATE_FILE " into " + zpamDir;
        return false;
    }
    return true;
}

// Installs the manifest into the zPAM folder, all or nothing. Runs on the background thread.
// New files are only added, so nothing changes for server instances that are already running.
static void zpam_install(const std::vector<std::string>& dirs, const std::string& zpamDir, const ZpamManifest& manifest,
                         const std::vector<std::string>& loaded, std::string* installed, std::string* error) {
    FileLock lock = files_lockFolder(zpamDir, "zpam");
    if (lock == FILE_LOCK_NONE)
        return; // other server instance is installing, the result is picked up by the next check

    std::vector<const ZpamManifestFile*> downloaded;
    bool ok = zpam_downloadMissing(dirs, zpamDir, manifest, &downloaded, error)
        && zpam_moveDownloaded(zpamDir, downloaded, installed, error);

    for (const ZpamManifestFile* file : downloaded) {
        remove((zpam_path(zpamDir, file->name) + ".part").c_str());
    }

    ZpamState state;
    if (ok && zpam_saveState(dirs, zpamDir, manifest, &state, error))
        zpam_cleanup(zpamDir, state, loaded);

    files_unlockFolder(lock);
}

static std::vector<std::string> zpam_sorted(std::vector<std::string> names) {
    std::sort(names.begin(), names.end());
    return names;
}

// Writes the block list to zpam.json of the zPAM folder right away on the main thread, before the CoD2x update
// from the same response is processed. A CoD2x downgrade takes effect on restart and the newer zPAM it can't run
// must be blocked by then, even if the install of the older zPAM fails. Returns false if the list could not be
// written. Sets 'changed' if the list was written.
static bool zpam_saveBlock(const std::vector<std::string>& dirs, const std::string& zpamDir, const std::vector<std::string>& block, bool* changed) {
    *changed = false;

    ZpamState effective;
    if (!zpam_readEffectiveState(dirs, &effective))
        return true; // zPAM is not managed yet, the first install creates the file with this list

    // Compared with the list in use, whichever folder it is from: if it is wrong, the file of the zPAM folder
    // is written and becomes the newer one. The order of the list is not stable, rewriting the file for the
    // same list would postpone the cleanup.
    std::vector<std::string> sorted = zpam_sorted(block);
    if (zpam_sorted(effective.block) == sorted)
        return true;

    FileLock lock = files_lockFolder(zpamDir, "zpam");
    if (lock == FILE_LOCK_NONE)
        return false; // install is running (in this or other server instance), tried again on the next check

    // Read again under the lock, the other instance could have changed it in the meantime. Without a file in the
    // zPAM folder (zPAM was installed in the other folder before) it starts with the versions of the other one.
    ZpamState state;
    if (!zpam_readState(zpamDir, &state))
        state = effective;
    state.block = sorted;
    state.updated = time(NULL);
    state.blockUpdated = std::max<long long>(state.updated, effective.blockUpdated + 1); // newer also with a wrong clock
    *changed = zpam_writeState(zpamDir, state);

    files_unlockFolder(lock);

    if (*changed) {
        std::string list;
        for (const std::string& name : sorted) {
            list += (list.empty() ? "" : ", ") + name;
        }
        Com_Printf("zPAM: Blocked versions: %s\n", list.empty() ? "none" : list.c_str());
    }
    return *changed;
}


static bool zpam_isEnabled() {
    if (sv_updateZpam)
        return sv_updateZpam->value.boolean;

    // The dvar is not registered during the first FS startup, but it can be set from command line
    return Dvar_GetDvarByName("sv_updateZpam") == NULL || Dvar_GetInt("sv_updateZpam") != 0;
}

// Players get a new version only from a web server, downloading it from the game server is too slow
static bool zpam_isWwwDownloadEnabled() {
    dvar_t* sv_wwwDownload = Dvar_GetDvarByName("sv_wwwDownload");
    dvar_t* sv_wwwBaseURL = Dvar_GetDvarByName("sv_wwwBaseURL");
    return sv_wwwDownload && sv_wwwDownload->value.boolean
        && sv_wwwBaseURL && sv_wwwBaseURL->value.string && sv_wwwBaseURL->value.string[0];
}

// Server running its own mod does not use zPAM from main, even if the files are there
static bool zpam_isFsGameSet() {
    const char* fs_game = Dvar_GetString("fs_game");
    return fs_game && fs_game[0];
}

// Switching to a new version needs all of these, the zPAM from main is used and players can download it
static bool zpam_canAutoUpdate() {
    return zpam_isEnabled() && zpam_isWwwDownloadEnabled() && !zpam_isFsGameSet();
}

std::string zpam_getInstalled() {
    if (!zpam_loaded[0].empty())
        return zpam_loaded[0];
    return zpam_findNewest(ZPAM_PREFIX, zpam_listAllIwds(zpam_getMainDirs()), {});
}

bool zpam_isUpdateCheckNeeded() {
    return zpam_isEnabled() && !zpam_isFsGameSet() && !zpam_getInstalled().empty();
}


// Checks if this process loads the newest not blocked versions, otherwise it switches when possible
static void zpam_updateSwitchPending() {
    std::vector<std::string> dirs = zpam_getMainDirs();

    ZpamState state;
    if (!zpam_readEffectiveState(dirs, &state))
        return;

    // Empty if all versions are blocked, zpam_filterIwds() then keeps the files and there is nothing to switch to
    std::vector<std::string> names = zpam_listAllIwds(dirs);
    zpam_switchPending = false;
    for (int group = 0; group < ZPAM_GROUPS; group++) {
        std::string newest = zpam_findNewest(zpam_prefixes[group], names, state.block);
        if (!newest.empty() && !zpam_isSameName(newest, zpam_loaded[group]))
            zpam_switchPending = true;
    }
}

// Tells the admin where the updates go, at the start and again if it changes (the game folder became read-only)
static void zpam_printZpamDir(const std::string& zpamDir) {
    static std::string printed;
    if (zpamDir.empty() || printed == zpamDir)
        return;
    printed = zpamDir;
    Com_Printf("zPAM: Automatic updates are installed into %s\n", zpamDir.c_str());
}

bool zpam_applyManifest(const ZpamManifest& manifest) {
    // A response without the manifest (or with a broken one) must not clear the block list
    if (Dvar_GetInt("dedicated") == 0 || manifest.files.empty())
        return true;

    // Only servers that already use zPAM are updated
    std::vector<std::string> dirs = zpam_getMainDirs();
    std::string zpamDir = zpam_getZpamDir();
    if (zpamDir.empty() || !zpam_isUpdateCheckNeeded())
        return true;
    zpam_printZpamDir(zpamDir);

    // Also without www download, the server can have a version from an earlier automatic update
    bool blockChanged;
    if (!zpam_saveBlock(dirs, zpamDir, manifest.block, &blockChanged)) {
        Com_Printf("zPAM: Failed to save blocked versions to " ZPAM_STATE_FILE " in %s, CoD2x update postponed\n", zpamDir.c_str());
        return false;
    }
    if (blockChanged)
        zpam_updateSwitchPending();

    // The name from the response is used as a file name
    for (const ZpamManifestFile& file : manifest.files) {
        if (!zpam_isIwdName(file.name.c_str())) {
            Com_Printf("zPAM: Invalid file name in update info: %s\n", file.name.c_str());
            return true;
        }
    }

    if (!zpam_isWwwDownloadEnabled()) {
        static bool printed = false;
        if (!printed) {
            printed = true;
            Com_Printf("zPAM: Automatic update needs sv_wwwDownload 1 and sv_wwwBaseURL, update skipped\n");
        }
        return true;
    }

    // No folder can be written: the files are managed by the admin, like the game itself
    if (!install_dir_isWritable(zpamDir)) {
        static std::string printed;
        if (printed != zpamDir) {
            printed = zpamDir;
            Com_Printf("zPAM: The folder %s is read-only, automatic update skipped\n", zpamDir.c_str());
        }
        return true;
    }

    int expected = ZPAM_WORKER_IDLE;
    if (!zpam_workerState.compare_exchange_strong(expected, ZPAM_WORKER_RUNNING))
        return true;

    std::vector<std::string> loaded(zpam_loaded, zpam_loaded + ZPAM_GROUPS);

    std::thread([dirs, zpamDir, manifest, loaded]() {
        std::string installed, error;
        zpam_install(dirs, zpamDir, manifest, loaded, &installed, &error);

        zpam_workerError = error;
        zpam_workerInstalled = installed;
        zpam_workerState = ZPAM_WORKER_DONE;
    }).detach();

    return true;
}


// Picks the iwd file of one group that this process loads, empty if there is nothing to choose from
static std::string zpam_selectVersion(const char* prefix, std::string& loaded, bool canSwitch,
                                      const std::vector<std::string>& names, const std::vector<std::string>& block) {
    std::string newest = zpam_findNewest(prefix, names, block);
    if (newest.empty())
        return "";

    std::string selected = newest;
    if (!loaded.empty() && !canSwitch && zpam_isInList(loaded, names))
        selected = loaded;

    if (!zpam_isSameName(selected, newest))
        zpam_switchPending = true;

    if (!zpam_isSameName(selected, loaded))
        Com_Printf("zPAM: Loading %s\n", selected.c_str());
    loaded = selected;
    return selected;
}

static bool zpam_isMatchRunning() {
    return match.activated || match.loading || match.downloading;
}

static bool zpam_isServerIdle() {
    if (zpam_isMatchRunning())
        return false;

    for (int i = 0; i < sv_maxclients->value.integer; i++) {
        if (svs_clients[i].state != CS_FREE)
            return false;
    }
    return true;
}

std::string zpam_getDownloadUrl(const char* remoteName) {
    if (I_strnicmp(remoteName, "main/", 5) != 0 || !zpam_isIwdName(remoteName + 5))
        return "";

    return std::string(ZPAM_WWW_BASE_URL "/") + remoteName;
}

// Chooses the files this process loads from all the main folders together
static void zpam_select() {
    zpam_selectionValid = true;
    zpam_selectionDirs = zpam_getMainDirs();
    zpam_selectionNames.clear();
    std::vector<std::string> names = zpam_listAllIwds(zpam_selectionDirs, &zpam_selectionNames);

    for (int group = 0; group < ZPAM_GROUPS; group++) {
        zpam_selected[group].clear();
        zpam_selectedKept[group] = false;
    }

    // Without the state file all versions are loaded. The newest one is remembered, otherwise the
    // first install would look like an unknown version and could be switched during a match.
    ZpamState state;
    zpam_selectionManaged = zpam_readEffectiveState(zpam_selectionDirs, &state);
    if (!zpam_selectionManaged) {
        for (int group = 0; group < ZPAM_GROUPS; group++) {
            std::string newest = zpam_findNewest(zpam_prefixes[group], names, {});
            if (!newest.empty())
                zpam_loaded[group] = newest;
        }
        return;
    }

    // Files are listed on server start, map change and full map_restart (not on round restarts).
    // Connected players download the new version as part of the map change.
    bool canSwitch = !zpam_isMatchRunning() && zpam_canAutoUpdate();
    zpam_switchPending = false;
    for (int group = 0; group < ZPAM_GROUPS; group++) {
        zpam_selected[group] = zpam_selectVersion(zpam_prefixes[group], zpam_loaded[group], canSwitch, names, state.block);
    }
}

void zpam_fsStartup() {
    zpam_selectionValid = false;
}

int zpam_filterIwds(const char* directory, char** files, int numFiles) {
    if (!zpam_isEnabled())
        return numFiles;

    if (!zpam_selectionValid)
        zpam_select();

    // Only the main folders
    int dirIndex = -1;
    for (size_t i = 0; i < zpam_selectionDirs.size(); i++) {
        if (zpam_isSamePath(zpam_selectionDirs[i], directory))
            dirIndex = (int)i;
    }
    if (dirIndex < 0 || !zpam_selectionManaged)
        return numFiles;

    std::vector<bool> hidden(numFiles, false);

    for (int group = 0; group < ZPAM_GROUPS; group++) {
        const std::string& selected = zpam_selected[group];
        if (selected.empty())
            continue; // nothing to choose from, the files are kept

        // A file with the same name in more folders is loaded once, from the folder the engine prefers: the one
        // listed last. It is also the file the server sends to the players (FS_SV_FOpenFileRead).
        bool inLaterDir = false;
        for (size_t i = dirIndex + 1; i < zpam_selectionNames.size(); i++) {
            if (zpam_isInList(selected, zpam_selectionNames[i]))
                inLaterDir = true;
        }

        for (int i = 0; i < numFiles; i++) {
            if (zpam_parseVersion(files[i], zpam_prefixes[group]) < 0)
                continue;
            if (zpam_isSameName(files[i], selected) && !inLaterDir && !zpam_selectedKept[group])
                zpam_selectedKept[group] = true;
            else
                hidden[i] = true;
        }
    }

    // The strings are allocated by the engine, so hidden entries are only moved to the end of the list
    int writeIndex = 0;
    for (int i = 0; i < numFiles; i++) {
        if (hidden[i]) {
            Com_Printf("zPAM: Ignoring %s%s%s\n", directory, WL("\\", "/"), files[i]);
            continue;
        }
        char* temp = files[writeIndex];
        files[writeIndex] = files[i];
        files[i] = temp;
        writeIndex++;
    }
    return writeIndex;
}


/** Called every frame. */
void zpam_frame() {
    if (dedicated->value.integer == 0) // not boolean, it is 2 on an internet server
        return;

    if (zpam_workerState == ZPAM_WORKER_DONE) {
        std::string error = zpam_workerError;
        if (!error.empty()) {
            Com_Printf("zPAM: Update failed: %s\n", error.c_str());
            error_report(ERROR_KIND_ZPAM_UPDATE, "zPAM update failed: " + error);
        }
        if (!zpam_workerInstalled.empty())
            Com_Printf("zPAM: Installed %s\n", zpam_workerInstalled.c_str());
        else if (error.empty())
            Com_DPrintf("zPAM: Nothing to install\n");
        zpam_workerState = ZPAM_WORKER_IDLE;

        // Also when other server instance installed it
        if (error.empty())
            zpam_updateSwitchPending();
    }

    if (!zpam_switchPending || !sv_running->value.boolean || !zpam_isServerIdle() || !zpam_canAutoUpdate()) {
        zpam_idleSince = 0;
        return;
    }

    // An empty server does not change the map on its own, so restart it to load the new version
    uint64_t now = ticks_ms();
    if (zpam_idleSince == 0) {
        zpam_idleSince = now;
    } else if (now - zpam_idleSince >= ZPAM_IDLE_TIME_MS) {
        zpam_idleSince = now;
        Com_Printf("zPAM: Server is empty, restarting the map to load the new version\n");
        Cbuf_AddText("map_restart\n");
    }
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void zpam_init() {
    sv_updateZpam = Dvar_RegisterBool("sv_updateZpam", true, (dvarFlags_e)(DVAR_CHANGEABLE_RESET));

    if (Dvar_GetInt("dedicated") > 0 && zpam_isUpdateCheckNeeded())
        zpam_printZpamDir(zpam_getZpamDir());
}
