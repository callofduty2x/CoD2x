/*
 * Demo player in the web browser. The player is CoD2-Web built for CoD2x: one gzipped HTML file that is part of this DLL
 * (src/embedded/cod2web.html.gz, see cod2web.md there). Nothing is downloaded, it works offline.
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
 *   /files.json?demo=<name>      files for the demo: the IWD files it was recorded with and the list of all the demos
 *   /game/<IWD file>             read in parts (Range)
 *   /game/demos/<name>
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

#define WEB_DEMO_ARGUMENT       L"--web-demo"       // CoD2MP_s.exe --web-demo <demo> <window of the game> <folder of the game> <another folder of the game>
#define WEB_DEMO_BROWSER_CLASS  L"Chrome_WidgetWin_1" // windows of the browsers made of Chromium
#define WEB_DEMO_BROWSER_WAIT   15000               // for the window of the page
#define WEB_DEMO_PORT           28968               // the first one; settings of the player are saved by the browser for the port
#define WEB_DEMO_PORTS          10
#define WEB_DEMO_IDLE_TIME      (5 * 60 * 1000)
#define WEB_DEMO_MUTEX          L"Local\\CoD2x_web_demo"
#define WEB_DEMO_WM_GETPORT     (WM_APP + 1)
#define WEB_DEMO_MOD_PREFIX     "zzzz_"             // the files are loaded by their names, the ones of the mod as last

// The page, src/embedded/cod2web.html.gz (CMakeLists.txt)
extern "C" {
    extern const unsigned char binary_cod2web_html_gz_start[];
    extern const unsigned char binary_cod2web_html_gz_end[];
}

static std::vector<std::wstring> web_demo_rootPaths;            // of the game: fs_basepath, fs_homepath
static std::map<std::string, demoFile_t> web_demo_demos;        // by the name in the address
static std::map<std::string, std::string> web_demo_iwds;        // name in the address -> path in UTF-8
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
    return name.compare(0, 3, "iw_") == 0 || name.compare(0, 10, "localized_") == 0;
}

/** Finds the IWD files for the demo: of the game, and those the server had. All of main if demo is NULL. */
static std::vector<std::string> web_demo_findIwds(const demoFile_t* demo)
{
    demoInfo_t info;
    if (demo)
        demo_info_read(demo->path.c_str(), &info);
    std::vector<std::string> wanted;
    std::string serverNames = web_demo_toLower(info.iwdNames);
    for (size_t pos = 0; pos < serverNames.size(); ) {
        size_t end = std::min(serverNames.find(' ', pos), serverNames.size());
        if (end > pos)
            wanted.push_back(serverNames.substr(pos, end - pos) + ".iwd");
        pos = end + 1;
    }
    auto isWanted = [&](const std::string& name) { return wanted.empty() || std::find(wanted.begin(), wanted.end(), name) != wanted.end(); };

    std::wstring mainPath = web_demo_rootPaths[0] + L"\\main";
    std::vector<std::wstring> mainFiles = web_demo_listIwds(mainPath);

    // The zPAM of the demo is not here: the player loads the newest one of the others
    bool isZpamMissing = false;
    for (const std::string& name : wanted) {
        if (name.compare(0, 4, "zpam") == 0)
            isZpamMissing |= std::none_of(mainFiles.begin(), mainFiles.end(), [&](const std::wstring& file) { return web_demo_toLower(web_demo_toUtf8(file)) == name; });
    }

    std::vector<std::string> names;
    for (const std::wstring& file : mainFiles) {
        std::string name = web_demo_toUtf8(file);
        std::string lower = web_demo_toLower(name);
        if (web_demo_isGameIwd(lower) || isWanted(lower) || (isZpamMissing && lower.compare(0, 4, "zpam") == 0)) {
            web_demo_iwds[name] = web_demo_toUtf8(mainPath + L"\\" + file);
            names.push_back(name);
        }
    }
    std::wstring modPath = demo ? demo_files_getModPath(*demo, info) : L"";
    if (!modPath.empty()) {
        std::string prefix = WEB_DEMO_MOD_PREFIX + web_demo_toUtf8(modPath.substr(modPath.rfind(L'\\') + 1)) + "_";
        for (const std::wstring& file : web_demo_listIwds(modPath)) {
            std::string name = web_demo_toUtf8(file);
            if (isWanted(web_demo_toLower(name))) {
                web_demo_iwds[prefix + name] = web_demo_toUtf8(modPath + L"\\" + file);
                names.push_back(prefix + name);
            }
        }
    }
    return names;
}

/** {"files":["iw_00.iwd",...,"demos/match.dm_1",...],"demoTimes":{"demos/match.dm_1":1766000000000,...}} */
static std::string web_demo_getFilesJson(const std::string& demoName)
{
    web_demo_findDemos();
    auto demo = web_demo_demos.find(web_demo_toDemoKey(demoName));
    std::string files, times;
    for (const std::string& name : web_demo_findIwds(demo != web_demo_demos.end() ? &demo->second : NULL))
        web_demo_addJson(files, name);
    for (auto& [key, file] : web_demo_demos) {
        std::string name = web_demo_getDemoName(file);
        web_demo_addJson(files, "demos/" + name);
        web_demo_addJson(times, "demos/" + name);
        // 100 ns since 1601 -> ms since 1970
        uint64_t time = (uint64_t)file.time.dwHighDateTime << 32 | file.time.dwLowDateTime;
        times += ":" + std::to_string((int64_t)(time / 10000) - 11644473600000LL);
    }
    return "{\"files\":[" + files + "],\"demoTimes\":{" + times + "}}";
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
    return mg_strcmp(hm->method, mg_str("GET")) == 0 || mg_strcmp(hm->method, mg_str("HEAD")) == 0;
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
    } else if (uri == "/files.json" || uri == "/game/files.json") {
        length = mg_http_get_var(&hm->query, "demo", text, sizeof(text));
        std::string json = web_demo_getFilesJson(length > 0 ? std::string(text, length) : "");
        mg_http_reply(c, 200, "Content-Type: application/json\r\n" WEB_DEMO_HEADERS, "%.*s", (int)json.size(), json.c_str());
    } else if (uri.compare(0, 12, "/game/demos/") == 0 && web_demo_demos.count(web_demo_toDemoKey(uri.substr(12)))) {
        web_demo_replyFile(c, hm, web_demo_toUtf8(web_demo_demos[web_demo_toDemoKey(uri.substr(12))].path));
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
