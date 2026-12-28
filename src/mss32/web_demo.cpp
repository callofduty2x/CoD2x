/*
 * Demo player in the web browser. The player is CoD2-Web built for CoD2x: one gzipped HTML file that is part of this DLL
 * (src/embedded/cod2web.html.gz, see cod2web.md there). The page downloads nothing, it works offline; only the IWD files
 * of a demo's map that is not there are downloaded by the server when the page asks (/movie-downloads/).
 *
 * Process
 * A page can not read the files of the game by itself, a local web server gives them to it. The server is another process,
 * so the demo plays on when the game is closed: CoD2MP_s.exe started with WEB_DEMO_ARGUMENT and the folders of the game.
 * main.cpp runs web_demo_runServer in place of the game, before anything is patched - no function of the engine can be
 * used there. There is one server for the game: a second process only asks it for its port (its hidden window) and opens
 * the browser. Every open page holds a WebSocket. The server ends WEB_DEMO_IDLE_TIME after the last page was closed.
 *
 * Window
 * The page is opened as a window of its own (no tabs, no address bar), maximized on the monitor of the game, if the default
 * web browser can do it: the ones made of Chromium (--app). If it can not (Firefox), Edge of Windows is used. Without
 * Edge the default browser opens it its usual way, as a new tab.
 *
 * Addresses
 *   /demo-player                 the page with the list of all the demos
 *   /demo-player?demo=<name>     the page with the demo: "match.dm_1" of main, "mods/test/match.dm_1" of a mod
 *   /movie-editor, /analysis     the same page in its other modes (the movie editor, the Analysis mode)
 *   /files.json?demo=<name>      folders for the demo in the order of the search path, each with its files: main (the IWD
 *                                files it was recorded with, the list of all the demos), the mod's, the folder movie
 *   /game/<folder>/files.json    the files of a folder of the last list
 *   /game/<folder>/<IWD file>    read in parts (Range): /game/main/, /game/mods/<mod>/, /game/movie/
 *   /game/main/demos/<name>
 *   /movie-downloads/<IWD file>  GET the state of its download into main, POST starts it, DELETE stops it:
 *                                {"state":"running"|"done"|"failed","received":0,"total":0,"error":"..."}. The page asks
 *                                for the IWD files of a demo's map that is not there, from WEB_DEMO_DOWNLOAD_URL
 *   /favicon.ico                 the icon of the game's exe, browsers ask for it by themselves
 *   /alive                       the WebSocket
 * Only the files of the lists can be read, never a path from the address.
 *
 * Security
 * The server listens only on 127.0.0.1. Web pages of other sites can not read it: there are no CORS headers, the requests
 * of other sites are refused, also those with a name of a site that points to 127.0.0.1 (the header Host is checked).
 * The page itself can load nothing from the internet (Content-Security-Policy).
 */

#include "web_demo.h"

#include "../shared/mongoose/mongoose.h" // before windows.h, it needs winsock2.h

#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>

#include "demo_files.h"
#include "../shared/http_download.h"

#define WEB_DEMO_ARGUMENT       L"--web-demo"       // CoD2MP_s.exe --web-demo <demo> <window of the game> <folder of the game> <another folder of the game>
#define WEB_DEMO_BROWSER_CLASS  L"Chrome_WidgetWin_1" // windows of the browsers made of Chromium
#define WEB_DEMO_BROWSER_WAIT   15000               // for the window of the page
#define WEB_DEMO_PORT           28968               // the first one; settings of the player are saved by the browser for the port
#define WEB_DEMO_PORTS          10
#define WEB_DEMO_IDLE_TIME      (5 * 60 * 1000)
#define WEB_DEMO_MUTEX          L"Local\\CoD2x_web_demo"
#define WEB_DEMO_WM_GETPORT     (WM_APP + 1)
#define WEB_DEMO_DOWNLOAD_URL   "https://cod2x.me/zpam/main/"   // the IWD files of the maps of demos, the same as zpam_getDownloadUrl

// The page, src/embedded/cod2web.html.gz (CMakeLists.txt)
extern "C" {
    extern const unsigned char binary_cod2web_html_gz_start[];
    extern const unsigned char binary_cod2web_html_gz_end[];
}

static std::vector<std::wstring> web_demo_rootPaths;            // of the game: fs_basepath, fs_homepath
static std::map<std::string, demoFile_t> web_demo_demos;        // by the name in the address
struct web_demo_folder_t {
    std::string url;                                            // in the address after /game/: "main/", "mods/test/", "movie/"
    std::vector<std::string> files;
};

static std::map<std::string, std::string> web_demo_iwds;        // "main/iw_00.iwd" in the address -> path in UTF-8
static std::vector<web_demo_folder_t> web_demo_folders;         // of the last list (/files.json)
static int web_demo_port = 0;
static DWORD web_demo_lastUse = 0;
static HWND web_demo_gameWindow = NULL;                         // of the game that opened the demo, it can be closed already
static HANDLE web_demo_windowThread = NULL;                     // web_demo_placeWindow


static std::string web_demo_toUtf8(const std::wstring& text)
{
    int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), NULL, 0, NULL, NULL);
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &result[0], size, NULL, NULL);
    return result;
}

static std::string web_demo_toLower(std::string text)
{
    for (char& c : text)
        c = c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
    return text;
}

