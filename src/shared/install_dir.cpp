#include "install_dir.h"

#include "shared.h"

#if COD2X_WIN32
    #include <windows.h>
#else
    #include <unistd.h>
#endif
#include <sys/stat.h>
#include <cstdio>

#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_file.h"


#define INSTALL_DIR_DVAR    "fs_cod2xInstallPath"

enum {
    INSTALL_DIR_AUTO = 0,
    INSTALL_DIR_BASE = 1,
    INSTALL_DIR_HOME = 2,
};


std::string install_dir_getMainOf(const char* pathDvar) {
    dvar_t* dvar = Dvar_GetDvarByName(pathDvar);
    if (!dvar || !dvar->value.string || dvar->value.string[0] == '\0')
        return "";
    return std::string((const char*)dvar->value.string) + WL("\\", "/") + "main";
}

static void install_dir_create(const std::string& path) {
    #if COD2X_WIN32
        CreateDirectoryA(path.c_str(), NULL);
    #endif
    #if COD2X_LINUX
        mkdir(path.c_str(), 0755);
    #endif
}

bool install_dir_isWritable(const std::string& mainDir) {
    install_dir_create(mainDir.substr(0, mainDir.find_last_of("/\\")));
    install_dir_create(mainDir);

    std::string path = mainDir + WL("\\", "/") + "cod2x." + std::to_string(WL(GetCurrentProcessId(), getpid())) + ".test";
    FILE* f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    fclose(f);
    remove(path.c_str());
    return true;
}

// The value of the dvar, also before it is registered (set from the command line)
static int install_dir_getMode() {
    return Dvar_GetDvarByName(INSTALL_DIR_DVAR) ? Dvar_GetInt(INSTALL_DIR_DVAR) : INSTALL_DIR_AUTO;
}

std::string install_dir_getMain() {
    std::string base = install_dir_getMainOf("fs_basepath");
    std::string home = install_dir_getMainOf("fs_homepath");

    // On Windows fs_homepath is fs_basepath unless it is set, there is nothing to choose from then
    if (home.empty() || base.empty() || FS_FilenameCompare(home.c_str(), base.c_str()) == 0)
        return base;

    int mode = install_dir_getMode();
    if (mode == INSTALL_DIR_BASE)
        return base;
    if (mode == INSTALL_DIR_HOME)
        return home;

    // The game folder, also when the admin has the files in fs_homepath. The game folder of a hosting is
    // read-only. Without a writable folder it stays the game folder, what needs to write the files tells so.
    if (!install_dir_isWritable(base) && install_dir_isWritable(home))
        return home;
    return base;
}

void install_dir_check() {
    int mode = install_dir_getMode();
    if (mode == INSTALL_DIR_AUTO)
        return;
    if (mode != INSTALL_DIR_BASE && mode != INSTALL_DIR_HOME)
        Com_Error(ERR_FATAL, INSTALL_DIR_DVAR " %d: unknown value, use 0 (chosen by the game), 1 (fs_basepath) or 2 (fs_homepath)\n", mode);

    const char* pathDvar = mode == INSTALL_DIR_BASE ? "fs_basepath" : "fs_homepath";
    std::string mainDir = install_dir_getMainOf(pathDvar);
    if (mainDir.empty())
        mainDir = install_dir_getMainOf("fs_basepath");

    if (!install_dir_isWritable(mainDir))
        Com_Error(ERR_FATAL, INSTALL_DIR_DVAR " %d: the folder %s (%s) can not be written\n", mode, mainDir.c_str(), pathDvar);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void install_dir_init() {
    Dvar_RegisterInt(INSTALL_DIR_DVAR, INSTALL_DIR_AUTO, INSTALL_DIR_AUTO, INSTALL_DIR_HOME, (dvarFlags_e)(DVAR_CHANGEABLE_RESET));
}
