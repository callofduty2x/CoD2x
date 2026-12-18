#ifndef DEMO_FILES_H
#define DEMO_FILES_H

#include <windows.h>
#include <stdint.h>
#include <string>
#include <vector>

#include "demo_info.h"

#define DEMO_EXTENSION L".dm_1"

// A demo in a folder "demos" of the game
struct demoFile_t {
    std::wstring demosPath;         // "D:\game\mods\test\demos"
    std::wstring game;              // "mods/test", "main"
    std::wstring name;              // in demosPath, "/" between the folders, with the extension
    std::wstring path;              // of the file
    uint64_t size = 0;
    FILETIME time = {};             // last change
    bool isRead = false;            // info is filled
    demoInfo_t info;

    void setName(const std::wstring& newName);
};

// The engine is not used here: the menu Demos searches on its thread, the server of the demo player has no engine

// Finds the demos of main and of all the mods in the folders of the game (fs_basepath, fs_homepath), the newest first
std::vector<demoFile_t> demo_files_find(const std::vector<std::wstring>& rootPaths);

// Folder of the mod the demo was recorded with, empty if none. Its IWD files are in it and in main
std::wstring demo_files_getModPath(const demoFile_t& file, const demoInfo_t& info);

bool demo_files_hasExtension(const std::wstring& name);

#endif