/**
 * Key of a demo in web_demo_demos from its name in an address. Names of files do not differ by the case of letters and
 * the page asks for a demo of its list in lower case, also the letters that are not ASCII.
 */
static std::string web_demo_toDemoKey(const std::string& name)
{
    int size = MultiByteToWideChar(CP_UTF8, 0, name.c_str(), (int)name.size(), NULL, 0);
    std::wstring wide(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, name.c_str(), (int)name.size(), &wide[0], size);
    CharLowerBuffW(&wide[0], (DWORD)wide.size());
    return web_demo_toUtf8(wide);
}

/** Name of the demo in an address: "match.dm_1" of main, "mods/test/match.dm_1" of a mod. */
static std::string web_demo_getDemoName(const demoFile_t& file)
{
    return web_demo_toUtf8(_wcsicmp(file.game.c_str(), L"main") == 0 ? file.name : file.game + L"/" + file.name);
}

/** Adds the text to a list of JSON strings. */
static void web_demo_addJson(std::string& list, const std::string& text)
{
    list += list.empty() ? "\"" : ",\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\')
            list += '\\';
        if (c >= 0x20)
            list += (char)c;
    }
    list += '"';
}


// ======================================================================================================
// Files
// ======================================================================================================

/** Finds the demos again. */
static void web_demo_findDemos()
{
    web_demo_demos.clear();
    for (const demoFile_t& file : demo_files_find(web_demo_rootPaths))
        web_demo_demos.emplace(web_demo_toDemoKey(web_demo_getDemoName(file)), file);
}

/** Names of the IWD files in the folder. */
static std::vector<std::wstring> web_demo_listIwds(const std::wstring& folder)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"\\*.iwd").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return names;
    do {
        // "*.iwd" finds also "name.iwd_old" by its short name
        size_t length = wcslen(data.cFileName);
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && length > 4 && _wcsicmp(data.cFileName + length - 4, L".iwd") == 0)
            names.push_back(data.cFileName);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return names;
}

/** IWD files that every demo needs: "iw_00.iwd", "localized_english_iw00.iwd", "iw_CoD2x_01.iwd". The name is in lower case. */
static bool web_demo_isGameIwd(const std::string& name)
{
    bool isStock = name.size() == 9 && name.compare(0, 3, "iw_") == 0 && isdigit((unsigned char)name[3]) && isdigit((unsigned char)name[4]);
    return isStock || name.compare(0, 9, "iw_cod2x_") == 0 || name.compare(0, 10, "localized_") == 0;
}

/** Address of a folder of the game after /game/: "mods/test/" for <folder of the game>\mods\test, else its name. */
static std::string web_demo_getFolderUrl(const std::wstring& path)
{
    std::wstring relative = path.substr(path.rfind(L'\\') + 1);
    for (const std::wstring& rootPath : web_demo_rootPaths) {
        if (path.size() > rootPath.size() + 1 && _wcsnicmp(path.c_str(), rootPath.c_str(), rootPath.size()) == 0 && path[rootPath.size()] == L'\\') {
            relative = path.substr(rootPath.size() + 1);
            break;
        }
    }
    std::replace(relative.begin(), relative.end(), L'\\', L'/');
    return web_demo_toUtf8(relative) + "/";
}

/** Adds a folder of IWD files to the list, the files can be read then. */
static void web_demo_addFolder(std::vector<web_demo_folder_t>& folders, const std::wstring& path, const std::vector<std::wstring>& files)
{
    web_demo_folder_t folder = { web_demo_getFolderUrl(path), {} };
    for (const std::wstring& file : files) {
        std::string name = web_demo_toUtf8(file);
        web_demo_iwds[folder.url + name] = web_demo_toUtf8(path + L"\\" + file);
        folder.files.push_back(name);
    }
    folders.push_back(folder);
}

/** The version of zPAM of a name in lower case: 408 of "zpam408.iwd", 400 of "zpam400_test2.iwd", else -1 (also for "zpam_maps_v7.iwd"). */
static int web_demo_getZpamVersion(const std::string& name)
{
    return name.compare(0, 4, "zpam") == 0 && name.size() > 4 && isdigit((unsigned char)name[4]) ? atoi(name.c_str() + 4) : -1;
}

/**
 * Finds the folders for the demo in the order of the search path, the later ones over the others: main with the IWD
 * files of the game and those the server had, the mod's with those the server had, and the folder movie with all of its
 * IWD files, as the game does when it plays a demo (iwd.cpp). From main and the mod no other files, also not a newer
 * version of one; movie is for the player's own modifications. Only main with all of its IWD files if demo is NULL.
 * The one exception: if the demo's version of zPAM is not in main, the newest one there plays it, else it would have
 * no zPAM at all (the page downloads the demo's version with the files of a missing map).
 */
