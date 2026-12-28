#ifndef INSTALL_DIR_H
#define INSTALL_DIR_H

#include <string>

// The main folder the files that CoD2x writes by itself are installed in: the CoD2x IWD files of the client
// (iwd.cpp) and the automatic zPAM updates of the server (zpam.cpp). The game loads IWD files from the main folder
// of fs_basepath (the game folder) and of fs_homepath, the dvar fs_cod2xInstallPath chooses one of them:
//   0  chosen by the game (default): the game folder, fs_homepath if the game folder can not be written
//   1  fs_basepath
//   2  fs_homepath
// A folder chosen with 1 or 2 has to be writable, the game does not start otherwise.

// "<path>/main" of fs_basepath, fs_homepath or fs_cdpath, empty if the path is not set
std::string install_dir_getMainOf(const char* pathDvar);

// If this process can create a file in the main folder. The folder is created if it does not exist: the game
// creates the main folder of fs_homepath only with its first file.
bool install_dir_isWritable(const std::string& mainDir);

// The main folder the files are installed in, empty if fs_basepath is not set
std::string install_dir_getMain();

// Called when the file system starts for the first time: an error if the folder chosen with fs_cod2xInstallPath
// can not be written
void install_dir_check();

void install_dir_init();

#endif
