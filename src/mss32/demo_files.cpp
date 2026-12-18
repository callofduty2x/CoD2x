/*
 * Finds the recorded demos: in the folders "demos" of main and of all the mods, with their subfolders. Used by the menu
 * Demos (demo_browser.cpp) and by the server of the demo player (web_demo.cpp), so both have the same list.
 */

#include "demo_files.h"

#include <string.h>
#include <wchar.h>
#include <algorithm>

#define DEMO_MOD_DEPTH          3           // "mods/test", "customMode/mods/test"
#define DEMO_SUBFOLDER_DEPTH    4           // inside of the folder demos
#define DEMO_MAX_FILES          20000
#define DEMO_MAX_FOLDERS        5000

struct demoSearch_t {
    std::vector<demoFile_t> files;
    int folders = 0;
};

void demoFile_t::setName(const std::wstring& newName)
{
    name = newName;
    path = demosPath + L"\\" + newName;
    std::replace(path.begin(), path.end(), L'/', L'\\');
}

bool demo_files_hasExtension(const std::wstring& name)
{
    size_t length = wcslen(DEMO_EXTENSION);
    return name.size() > length && _wcsicmp(name.c_str() + name.size() - length, DEMO_EXTENSION) == 0;
}

/** Calls found(data) for the files and folders of the folder. */
template<typename T>
static void demo_files_listFolder(demoSearch_t& search, const std::wstring& path, bool onlyFolders, T found)
{
    if (++search.folders > DEMO_MAX_FOLDERS)
        return;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileExW((path + L"\\*").c_str(), FindExInfoStandard, &data,
        onlyFolders ? FindExSearchLimitToDirectories : FindExSearchNameMatch, NULL, 0);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do {
        if (wcscmp(data.cFileName, L".") != 0 && wcscmp(data.cFileName, L"..") != 0)
            found(data);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

/** Adds the demos of a folder in demosPath ("" or "2025/") and of its subfolders. */
static void demo_files_findDemos(demoSearch_t& search, const std::wstring& demosPath, const std::wstring& game, const std::wstring& subfolder, int depth)
{
    demo_files_listFolder(search, demosPath + L"\\" + subfolder, false, [&](const WIN32_FIND_DATAW& data) {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < DEMO_SUBFOLDER_DEPTH)
                demo_files_findDemos(search, demosPath, game, subfolder + data.cFileName + L"/", depth + 1);
        } else if (demo_files_hasExtension(data.cFileName) && search.files.size() < DEMO_MAX_FILES) {
            demoFile_t file;
            file.demosPath = demosPath;
            file.game = game;
            file.setName(subfolder + data.cFileName);
            file.size = (uint64_t)data.nFileSizeHigh << 32 | data.nFileSizeLow;
            file.time = data.ftLastWriteTime;
            search.files.push_back(std::move(file));
        }
    });
}

/** Looks for the folders "demos" of the mods: game is the folder of a mod ("mods/test") or a folder with mods. */
static void demo_files_findMods(demoSearch_t& search, const std::wstring& rootPath, const std::wstring& game, int depth)
{
    std::wstring path = game.empty() ? rootPath : rootPath + L"\\" + game;
    std::replace(path.begin(), path.end(), L'/', L'\\');
    demo_files_listFolder(search, path, true, [&](const WIN32_FIND_DATAW& data) {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            return;
        if (_wcsicmp(data.cFileName, L"demos") == 0) {
            // "movie" has only IWD files for the playback (iwd.cpp), the file system does not open a demo there
            if (!game.empty() && _wcsicmp(game.c_str(), L"movie") != 0)
                demo_files_findDemos(search, path + L"\\" + data.cFileName, game, L"", 0);
        } else if (depth < DEMO_MOD_DEPTH) {
            demo_files_findMods(search, rootPath, game.empty() ? data.cFileName : game + L"/" + data.cFileName, depth + 1);
        }
    });
}

std::vector<demoFile_t> demo_files_find(const std::vector<std::wstring>& rootPaths)
{
    demoSearch_t search;
    for (const std::wstring& rootPath : rootPaths)
        demo_files_findMods(search, rootPath, L"", 0);
    std::sort(search.files.begin(), search.files.end(), [](const demoFile_t& a, const demoFile_t& b) { return CompareFileTime(&a.time, &b.time) > 0; });
    return search.files;
}

std::wstring demo_files_getModPath(const demoFile_t& file, const demoInfo_t& info)
{
    std::wstring mod(info.fsGame.size(), L'\0');
    mod.resize(MultiByteToWideChar(CP_ACP, 0, info.fsGame.c_str(), (int)info.fsGame.size(), &mod[0], (int)mod.size()));
    // The name is from the demo: only a folder inside of the game
    if (!mod.empty() && _wcsicmp(mod.c_str(), L"main") != 0 && mod.find_first_of(L":\"*?<>|") == std::wstring::npos
        && mod.find(L"..") == std::wstring::npos && !wcschr(L"/\\", mod[0])) {
        std::wstring path = file.demosPath.substr(0, file.demosPath.size() - file.game.size() - wcslen(L"/demos")) + mod;
        std::replace(path.begin(), path.end(), L'/', L'\\');
        while (path.back() == L'\\')
            path.pop_back();
        DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
            return path;
    }
    // The demo has no mod or its folder has another name here: the one the demo is in
    return _wcsicmp(file.game.c_str(), L"main") == 0 ? L"" : file.demosPath.substr(0, file.demosPath.size() - wcslen(L"/demos"));
}