static std::vector<web_demo_folder_t> web_demo_findFolders(const demoFile_t* demo)
{
    demoInfo_t info;
    if (demo)
        demo_info_read(demo->path.c_str(), &info);
    std::vector<std::string> wanted;
    std::string serverNames = web_demo_toLower(info.iwdNames);
    for (size_t pos = 0; pos < serverNames.size(); ) {
        size_t end = std::min(serverNames.find(' ', pos), serverNames.size());
        if (end > pos)
            wanted.push_back(serverNames.substr(pos, end - pos) + ".");
        pos = end + 1;
    }
    // As the game (iwd.cpp): "name.iwd" or "name.<checksum>.iwd", a file downloaded from the server
    auto isWanted = [&](const std::string& name) {
        return !demo || std::any_of(wanted.begin(), wanted.end(), [&](const std::string& prefix) { return name.compare(0, prefix.size(), prefix) == 0; });
    };

    std::wstring mainPath = web_demo_rootPaths[0] + L"\\main";

    std::vector<std::wstring> mainFiles = web_demo_listIwds(mainPath);
    std::vector<std::wstring> mainIwds;
    bool hasZpam = false;
    for (const std::wstring& file : mainFiles) {
        std::string lower = web_demo_toLower(web_demo_toUtf8(file));
        if (web_demo_isGameIwd(lower) || isWanted(lower)) {
            mainIwds.push_back(file);
            hasZpam |= web_demo_getZpamVersion(lower) >= 0;
        }
    }
    bool wantsZpam = std::any_of(wanted.begin(), wanted.end(), [](const std::string& prefix) { return web_demo_getZpamVersion(prefix) >= 0; });
    if (demo && wantsZpam && !hasZpam) {
        const std::wstring* newest = NULL;
        int newestVersion = -1;
        for (const std::wstring& file : mainFiles) {
            int version = web_demo_getZpamVersion(web_demo_toLower(web_demo_toUtf8(file)));
            if (version > newestVersion) {
                newest = &file;
                newestVersion = version;
            }
        }
        if (newest)
            mainIwds.push_back(*newest);
    }
    std::vector<web_demo_folder_t> folders;
    web_demo_addFolder(folders, mainPath, mainIwds);
    if (!demo)
        return folders;

    std::wstring modPath = demo_files_getModPath(*demo, info);
    if (!modPath.empty()) {
        std::vector<std::wstring> modIwds;
        for (const std::wstring& file : web_demo_listIwds(modPath)) {
            if (isWanted(web_demo_toLower(web_demo_toUtf8(file))))
                modIwds.push_back(file);
        }
        if (!modIwds.empty())
            web_demo_addFolder(folders, modPath, modIwds);
    }
    std::wstring moviePath = web_demo_rootPaths[0] + L"\\movie";
    std::vector<std::wstring> movieIwds = web_demo_listIwds(moviePath);
    if (!movieIwds.empty())
        web_demo_addFolder(folders, moviePath, movieIwds);
    return folders;
}

/** "files":["iw_00.iwd",...] of a folder, in main also the demos: "demos/match.dm_1" */
static std::string web_demo_getFilesList(const web_demo_folder_t& folder)
{
    std::string files;
    for (const std::string& name : folder.files)
        web_demo_addJson(files, name);
    return "\"files\":[" + files + "]";
}

/**
 * Finds the folders for the demo again (web_demo_findFolders), the demos into main:
 * {"folders":[{"url":"main/","files":["iw_00.iwd",...,"demos/match.dm_1",...]},{"url":"movie/","files":[...]}],
 *  "demoTimes":{"demos/match.dm_1":1766000000000,...}}
 */
static std::string web_demo_getFilesJson(const std::string& demoName)
{
    web_demo_findDemos();
    auto demo = web_demo_demos.find(web_demo_toDemoKey(demoName));
    web_demo_folders = web_demo_findFolders(demo != web_demo_demos.end() ? &demo->second : NULL);
    std::string times;
    for (auto& [key, file] : web_demo_demos) {
        std::string name = "demos/" + web_demo_getDemoName(file);
        web_demo_folders[0].files.push_back(name);
        web_demo_addJson(times, name);
        // 100 ns since 1601 -> ms since 1970
        uint64_t time = (uint64_t)file.time.dwHighDateTime << 32 | file.time.dwLowDateTime;
        times += ":" + std::to_string((int64_t)(time / 10000) - 11644473600000LL);
    }
    std::string folders;
    for (const web_demo_folder_t& folder : web_demo_folders) {
        std::string url;
        web_demo_addJson(url, folder.url);
        folders += (folders.empty() ? "{\"url\":" : ",{\"url\":") + url + "," + web_demo_getFilesList(folder) + "}";
    }
    return "{\"folders\":[" + folders + "],\"demoTimes\":{" + times + "}}";
}

/** The folder of the last list whose list is at the address ("/game/main/files.json"), NULL if none. Without a list yet the one without a demo. */
static const web_demo_folder_t* web_demo_getListedFolder(const std::string& uri)
{
    if (uri.compare(0, 6, "/game/") != 0)
        return NULL;
    if (web_demo_folders.empty())
        web_demo_getFilesJson("");
    for (const web_demo_folder_t& folder : web_demo_folders) {
        if (uri == "/game/" + folder.url + "files.json")
            return &folder;
    }
    return NULL;
}

// ======================================================================================================
// Downloads
// ======================================================================================================

struct web_demo_download_t {
    HttpDownload download;
    std::wstring path;                                          // in main, while downloading with ".part"
    std::string state = "running";                              // "running", "done", "failed"
    std::string error;
    size_t received = 0, total = 0;
};

static std::map<std::string, web_demo_download_t*> web_demo_downloads; // by the name of the file in lower case

/** A name of an IWD file without a folder: "mp_toujane_fix_v2.iwd". */
static bool web_demo_isIwdName(const std::string& name)
{
    if (name.size() < 5 || web_demo_toLower(name.substr(name.size() - 4)) != ".iwd")
        return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.'; });
}

/**
 * Path of a downloaded file: in main, as the game downloads from a server. Only the demos recorded with it load it
 * there, not in the folder movie, where it would be over the other files for every demo.
 */
static std::wstring web_demo_getDownloadPath(const std::string& name)
{
    return web_demo_rootPaths[0] + L"\\main\\" + std::wstring(name.begin(), name.end());   // only ASCII, web_demo_isIwdName
}

/** Moves the finished downloads to their names, the failed ones are deleted. Called in the loop of the server. */
static void web_demo_updateDownloads()
{
    for (auto& [key, d] : web_demo_downloads) {
        if (d->state != "running")
            continue;
        web_demo_lastUse = GetTickCount();
        d->received = d->download.getDownloaded();
        d->total = d->download.getTotal();
        HttpDownload::State state = d->download.getState();
        if (state == HttpDownload::Running)
            continue;
        std::wstring part = d->path + L".part";
        if (state == HttpDownload::Finished && (d->total == 0 || d->download.isComplete()) && MoveFileExW(part.c_str(), d->path.c_str(), 0)) {    // never over a file of the game
            d->state = "done";
        } else {
            d->state = "failed";
            d->error = state == HttpDownload::Failed ? d->download.getError() : "The file is not complete";
            DeleteFileW(part.c_str());
        }
        d->download.join();
    }
}

/** {"state":"running","received":0,"total":0} of a download, "done" if the file is there: a downloaded one can be deleted. */
static std::string web_demo_getDownloadJson(const std::string& name)
{
    auto found = web_demo_downloads.find(web_demo_toLower(name));
    std::string state = "failed", error = "Not downloaded";
    size_t received = 0, total = 0;
    if (found != web_demo_downloads.end()) {
        state = found->second->state;
        received = found->second->received;
        total = found->second->total;
        if (state == "failed")
            error = found->second->error;
    }
    if (state != "running") {
        if (GetFileAttributesW(web_demo_getDownloadPath(name).c_str()) != INVALID_FILE_ATTRIBUTES)
            state = "done";
        else if (state == "done")
            state = "failed";
    }
    std::string json = "{\"state\":\"" + state + "\",\"received\":" + std::to_string(received) + ",\"total\":" + std::to_string(total);
    if (state == "failed") {
        std::string text;
        web_demo_addJson(text, error);
        json += ",\"error\":" + text;
    }
    return json + "}";
}

/** Starts the download of the IWD file into main, a running one or a file that is there stays. */
static void web_demo_startDownload(const std::string& name)
{
    if (web_demo_getDownloadJson(name).find("\"failed\"") == std::string::npos)
        return;
    std::string key = web_demo_toLower(name);
    web_demo_download_t*& d = web_demo_downloads[key];
    delete d;
    d = new web_demo_download_t();
    d->path = web_demo_getDownloadPath(name);
    d->download.start(WEB_DEMO_DOWNLOAD_URL + name, web_demo_toUtf8(d->path + L".part"), "PK");
}

/** Stops the download, the part is deleted. */
static void web_demo_cancelDownload(const std::string& name)
{
    auto found = web_demo_downloads.find(web_demo_toLower(name));
    if (found == web_demo_downloads.end() || found->second->state != "running")
        return;
    web_demo_download_t* d = found->second;
    d->download.cancel();
    DeleteFileW((d->path + L".part").c_str());
    d->state = "failed";
    d->error = "Cancelled";
}


// Reading of the files for mongoose, its own one is not compiled (MG_ENABLE_POSIX_FS=0)

static FILE* web_demo_openFile(const char* path)
{
    wchar_t widePath[MAX_PATH];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, widePath, MAX_PATH))
        return NULL;
    return _wfopen(widePath, L"rb");
}

static int web_demo_fsStat(const char* path, size_t* size, time_t* time)
{
    FILE* file = web_demo_openFile(path);
    if (!file)
        return 0;
    struct _stati64 info = {};
    bool ok = _fstati64(_fileno(file), &info) == 0 && info.st_size <= 0x7FFFFFFF;
    fclose(file);
    if (size)
        *size = (size_t)info.st_size;
    if (time)
        *time = info.st_mtime;
    return ok ? MG_FS_READ : 0;
}

static void* web_demo_fsOpen(const char* path, int flags)
{
    // mongoose looks for "<path>.gz" first
    size_t length = strlen(path);
    return length > 3 && strcmp(path + length - 3, ".gz") == 0 ? NULL : web_demo_openFile(path);
}

static void web_demo_fsClose(void* file) { fclose((FILE*)file); }
static size_t web_demo_fsRead(void* file, void* buffer, size_t size) { return fread(buffer, 1, size, (FILE*)file); }
static size_t web_demo_fsSeek(void* file, size_t offset) { return fseek((FILE*)file, (long)offset, SEEK_SET) == 0 ? offset : 0; }

static mg_fs web_demo_fs = { web_demo_fsStat, NULL, web_demo_fsOpen, web_demo_fsClose, web_demo_fsRead, NULL, web_demo_fsSeek, NULL, NULL, NULL };


// ======================================================================================================
// Server
// ======================================================================================================

#define WEB_DEMO_HEADERS "Cache-Control: no-store\r\nCross-Origin-Resource-Policy: same-origin\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"

static void web_demo_replyPage(mg_connection* c)
{
    size_t size = binary_cod2web_html_gz_end - binary_cod2web_html_gz_start;
    mg_printf(c,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Encoding: gzip\r\n"
        "Content-Length: %lu\r\n"
        "X-Frame-Options: DENY\r\n"
        "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline' 'unsafe-eval' blob:; worker-src blob: data:; style-src 'unsafe-inline'; "
            "img-src 'self' data: blob:; media-src blob: data:; font-src blob: data:; connect-src 'self' ws://127.0.0.1:%d blob: data:; "
            "base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
        WEB_DEMO_HEADERS "\r\n", (unsigned long)size, web_demo_port);
    mg_send(c, binary_cod2web_html_gz_start, size);
    c->is_resp = 0;
}

static void web_demo_replyFile(mg_connection* c, mg_http_message* hm, const std::string& path)
{
    mg_http_serve_opts options = {};
    options.fs = &web_demo_fs;
    options.extra_headers = WEB_DEMO_HEADERS;
    mg_http_serve_file(c, hm, path.c_str(), &options);
}

/** Data of a resource of the game's exe, empty if it is not there. */
static std::string web_demo_getExeResource(LPCWSTR type, LPCWSTR name)
{
    HRSRC resource = FindResourceW(NULL, name, type);
    HGLOBAL data = resource ? LoadResource(NULL, resource) : NULL;
    return data ? std::string((const char*)LockResource(data), SizeofResource(NULL, resource)) : "";
}

/** Called for every icon of the exe (EnumResourceNamesW), gives the header of the first one. */
static BOOL CALLBACK web_demo_addExeIcon(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR group)
{
    *(std::string*)group = web_demo_getExeResource(type, name);
    return FALSE; // the first one is the icon of the exe
}

/**
 * The icon of the game's exe as an .ico file, empty if it has none. The exe has the header of the file and its pictures as
 * separate resources: an entry of the header ends with the id (2 bytes) of the picture, in the file with its position (4 bytes).
 */
static std::string web_demo_getExeIcon()
{
    const size_t headerSize = 6, groupEntrySize = 14, fileEntrySize = 16;
    std::string group;
    EnumResourceNamesW(NULL, (LPCWSTR)RT_GROUP_ICON, web_demo_addExeIcon, (LONG_PTR)&group);
    if (group.size() < headerSize)
        return "";
    uint16_t count;
    memcpy(&count, &group[4], sizeof(count));
    if (group.size() < headerSize + count * groupEntrySize)
        return "";

    std::string header = group.substr(0, headerSize);
    std::string pictures;
    for (size_t i = 0; i < count; i++) {
        const char* entry = &group[headerSize + i * groupEntrySize];
        uint16_t id;
        memcpy(&id, entry + 12, sizeof(id));
        std::string picture = web_demo_getExeResource((LPCWSTR)RT_ICON, MAKEINTRESOURCEW(id));
        if (picture.empty())
            return "";
        uint32_t size = (uint32_t)picture.size();
        uint32_t position = (uint32_t)(headerSize + count * fileEntrySize + pictures.size());
        header.append(entry, 8);
        header.append((const char*)&size, sizeof(size));
        header.append((const char*)&position, sizeof(position));
        pictures += picture;
    }
    return header + pictures;
}

/** Replies with the icon of the game's exe. */
static void web_demo_replyIcon(mg_connection* c)
{
    std::string icon = web_demo_getExeIcon();
    if (icon.empty()) {
        mg_http_reply(c, 404, WEB_DEMO_HEADERS, "Not found\n");
        return;
    }
    mg_printf(c, "HTTP/1.1 200 OK\r\nContent-Type: image/x-icon\r\nContent-Length: %lu\r\n" WEB_DEMO_HEADERS "\r\n", (unsigned long)icon.size());
    mg_send(c, icon.data(), icon.size());
    c->is_resp = 0;
}

/** True if the request is from our page or typed by the user, not from a page of another site. */
static bool web_demo_isAllowed(mg_http_message* hm)
{
    char host[32];
    snprintf(host, sizeof(host), "127.0.0.1:%d", web_demo_port);
    mg_str* value = mg_http_get_header(hm, "Host");
    if (!value || mg_strcmp(*value, mg_str(host)) != 0)
        return false;
    value = mg_http_get_header(hm, "Origin");
    if (value && mg_strcmp(*value, mg_str((std::string("http://") + host).c_str())) != 0)
        return false;
    for (const char* method : { "GET", "HEAD", "POST", "DELETE" }) {
        if (mg_strcmp(hm->method, mg_str(method)) == 0)
            return true;
    }
    return false;
}

static void web_demo_handleRequest(mg_connection* c, mg_http_message* hm)
{
    web_demo_lastUse = GetTickCount();
    if (!web_demo_isAllowed(hm)) {
        mg_http_reply(c, 403, WEB_DEMO_HEADERS, "Forbidden\n");
        return;
    }

    char text[2048];
    int length = mg_url_decode(hm->uri.buf, hm->uri.len, text, sizeof(text), 0);
    std::string uri = length > 0 ? std::string(text, length) : "";
    if (uri == "/alive") {
        mg_ws_upgrade(c, hm, NULL);
    } else if (uri == "/demo-player" || uri == "/movie-editor" || uri == "/analysis") {
        web_demo_replyPage(c);
    } else if (uri == "/favicon.ico") {
        web_demo_replyIcon(c);
    } else if (uri == "/") {
        mg_http_reply(c, 302, "Location: /demo-player\r\n" WEB_DEMO_HEADERS, "");
    } else if (uri.compare(0, 17, "/movie-downloads/") == 0 && web_demo_isIwdName(uri.substr(17))) {
        std::string name = uri.substr(17);
        if (mg_strcmp(hm->method, mg_str("POST")) == 0)
            web_demo_startDownload(name);
        else if (mg_strcmp(hm->method, mg_str("DELETE")) == 0)
            web_demo_cancelDownload(name);
        std::string json = web_demo_getDownloadJson(name);
        mg_http_reply(c, 200, "Content-Type: application/json\r\n" WEB_DEMO_HEADERS, "%.*s", (int)json.size(), json.c_str());
    } else if (mg_strcmp(hm->method, mg_str("GET")) != 0 && mg_strcmp(hm->method, mg_str("HEAD")) != 0) {
        mg_http_reply(c, 405, WEB_DEMO_HEADERS, "Method not allowed\n");
    } else if (uri == "/files.json") {
        length = mg_http_get_var(&hm->query, "demo", text, sizeof(text));
        std::string json = web_demo_getFilesJson(length > 0 ? std::string(text, length) : "");
        mg_http_reply(c, 200, "Content-Type: application/json\r\n" WEB_DEMO_HEADERS, "%.*s", (int)json.size(), json.c_str());
    } else if (const web_demo_folder_t* folder = web_demo_getListedFolder(uri)) {
        std::string json = "{" + web_demo_getFilesList(*folder) + "}";
        mg_http_reply(c, 200, "Content-Type: application/json\r\n" WEB_DEMO_HEADERS, "%.*s", (int)json.size(), json.c_str());
    } else if (uri.compare(0, 17, "/game/main/demos/") == 0 && web_demo_demos.count(web_demo_toDemoKey(uri.substr(17)))) {
        web_demo_replyFile(c, hm, web_demo_toUtf8(web_demo_demos[web_demo_toDemoKey(uri.substr(17))].path));
    } else if (uri.compare(0, 6, "/game/") == 0 && web_demo_iwds.count(uri.substr(6))) {
        web_demo_replyFile(c, hm, web_demo_iwds[uri.substr(6)]);
    } else {
        mg_http_reply(c, 404, WEB_DEMO_HEADERS, "Not found\n");
    }
}

static void web_demo_handleEvent(mg_connection* c, int event, void* data)
{
    if (event == MG_EV_HTTP_MSG)
        web_demo_handleRequest(c, (mg_http_message*)data);
}

/** Listens on the first free port, false if there is none. */
static bool web_demo_listen(mg_mgr* mgr)
{
    for (int i = 0; i < WEB_DEMO_PORTS; i++) {
        char url[64];
        snprintf(url, sizeof(url), "http://127.0.0.1:%d", WEB_DEMO_PORT + i);
        if (mg_http_listen(mgr, url, web_demo_handleEvent, NULL)) {
            web_demo_port = WEB_DEMO_PORT + i;
            return true;
        }
    }
    return false;
}


// ======================================================================================================
// Process
// ======================================================================================================

/** The window of the server. Another build of the DLL has another page and another game has other files: their own servers. */
static std::wstring web_demo_getWindowClass()
{
    uint32_t crc = mg_crc32(0, (const char*)binary_cod2web_html_gz_start, binary_cod2web_html_gz_end - binary_cod2web_html_gz_start);
    for (const std::wstring& rootPath : web_demo_rootPaths) {
        std::string path = web_demo_toLower(web_demo_toUtf8(rootPath)) + "\n";
        crc = mg_crc32(crc, path.c_str(), path.size());
    }
    wchar_t name[64];
    _snwprintf(name, ARRAYSIZE(name) - 1, L"CoD2x_web_demo_%08x", (unsigned)crc);
    name[ARRAYSIZE(name) - 1] = L'\0';
    return name;
}

static LRESULT CALLBACK web_demo_windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message != WEB_DEMO_WM_GETPORT)
        return DefWindowProcW(window, message, wParam, lParam);
    web_demo_lastUse = GetTickCount(); // a page will be opened
    return web_demo_port;
}

/** Port of the server that already runs, 0 if there is none. */
static int web_demo_findServer(const std::wstring& windowClass)
{
    DWORD_PTR port = 0;
    HWND window = FindWindowExW(HWND_MESSAGE, NULL, windowClass.c_str(), NULL);
    if (!window || !SendMessageTimeoutW(window, WEB_DEMO_WM_GETPORT, 0, 0, SMTO_ABORTIFHUNG, 15000, &port))
        return 0;
    return (int)port;
}

/** Not showErrorMessage: it reports the error with the state of the game. */
static void web_demo_showError(const char* text)
{
    MessageBoxA(NULL, text, "CoD2x error", MB_ICONERROR | MB_OK | MB_TOPMOST);
}

/**
 * Path of the web browser that can show a page in a window of its own (--app): the default one if it is made of Chromium,
 * else Edge, that is a part of Windows 10 and 11 (Firefox can not do it). Empty if there is none.
 */
static std::wstring web_demo_getAppBrowser()
{
    wchar_t path[MAX_PATH];
    DWORD length = MAX_PATH;
    bool isDefaultUsed = true;
#if DEBUG
    isDefaultUsed = !getenv("WEB_DEMO_NO_DEFAULT_BROWSER"); // tests of the path with Edge
#endif
    if (isDefaultUsed && AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, L"http", L"open", path, &length) == S_OK) {
        const wchar_t* name = wcsrchr(path, L'\\');
        name = name ? name + 1 : path;
        for (const wchar_t* browser : { L"chrome.exe", L"msedge.exe", L"brave.exe", L"vivaldi.exe", L"chromium.exe" }) {
            if (_wcsicmp(name, browser) == 0)
                return path;
        }
    }
    for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE }) {
        DWORD size = sizeof(path) - sizeof(wchar_t);
        memset(path, 0, sizeof(path));
        if (SHGetValueW(root, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\msedge.exe", NULL, NULL, path, &size) == ERROR_SUCCESS
            && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
            return path;
    }
    return L"";
}

/** The monitor with the game, the main one if the game is closed. A minimized game (fullscreen) counts where it was. */
static HMONITOR web_demo_getMonitor()
{
    return MonitorFromWindow(IsWindow(web_demo_gameWindow) ? web_demo_gameWindow : NULL, MONITOR_DEFAULTTOPRIMARY);
}

/** Place of the page's window when it is not maximized: the middle of the monitor. */
static RECT web_demo_getWindowArea(HMONITOR monitor)
{
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    RECT area = info.rcWork;
    InflateRect(&area, -(area.right - area.left) / 10, -(area.bottom - area.top) / 10);
    return area;
}

static BOOL CALLBACK web_demo_addBrowserWindow(HWND window, LPARAM list)
{
    wchar_t name[64];
    if (GetClassNameW(window, name, ARRAYSIZE(name)) && wcscmp(name, WEB_DEMO_BROWSER_CLASS) == 0)
        ((std::vector<HWND>*)list)->push_back(window);
    return TRUE;
}

/**
 * Thread: waits for the new window of the browser and maximizes it on the monitor of the game. The browser that already
 * runs opens the window where the last one was. param are the windows from before, freed here.
 */
static DWORD WINAPI web_demo_placeWindow(LPVOID param)
{
    std::vector<HWND>* oldWindows = (std::vector<HWND>*)param;
    for (DWORD start = GetTickCount(); GetTickCount() - start < WEB_DEMO_BROWSER_WAIT; Sleep(50)) {
        std::vector<HWND> windows;
        EnumWindows(web_demo_addBrowserWindow, (LPARAM)&windows);
        for (HWND window : windows) {
            // Not the tooltips and popups of the browser
            bool isNew = std::find(oldWindows->begin(), oldWindows->end(), window) == oldWindows->end();
            if (!isNew || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) || !(GetWindowLongW(window, GWL_STYLE) & WS_THICKFRAME))
                continue;
            HMONITOR monitor = web_demo_getMonitor(); // now: a fullscreen game changes the monitor back when it loses the focus
            if (!IsZoomed(window) || MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) != monitor) {
                RECT area = web_demo_getWindowArea(monitor);
                ShowWindow(window, SW_SHOWNORMAL);
                SetWindowPos(window, NULL, area.left, area.top, area.right - area.left, area.bottom - area.top, SWP_NOZORDER | SWP_NOACTIVATE);
                ShowWindow(window, SW_MAXIMIZE);
            }
            SetForegroundWindow(window);
            delete oldWindows;
            return 0;
        }
    }
    delete oldWindows;
    return 0;
}

/** Opens the address in a window of its own on the monitor of the game. False if the default browser can not do it. */
static bool web_demo_openAppWindow(const std::string& url)
{
    std::wstring browser = web_demo_getAppBrowser();
    if (browser.empty())
        return false;
    RECT area = web_demo_getWindowArea(web_demo_getMonitor());
    std::vector<HWND>* oldWindows = new std::vector<HWND>();
    EnumWindows(web_demo_addBrowserWindow, (LPARAM)oldWindows);

    // The address has only ASCII letters and no quotes, it is encoded
    std::wstring commandLine = L"\"" + browser + L"\" \"--app=" + std::wstring(url.begin(), url.end()) + L"\""
        + L" --window-position=" + std::to_wstring(area.left) + L"," + std::to_wstring(area.top)
        + L" --window-size=" + std::to_wstring(area.right - area.left) + L"," + std::to_wstring(area.bottom - area.top);
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process;
    if (!CreateProcessW(browser.c_str(), &commandLine[0], NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) {
        delete oldWindows;
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    web_demo_windowThread = CreateThread(NULL, 0, web_demo_placeWindow, oldWindows, 0, NULL);
    if (!web_demo_windowThread)
        delete oldWindows;
    return true;
}

/** Opens the page with the demo, the one with the list if the demo is not in it. */
static void web_demo_openBrowser(int port, const std::wstring& demoPath)
{
    std::string url = "http://127.0.0.1:" + std::to_string(port) + "/demo-player";
    for (auto& [key, file] : web_demo_demos) {
        if (_wcsicmp(file.path.c_str(), demoPath.c_str()) == 0) {
            std::string name = web_demo_getDemoName(file);
            std::vector<char> encoded(name.size() * 3 + 1);
            mg_url_encode(name.c_str(), name.size(), encoded.data(), encoded.size());
            url += std::string("?demo=") + encoded.data();
            break;
        }
    }
#if DEBUG
    if (getenv("WEB_DEMO_NO_BROWSER")) { // automated tests open the address in their own browser
        printf("%s\n", url.c_str());
        fflush(stdout);
        return;
    }
#endif
    if (web_demo_openAppWindow(url))
        return;
    if ((INT_PTR)ShellExecuteA(NULL, "open", url.c_str(), NULL, NULL, SW_SHOWNORMAL) <= 32)
        web_demo_showError("The web browser can not be opened.");
}

/** Arguments of the process, the first one is the path of the exe. */
static std::vector<std::wstring> web_demo_getArguments()
{
    std::vector<std::wstring> arguments;
    int count = 0;
    LPWSTR* list = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 0; list && i < count; i++)
        arguments.push_back(list[i]);
    LocalFree(list);
    return arguments;
}

bool web_demo_isServerProcess()
{
    std::vector<std::wstring> arguments = web_demo_getArguments();
    return arguments.size() >= 5 && arguments[1] == WEB_DEMO_ARGUMENT;
}

void web_demo_runServer()
{
    std::vector<std::wstring> arguments = web_demo_getArguments();
    const std::wstring& demoPath = arguments[2];
    web_demo_gameWindow = (HWND)(UINT_PTR)wcstoul(arguments[3].c_str(), NULL, 10);
    web_demo_rootPaths.assign(arguments.begin() + 4, arguments.end());
    web_demo_findDemos();
    std::wstring className = web_demo_getWindowClass();

    // Two demos opened at once: the second process waits until the first one has its window
    HANDLE mutex = CreateMutexW(NULL, FALSE, WEB_DEMO_MUTEX);
    WaitForSingleObject(mutex, 15000);

    if (int port = web_demo_findServer(className)) {
        ReleaseMutex(mutex);
        web_demo_openBrowser(port, demoPath);
        if (web_demo_windowThread)
            WaitForSingleObject(web_demo_windowThread, WEB_DEMO_BROWSER_WAIT + 5000);
        ExitProcess(EXIT_SUCCESS);
    }

    mg_log_set(MG_LL_NONE);
    mg_mgr mgr;
    mg_mgr_init(&mgr);
    if (!web_demo_listen(&mgr)) {
        ReleaseMutex(mutex);
        web_demo_showError("The demo can not be played, the network ports for the player are not free.");
        ExitProcess(EXIT_FAILURE);
    }

    WNDCLASSW windowClass = {};
    windowClass.lpfnWndProc = web_demo_windowProc;
    windowClass.hInstance = GetModuleHandleW(NULL);
    windowClass.lpszClassName = className.c_str();
    RegisterClassW(&windowClass);
    CreateWindowExW(0, className.c_str(), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, windowClass.hInstance, NULL);
    ReleaseMutex(mutex);

    web_demo_lastUse = GetTickCount();
    web_demo_openBrowser(web_demo_port, demoPath);

    while (GetTickCount() - web_demo_lastUse < WEB_DEMO_IDLE_TIME) {
        mg_mgr_poll(&mgr, 20);
        web_demo_updateDownloads();
        for (mg_connection* c = mgr.conns; c; c = c->next) {
            if (c->is_websocket)
                web_demo_lastUse = GetTickCount();
        }
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&message);
    }
    mg_mgr_free(&mgr);
    ExitProcess(EXIT_SUCCESS);
}

bool web_demo_open(const std::wstring& demoPath, const std::vector<std::wstring>& rootPaths, void* gameWindow)
{
    wchar_t exePath[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, exePath, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || rootPaths.empty())
        return false;
    // Names of files can not have quotes, and no path here ends with a backslash that would escape the quote
    std::wstring commandLine = L"\"" + std::wstring(exePath) + L"\" " WEB_DEMO_ARGUMENT L" \"" + demoPath + L"\" "
        + std::to_wstring((unsigned long)(UINT_PTR)gameWindow);
    for (const std::wstring& rootPath : rootPaths)
        commandLine += L" \"" + rootPath + L"\"";

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_FORCEOFFFEEDBACK;
    PROCESS_INFORMATION process;
    // The game can be in a job (Steam, a debugger) that ends its processes with it. Not every job can be left
    BOOL ok = CreateProcessW(exePath, &commandLine[0], NULL, NULL, FALSE, CREATE_BREAKAWAY_FROM_JOB, NULL, NULL, &startup, &process);
    if (!ok)
        ok = CreateProcessW(exePath, &commandLine[0], NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process);
    if (!ok)
        return false;
    AllowSetForegroundWindow(process.dwProcessId); // the browser is opened by it, in front of the game
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
