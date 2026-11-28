#include "iwd.h"
#include "shared.h"
#include "zpam.h"

#if COD2X_WIN32
    #include <windows.h>
#endif
#include <dirent.h>
#include <sys/stat.h>   // stat, mkdir
#include <cstdio>       // fopen, fwrite, fclose
#include <cerrno>       // errno
#include <cstring>      // strerror
#include <cstdarg>      // va_list
#include <string>       // std::string
#include <vector>       // std::vector

#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_shared.h"
#include "cod2_file.h"
#include "cod2_cmd.h"
#if COD2X_WIN32
    #include "cod2_client.h"
#endif


// Macros to declare and use embedded files
// Windows strip the underscore prefix from symbol names, Linux does not
#if COD2X_WIN32
    #define EMBEDDED_FILE_DECLARATIONS(filename) \
        extern const unsigned char binary_##filename##_start[]; \
        extern const unsigned char binary_##filename##_end[];
    #define EMBEDDED_FILE_SYMBOLS(filename) \
        binary_##filename##_start, binary_##filename##_end
#endif
#if COD2X_LINUX
    #define EMBEDDED_FILE_DECLARATIONS(filename) \
        extern const unsigned char _binary_##filename##_start[]; \
        extern const unsigned char _binary_##filename##_end[];
    #define EMBEDDED_FILE_SYMBOLS(filename) \
        _binary_##filename##_start, _binary_##filename##_end
#endif

// Define embedded files
// The file name depends on the name used in CMakeLists.txt - file name is used with non-alphanumeric characters replaced by '_'
// Only the client has the CoD2x IWD files (CMakeLists.txt embeds them only into mss32.dll)
#if COD2X_WIN32
extern "C" {
    EMBEDDED_FILE_DECLARATIONS(iw_CoD2x_01_iwd)
    EMBEDDED_FILE_DECLARATIONS(iw_CoD2x_02_iwd)
}
#endif

#define NUM_IW_IWDS 25 // Original

// CoD2x IWD files (main/iw_CoD2x_NN.iwd) - assets of the client: menus, materials, images.
//   - Only the client has them. They are embedded in mss32.dll and written into main; on every start of the file
//     system the file is compared with the embedded one and replaced if it differs, other iw_CoD2x_* files are deleted.
//   - The client loads them by itself on every server (iwd_cod2xIwdIsLoaded) and they are not part of the pure check:
//     their files are opened even if the server does not have the IWD (FS_IwdIsPure) and their checksums are not sent
//     to the server (FS_ReferencedIwdPureChecksums). The server does not need them, so a new one can be added in any
//     version, without a new protocol.
//   - Order: a higher number wins over a lower one and over the original iw_NN files, IWD files of mods win over them.
//   - A released file is not changed, new assets get the next number (iw_CoD2x_01 is the file of 1.4.5.1 - 1.4.6.x).
//   - They are loaded also on vanilla and older CoD2x servers: what changes the game there is gated by g_cod2x in the code.
#define IWD_COD2X_PREFIX "iw_CoD2x_"
#if COD2X_WIN32
struct iwd_cod2xIwd_t {
    const char* name;
    const unsigned char* start;
    const unsigned char* end;
};
static const iwd_cod2xIwd_t iwd_cod2xIwds[] = {
    { IWD_COD2X_PREFIX "01", EMBEDDED_FILE_SYMBOLS(iw_CoD2x_01_iwd) }, // 1.4.5.1: radar images, main menu
    { IWD_COD2X_PREFIX "02", EMBEDDED_FILE_SYMBOLS(iw_CoD2x_02_iwd) }, // 1.4.7.1
};
#define NUM_IW_COD2X_IWDS ((int)(sizeof(iwd_cod2xIwds) / sizeof(iwd_cod2xIwds[0])))
#else
#define NUM_IW_COD2X_IWDS 0 // The server has none, the files of older versions are deleted
#endif

dvar_t* com_writeConfig = NULL;


/**
 * Cleanup newer or testing CoD2x IWD files
 */
static void iwd_cleanupCoD2xIwdFiles() {
    dvar_t* fs_basePath = Dvar_GetDvarByName("fs_basepath");
    if (!fs_basePath || !fs_basePath->value.string || fs_basePath->value.string[0] == '\0') {
        Com_Printf("CoD2x IWD cleanup: fs_basepath not set, skipping.\n");
        return;
    }

    const char* sep = WL("\\", "/");
    char mainDir[MAX_OSPATH * 2] = {0};
    snprintf(mainDir, sizeof(mainDir), "%s%smain", (const char*)fs_basePath->value.string, sep);

    // Testing version of an IWD: iw_CoD2x_xx_1.4.5.1-test.1.iwd  vs  iw_CoD2x_xx.iwd
    // CI builds: iw_CoD2x_xx_1.4.6.9-dev.abc1234.iwd, iw_CoD2x_xx_1.4.6.9-language.abc1234.iwd, iw_CoD2x_xx_1.4.6.9-pr.12.iwd
    // versionPart is the rest of the file name after the IWD name
    auto isOtherTestVersion = [](const char* versionPart) -> bool {
        if (*versionPart == '.')
            return false; // release version
        if (APP_VERSION_IS_TEST)
            return FS_FilenameCompare(versionPart, "_" APP_VERSION ".iwd") != 0; // not exactly the current test version (-test.1 vs -test.10), delete it
        return true; // if it does not end with .iwd, delete it (it's a testing version)
    };

    auto shouldDelete = [&isOtherTestVersion](const char* filename) -> bool {
        // Only consider IWD files
        const char* dot = strrchr(filename, '.');
        if (!dot || FS_FilenameCompare(dot, ".iwd") != 0) return false;

        // Must start with iw_CoD2x_
        const char* prefix = IWD_COD2X_PREFIX;
        size_t prefixLen = strlen(prefix);
        if (I_strnicmp(filename, prefix, prefixLen) != 0) return false;

        // Expect two digits after prefix
        if (!isdigit((unsigned char)filename[prefixLen]) || !isdigit((unsigned char)filename[prefixLen + 1])) {
            return false;
        }
        int num = (filename[prefixLen] - '0') * 10 + (filename[prefixLen + 1] - '0');

        // Delete higher-numbered IWDs (downgrade protection; the server has no CoD2x IWD files - all of them)
        if (num > NUM_IW_COD2X_IWDS) return true;

        // Delete testing versions
        return isOtherTestVersion(filename + prefixLen + 2); // after the two digits
    };


    DIR* dir = opendir(mainDir);
    if (!dir) return;

    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        const char* name = ent->d_name;

        // skip dot entries
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;

        // build full path and filter directories via stat
        char fullPath[MAX_OSPATH * 2] = {0};
        snprintf(fullPath, sizeof(fullPath), "%s%s%s", mainDir, sep, name);

        struct stat st;
        if (stat(fullPath, &st) == 0 && S_ISDIR(st.st_mode)) {
            continue;
        }

        if (shouldDelete(name)) {
            if (remove(fullPath) == 0) {
                Com_Printf("Deleted CoD2x IWD: %s\n", fullPath);
            } else {
                Com_Error(ERR_FATAL, "Failed to delete CoD2x IWD: %s (errno=%d)\n", fullPath, errno);
            }
        }
    }
    closedir(dir);

}


// Write embedded file if it doesn’t already exist
void iwd_extractFiles(const char* out_path, const unsigned char* start, const unsigned char* end) {
    size_t size = (size_t)(end - start);

    // Check if file already exists with the same content
    struct stat st;
    if (stat(out_path, &st) == 0) {
        bool same = false;
        if ((size_t)st.st_size == size) {
            // The same size is not enough - a changed IWD can have the same size (changed font metrics)
            FILE* existing = fopen(out_path, "rb");
            if (existing) {
                same = true;
                unsigned char buffer[65536];
                for (size_t offset = 0; same && offset < size; ) {
                    size_t chunk = size - offset < sizeof(buffer) ? size - offset : sizeof(buffer);
                    same = fread(buffer, 1, chunk, existing) == chunk && memcmp(buffer, start + offset, chunk) == 0;
                    offset += chunk;
                }
                fclose(existing);
            }
        }
        if (same) {
            return; // file already exists with the same content
        } else {
            // file exists but its content is different, delete it
            int result = remove(out_path);
            if (result != 0) {
                Com_Error(ERR_FATAL, "Error while extracting IWD file to '%s'. Error while deleting existing file: %s\n", out_path, strerror(errno));
                return;
            }
        }
    }

    FILE* f = fopen(out_path, "wb");
    if (!f) {
        Com_Error(ERR_FATAL, "Error while extracting IWD file to '%s'. Error while opening file: %s\n", out_path, strerror(errno));
        return;
    }

    size_t written = fwrite(start, 1, size, f);
    fclose(f);

    if (written != size) {
        Com_Error(ERR_FATAL, "Error while extracting IWD file to '%s'. Error while writing to file: %s\n", out_path, strerror(errno));
        return;
    }
}

/**
 * Path of an embedded iwd file in the main folder, false if fs_basepath is not set
 *   path/main/iw_CoD2x_01.iwd
 *   path/main/iw_CoD2x_01_1.4.5.1-test.1.iwd - for test versions, file will be deleted
 */
bool iwd_getIwdFilePathInMain(const char* iwdFileName, char* path, size_t size) {
    dvar_t* fs_basePath = Dvar_GetDvarByName("fs_basepath"); // installation directory of the game
    if (!fs_basePath || !fs_basePath->value.string || fs_basePath->value.string[0] == '\0')
        return false;

    const char* pathSeparator = WL("\\", "/");
    const char* testVersion = APP_VERSION_IS_TEST ? "_" APP_VERSION : "";
    snprintf(path, size, "%s%smain%s%s%s.iwd", (const char*)fs_basePath->value.string, pathSeparator, pathSeparator, iwdFileName, testVersion);
    return true;
}

/**
 * Extract embedded iwd file file into main folder
 */
void iwd_extractIwdFileToMain(const char* iwdFileName, const unsigned char* start, const unsigned char* end) {
    char newFile[MAX_OSPATH * 2];
    if (!iwd_getIwdFilePathInMain(iwdFileName, newFile, sizeof(newFile))) {
        Com_Error(ERR_FATAL, "Error while extracting IWD file '%s' into main folder. Dvar fs_basepath not found\n", iwdFileName);
        return;
    }

    iwd_extractFiles(newFile, start, end);
}


#if COD2X_WIN32

/**
 * Index of the CoD2x IWD file (iwd_cod2xIwds) with this file name, -1 if it is not one of this version.
 * fileName is with or without ".iwd": "iw_CoD2x_01.iwd", test versions "iw_CoD2x_01_1.4.5.1-test.1.iwd"
 */
static int iwd_cod2xIwdIndex(const char* fileName) {
    for (int i = 0; i < NUM_IW_COD2X_IWDS; i++) {
        char name[MAX_QPATH];
        snprintf(name, sizeof(name), "%s%s", iwd_cod2xIwds[i].name, APP_VERSION_IS_TEST ? "_" APP_VERSION : "");
        size_t length = strlen(name);
        if (I_strnicmp(fileName, name, length) == 0 && (fileName[length] == '\0' || FS_FilenameCompare(fileName + length, ".iwd") == 0))
            return i;
    }
    return -1;
}

/**
 * If the client loads the CoD2x IWD file. The server does not check these files, so the client decides alone -
 * the place for a condition of one file (only in the menu, only on servers with some protocol, ...).
 */
static bool iwd_cod2xIwdIsLoaded(int index) {
    (void)index;
    return true;
}

/**
 * True if the loaded IWD is a CoD2x IWD file written by this client: main/iw_CoD2x_NN.iwd in fs_basepath.
 * Not a file with that name in a mod folder or another path - those are checked by pure servers like any other IWD.
 */
static bool iwd_isCoD2xIwd(iwd_t* iwd) {
    int index = iwd_cod2xIwdIndex(iwd->iwdBasename);
    if (index < 0)
        return false;

    char path[MAX_OSPATH * 2];
    return iwd_getIwdFilePathInMain(iwd_cod2xIwds[index].name, path, sizeof(path)) && FS_FilenameCompare(iwd->iwdFilename, path) == 0;
}

// Returns 1 if the IWD can be used on the connected server: not connected to a pure server, or the server has an IWD
// with the same checksum. FS_FOpenFileRead and the file list skip the files of other IWDs.
// 004219e0    int32_t FS_IwdIsPure(void* iwd @ edx)
int FS_IwdIsPure(iwd_t* iwd) {
    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), 0x004219e0, 0, EDX(iwd));

    // CoD2x: the CoD2x IWD files are not checked, the server does not have them
    if (!ret && iwd_isCoD2xIwd(iwd))
        ret = 1;
    // CoD2x: End

    return ret;
}
int FS_IwdIsPure_Win32() {
    iwd_t* iwd;
    ASM( movr, iwd, "edx" );

    return FS_IwdIsPure(iwd);
}

// Returns the pure checksums of the IWDs the client has read files from ("@ sum sum ... checksum"), sent to a pure
// server by the "cp" command (CL_SendPureChecksums). The server drops a client with a checksum it does not have.
// 0043c330    char* FS_ReferencedIwdPureChecksums()
char* FS_ReferencedIwdPureChecksums() {
    // CoD2x: the CoD2x IWD files are not sent, the server does not have them
    for (searchpath_t* sp = fs_searchpaths; sp; sp = sp->next) {
        if (sp->iwd && sp->iwd->referenced && iwd_isCoD2xIwd(sp->iwd)) {
            sp->iwd->referenced = 0;
            Com_DPrintf("CoD2x IWD is not sent to the pure server: %s\n", sp->iwd->iwdBasename);
        }
    }
    // CoD2x: End

    // Call the original function
    char* ret;
    ASM_CALL(RETURN(ret), 0x0043c330);
    return ret;
}

#endif // COD2X_WIN32


/**
 * Is called when game needs to verify if particular iwd file is part of installation, not custom mod
 * Since we added new iw_CoD2x_01.iwd files, we need to make sure these files are accepted
 * iwd might be "main/zpam_maps_v4"
 * base might be "main"
 */
qboolean FS_iwIwd(char *iwd, const char *base)
{
	char *pszLoc;
	char szFile[MAX_QPATH];
	int i;

	for ( i = 0; i < NUM_IW_IWDS; ++i )
	{
        const char *filename = va("%s/iw_%02d", base, i); // check if it starts with this
		if ( !FS_FilenameCompare(iwd, filename) )
			return qtrue;
	}

    // CoD2x: the CoD2x IWD files (iw_CoD2x_NN, any number and test version) are files of the game for the client and
    // the server: they are not downloaded from a server and do not make the server modded
    {
        const char *filename = va("%s/" IWD_COD2X_PREFIX, base); // check if it starts with this
        if ( !I_strnicmp(iwd, filename, strlen(filename)) )
            return qtrue;
    }
    // CoD2x: End

	pszLoc = strstr(iwd, "localized_");

	if ( pszLoc )
	{
		strcpy(szFile, iwd);
		szFile[pszLoc - iwd + 10] = 0;

		if ( !FS_FilenameCompare(szFile, va("%s/localized_", base)) )
		{
			strcpy(szFile, pszLoc + 10);
			I_strlwr(szFile);

			for ( i = 0; i < NUM_IW_IWDS; ++i )
			{
				if ( strstr(szFile, va("_iw%02d", i)) )
					return qtrue;
			}
		}
	}

	return qfalse;
}
qboolean FS_iwIwd_Win32() {
	char* iwd;  ASM( movr, iwd,  "edi" );
    char* base; ASM( movr, base, "ebx" );
    return FS_iwIwd(iwd, base);
}
qboolean FS_iwIwd_Linux(char *iwd, const char *base) {
    return FS_iwIwd(iwd, base);
}



#if COD2X_WIN32

// Two sets of the processed-file log produced by Sys_ListFiles.
// 'Current' accumulates during the active FS session. On every FS restart
// (FS_RegisterDvars) the current log is moved into 'previous' and a fresh
// current log is started. This way, after disconnecting from a server (which
// reloads the files), the log from the previous session is still available.
static std::string fs_processedListCurrent;
static std::string fs_processedListPrevious;

// Append a formatted line to the current processed-file log. Also prints it to
// the console so the live behaviour is preserved.
static void iwd_processedLog(const char* format, ...) {
    va_list val;
    va_start(val, format);
    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), format, val);
    va_end(val);

    Com_Printf("%s", buffer);
    fs_processedListCurrent += buffer;
}

// Rotate the current log into the previous one and clear the current log.
// Called from FS_RegisterDvars on every FS restart.
static void iwd_processedList_Rotate() {
    fs_processedListPrevious = fs_processedListCurrent;
    fs_processedListCurrent.clear();
}

// Set while the map / devmap command starts the server of this game (listen server), see iwd_beforeMapCommand
static bool iwd_listenServerStarting = false;

// Splits the space separated IWD names of sv_iwdNames ("zpam_maps_v7 zpam412 iw_15 ...", at most 1024).
// Not with Cmd_TokenizeString: Sys_ListFiles runs in FS_Restart, which can be called inside a command
// (map / devmap, disconnect) - the engine has one tokenized string and the command would lose its arguments.
static std::vector<std::string> iwd_splitNames(const char* names) {
    std::vector<std::string> result;
    const char* p = names ? names : "";
    while (*p && result.size() < 1024) {
        while (*p && isspace((unsigned char)*p))
            p++;
        const char* start = p;
        while (*p && !isspace((unsigned char)*p))
            p++;
        if (p > start)
            result.push_back(std::string(start, p - start));
    }
    return result;
}

// Console command "fs_processedList": print the previous and the current
// processed-file logs.
static void iwd_processedList_Cmd() {
    Com_Printf("------------------ fs_processedList ------------------\n");
    Com_Printf("=== Previous session ===\n");
    Com_Printf("%s", fs_processedListPrevious.empty() ? "(empty)\n" : fs_processedListPrevious.c_str());
    Com_Printf("\n\n=== Current session ===\n");
    Com_Printf("%s", fs_processedListCurrent.empty() ? "(empty)\n" : fs_processedListCurrent.c_str());
    Com_Printf("------------------------------------------------------\n");
}

// Windows only
// Called when the game needs to list files in a directory
char** Sys_ListFiles(char* extension, int32_t* numFiles, int32_t wantsubs) {
    // Load parameters from registers
    char* directory;
    char* filter;
    ASM( movr, directory, "eax" );
    ASM( movr, filter, "edx" );

    // Call the original function
    char** result;
    ASM_CALL(RETURN(result), 0x00463e70, 3, EAX(directory), EDX(filter), PUSH(extension), PUSH(numFiles), PUSH(wantsubs));
    // directory: D:\\CoD2x\\bin\\windows\\main
    // extension: "iwd"
    // result[0] = "iw_00.iwd"

    // When the game starts for the first time, load only the original IWD files
    // The main folder might contain mix of mods from different servers that might cause "iwd sum mismatch" errors when running the game
    // This will make sure these mods are not loaded at startup, but will be loaded when connecting to the game

    // No files in this folder (propably raw, devraw, etc)
    if (*numFiles <= 0) {
        return result;
    }

    // Read value via function to get value even if dvar is not registered yet
    int dedicatedValue = Dvar_GetInt("dedicated");

    // Server - load all IWD files, only the zPAM version is selected
    if (dedicatedValue > 0) {
        *numFiles = zpam_filterIwds(directory, result, *numFiles);
        return result;
    }


    const char* fs_game = Dvar_GetString("fs_game");

    // Helper: check whether 'path' ends with 'suffix', treating '\\' and '/' as equivalent (case-insensitive)
    // The suffix must be preceded by a separator (or occupy the whole path).
    auto pathEndsWith = [](const char* path, const char* suffix) -> bool {
        if (!suffix || suffix[0] == '\0') return false;
        size_t pathLen = strlen(path);
        size_t suffixLen = strlen(suffix);
        if (pathLen < suffixLen) return false;
        const char* pathEnd = path + pathLen - suffixLen;
        // Must be at the start or preceded by a path separator
        if (pathEnd != path && *(pathEnd - 1) != '\\' && *(pathEnd - 1) != '/') return false;
        for (size_t k = 0; k < suffixLen; k++) {
            char pc = pathEnd[k]; if (pc == '\\') pc = '/';
            char sc = suffix[k];  if (sc == '\\') sc = '/';
            if (tolower((unsigned char)pc) != tolower((unsigned char)sc)) return false;
        }
        return true;
    };

    // Extract the folder name from directory.
    // First check whether directory corresponds to fs_game (which may contain slashes).
    // Fall back to the last path segment only when that check fails.
    const char* folder;
    if (fs_game && fs_game[0] != '\0' && pathEndsWith(directory, fs_game)) {
        folder = fs_game;
    } else {
        const char* lastSlash = nullptr;
        for (const char* p = directory; *p; ++p) {
            if (*p == '\\' || *p == '/') lastSlash = p;
        }
        folder = lastSlash ? lastSlash + 1 : directory;
    }

    // This is fs_game folder
    bool isFsGameFolder = fs_game && fs_game[0] != '\0' && pathEndsWith(directory, fs_game);


    {
        // The original function created list of loaded iwd files
        // We will remove some entries from this list via filtering
        int writeIndex = 0;
        int i;
        for (i = 0; i < *numFiles; i++) {
            //Com_Printf("File: %s\n", result[i]);

            // Is running listen server, this function is called with clientState == CLIENT_STATE_CHALLENGING
            // When disconnecting from listen server, sv_running will still be true, so we need to check clientState != DISCONNECTED
            // The map / devmap command starting the listen server loads its files before the map is checked (iwd_beforeMapCommand)
            bool isListenServer = (COD2X_WIN32 && sv_running && sv_running->value.boolean && clientState != CLIENT_STATE_DISCONNECTED) || iwd_listenServerStarting;

            if (i == 0) {
                const char* fs_basepath = Dvar_GetString("fs_basepath");
                const char* systeminfo = CL_GetConfigString(CS_SYSTEMINFO);
                const char* sv_iwdNames = Info_ValueForKey(systeminfo, "sv_iwdNames");
                iwd_processedLog("Processing directory ^9%s^7\n", directory);
                iwd_processedLog("  fs_basepath:        ^9%s^7\n", (fs_basepath && fs_basepath[0]) ? fs_basepath : "(empty)");
                iwd_processedLog("  fs_game:            ^9%s^7\n", (fs_game && fs_game[0]) ? fs_game : "(empty)");

                // Print each file required by the server on its own line, quoted, so the
                // exact tokens are visible (this is what the loaded files are matched against)
                std::vector<std::string> required = iwd_splitNames(sv_iwdNames);
                iwd_processedLog("  Required by server: ^9%d file(s)^7\n", (int)required.size());
                for (const std::string& name : required) {
                    iwd_processedLog("    ^9\"%s\"^7\n", name.c_str());
                }
            }

            // Keep the original file name pointer for logging (the entry gets swapped below)
            char* currentFile = result[i];

            // Reason describing why the file is loaded or ignored (filled below, used for the log)
            char reason[256] = "not required";

            // Remove ".iwd" extension from result[i]
            char iwIwdName[MAX_QPATH];
            char* dot = strrchr(result[i], '.');
            int len = dot ? (int)(dot - result[i]) : (int)strlen(result[i]);
            snprintf(iwIwdName, sizeof(iwIwdName), "/%.*s", len, result[i]);

            bool allowFileToBeLoaded = false;

            // CoD2x IWD files: the client decides alone, on every server - the server does not check them (see
            // iwd_cod2xIwds). Only main/iw_CoD2x_NN.iwd written by this version, a file with such a name in another
            // folder is handled as a file of a mod by the rules below.
            if (I_strnicmp(result[i], IWD_COD2X_PREFIX, strlen(IWD_COD2X_PREFIX)) == 0) {
                int index = iwd_cod2xIwdIndex(result[i]);
                char path[MAX_OSPATH * 2];
                char cod2xPath[MAX_OSPATH * 2];
                snprintf(path, sizeof(path), "%s\\%s", directory, result[i]);
                if (index >= 0 && iwd_getIwdFilePathInMain(iwd_cod2xIwds[index].name, cod2xPath, sizeof(cod2xPath)) &&
                    FS_FilenameCompare(path, cod2xPath) == 0 && iwd_cod2xIwdIsLoaded(index)) {
                    allowFileToBeLoaded = true;
                    snprintf(reason, sizeof(reason), "CoD2x file");
                }
            }
            // Is file "iw_00" - "iw_15" or starts with "localized_"
            else if (FS_iwIwd(iwIwdName, "")) {
                allowFileToBeLoaded = true;
                snprintf(reason, sizeof(reason), "original IW / localized file");
            }


            // When connecting to server or replaying demo
            if (allowFileToBeLoaded == false && COD2X_WIN32 && isListenServer == false && clientState >= CLIENT_STATE_CONNECTING) {

                // When playing demo, load all IWD files in movie folder
                // This allows to load mod IWD files when playing demo
                if (demo_isPlaying && stricmp(folder, "movie") == 0) {
                    allowFileToBeLoaded = true;
                    snprintf(reason, sizeof(reason), "demo movie folder");
                }
                // For other non-movie folders or when conecting to server, load only IWD files referenced by the server
                else {
                    const char* systeminfo = CL_GetConfigString(CS_SYSTEMINFO);
                    const char* sv_iwdNames = Info_ValueForKey(systeminfo, "sv_iwdNames"); // "zpam_maps_v4 zpam334 iw_16 iw_15 iw_14 iw_13 iw_12 iw_11 iw_10 iw_09 iw_08 iw_07 iw_06 iw_05 iw_04 iw_03 iw_02 iw_01".

                    std::vector<std::string> required = iwd_splitNames(sv_iwdNames);

                    int count = (int)required.size();
                    if (count > 0) {
                        // Check if this iwd is in the list
                        for (int j = 0; j < count; j++) {
                            const char* demoIwdName = required[j].c_str(); // "zpam334"
                            // If demo iwd name starts with currently processed iwd file
                            // demoIwdName might be "zpam_maps_v4"
                            // result[i] might be "zpam_maps_v4.iwd" or "zpam_maps_v4.8bb28f35.iwd" (use both)
                            // The matched prefix must be followed by '.', otherwise a short/garbage
                            // token (e.g. "z") would wrongly match "zpam408.iwd" by prefix alone.
                            size_t demoIwdNameLen = strlen(demoIwdName);
                            if (demoIwdNameLen > 0
                                && I_strnicmp(demoIwdName, result[i], demoIwdNameLen) == 0
                                && result[i][demoIwdNameLen] == '.') {
                                allowFileToBeLoaded = true;
                                snprintf(reason, sizeof(reason), "required by server/demo: %s", demoIwdName);
                                break;
                            }
                        }
                    }
                }
            }

            // Listen server
            if (allowFileToBeLoaded == false && isListenServer) {
                
                // Helper lambda to check if zpam/zpam_maps_v IWD is latest, allowing suffix after version
                auto isLatestZpamIwd = [&](const char* prefix) -> bool {
                    int prefixLen = (int)strlen(prefix);
                    if (strnicmp(result[i], prefix, prefixLen) != 0) return false;
                    // Find version number after prefix
                    const char* verStart = result[i] + prefixLen;
                    // Check if first char is digit
                    if (!isdigit((unsigned char)verStart[0])) return false;
                    int currentVersion = atoi(verStart);
                    for (int j = 0; j < *numFiles; j++) {
                        if (j == i) continue;
                        if (strnicmp(result[j], prefix, prefixLen) == 0) {
                            const char* otherVerStart = result[j] + prefixLen;
                            int otherVersion = atoi(otherVerStart);
                            // If otherVersion > currentVersion, it's newer
                            if (otherVersion > currentVersion) {
                                return false;
                            }
                        }
                    }
                    return true;
                };

                // Allow latest "zpam[...].iwd" file
                if (isLatestZpamIwd("zpam")) {
                    allowFileToBeLoaded = true;
                    snprintf(reason, sizeof(reason), "latest ZPAM IWD file");
                }

                // Allow latest "zpam_maps_vX[...].iwd" file
                if (isLatestZpamIwd("zpam_maps_v")) {
                    allowFileToBeLoaded = true;
                    snprintf(reason, sizeof(reason), "latest ZPAM_MAPS IWD file");
                }

            }

            // Runned with fs_game, but not connecting to server yet, allow loading IWD files for that folder
            if (allowFileToBeLoaded == false && isFsGameFolder) {
                allowFileToBeLoaded = true;
                snprintf(reason, sizeof(reason), "fs_game folder");
            }


            if (allowFileToBeLoaded) {
                // Swap the entries in the list
                // We could remove the item from the list, but the string is allocated by the original function and we cannot free it in this dll, because its using different memory manager
                if (writeIndex != i) {
                    char* temp = result[writeIndex];
                    result[writeIndex] = result[i];
                    result[i] = temp;
                }
                writeIndex++;
                iwd_processedLog("  ^2[LOADED]^7 %s\\%s ^9(%s)^7\n", directory, currentFile, reason);
            } else {
                iwd_processedLog("  ^1[IGNORE]^7 %s\\%s ^9(%s)^7\n", directory, currentFile, reason);
            }
        }
        *numFiles = writeIndex;
    }


    return result;
}


void CL_InitDownloads() {
    // Since we are filtering loaded IWD files for demo, game then thought some required IWD files were missing
    // Fix that by calling CL_DownloadsComplete directly
    if (demo_isPlaying) {
        // Call CL_DownloadsComplete
        ASM_CALL(RETURN_VOID, 0x0040dc20);
        return;
    }

    // Call the original CL_InitDownloads function
    ASM_CALL(RETURN_VOID, 0x0040df10);
}



// Called on /disconnect
int CL_Disconnect_CMD_disconnect() {
    int cs = clientState;

    int ret;
    ASM_CALL(RETURN(ret), 0x0040cd10);

    // If player was connected to server, reset fs_game to main and restart FS
    if (cs >= CLIENT_STATE_CONNECTED)
    {
        Dvar_SetString(Dvar_GetDvarByName("fs_game"), "");
        FS_Restart(0);
        ASM_CALL(RETURN_VOID, 0x00415a00); // CL_ShutdownUI
    }

    return ret;
}

/**
 * Internal function to build OS path from base, game and qpath
 * base: "D:\CoD2x\bin\windows"
 * game: "main" / "modFolderName"
 * qpath: "players/default/config_mp.cfg" / "hunkusage.dat" / "iw_00.iwd"
 * ospath: output buffer
 */
void FS_BuildOSPath_Internal(const char* base, const char* game, char* qpath, char* ospath, int32_t thread, int read_write) {
    //Com_Printf("FS_BuildOSPath_Internal: R/W=%c, base='%s', game='%s', qpath='%s'\n", read_write ? 'W' : 'R', base, game, qpath);

    bool isConfig = com_playerProfile && stricmp(qpath, va("players/%s/config_mp.cfg", com_playerProfile->value.string)) == 0;
    
    // Always use "main" folder for config_mp.cfg
    if (isConfig) {
        //Com_Printf("FS_BuildOSPath_Internal: Changed game from '%s' to 'main'\n", game);
        game = "main"; // always use main for config_mp.cfg

        // Print debug write message
        if (read_write == 1) {
            Com_DPrintf("Writing to '%s/%s'\n", game, qpath);
        }
    }

    // Use only .iwd files from movie folder
    else if (stricmp(game, "movie") == 0) {
        const char* dot = strrchr(qpath, '.');
        if (!dot || FS_FilenameCompare(dot, ".iwd") != 0) {
            //Com_Printf("FS_BuildOSPath_Internal: Changed game from 'movie' to 'main' for demo\n");
            game = "main"; // use main for non-iwd files when playing demo
        }
    }

    ASM_CALL(RETURN_VOID, 0x00421c30, 4, EAX(base), PUSH(game), PUSH(qpath), PUSH(ospath), PUSH(thread));

    //Com_Printf("FS_BuildOSPath_Internal: Result: '%s'\n", ospath);

    return;
}

// Called in FS_FOpenFileWrite
void FS_BuildOSPath_Internal_FS_Write(const char* game, char* qpath, char* ospath, int32_t thread) {
    const char* base;  ASM( movr, base,  "eax" );
    return FS_BuildOSPath_Internal(base, game, qpath, ospath, thread, 1);
}

// Called in FS_FOpenFileRead
void FS_BuildOSPath_Internal_FS_Read(const char* game, char* qpath, char* ospath, int32_t thread) {
    const char* base;  ASM( movr, base,  "eax" );
    return FS_BuildOSPath_Internal(base, game, qpath, ospath, thread, 0);
}



bool com_writeConfigLastValue = false;

void Com_WriteConfigToFile() {
    char* filename; ASM( movr, filename, "eax" );

    // Use flag to disable writing into config after we write the cvar change itself
    if (com_writeConfig && !com_writeConfig->value.boolean) {
        if (com_writeConfigLastValue == false)
            return;
        com_writeConfigLastValue = false;
    } else {
        com_writeConfigLastValue = true;
    }

    ASM_CALL(RETURN_VOID, 0x00434a90, 0, EAX(filename));
}





// This function is called in FS_Startup after registering the original paths, we add new one from movie
void FS_AddCommands() {

    // Add "movie" folder to search path for IWD files
    if (demo_isPlaying) {
        const char* path = Dvar_GetString("fs_basepath");
        const char* dir = "movie";
        ASM_CALL(RETURN_VOID, 0x00424f20, 0, EBX(path), EDI(dir)); // FS_AddGameDirectory(const char *path, const char *dir)
    }

    // Original function
    ASM_CALL(RETURN_VOID, 0x0043bd30);
}



// Called by the map / devmap command before it checks the map (cmd_map in server.cpp).
// Without a running server the client has loaded only the original and CoD2x IWD files (see Sys_ListFiles). When
// the command starts the server of this game (listen server), the files of the listen server (newest zPAM and
// zPAM maps) are loaded first, so the map, the gametype (checked in SV_SpawnServer before its FS_Restart) and the
// scripts are found already for the first map: +set g_gametype strat +devmap mp_carentan_fix
// Only from the menu: connected to another server or playing a demo, a map that is not found would leave the
// client there with different files.
void iwd_beforeMapCommand() {
    if (dedicated->value.integer != 0 || sv_running->value.boolean || clientState != CLIENT_STATE_DISCONNECTED || demo_isPlaying)
        return;

    iwd_listenServerStarting = true;
    FS_Restart(0);
}

void iwd_afterMapCommand() {
    iwd_listenServerStarting = false;
}

// 0043c550    void FS_PureServerSetLoadedIwds(char* iwdSums @ ecx, char* iwdNames)
inline void FS_PureServerSetLoadedIwds(const char* iwdSums, const char* iwdNames) {
    ASM_CALL(RETURN_VOID, 0x0043c550, 1, ECX(iwdSums), PUSH(iwdNames));
}

// 00425920    FS_Restart(int checksumFeed) - called in SV_SpawnServer
void SV_SpawnServer_FS_Restart(int checksumFeed) {
    // CoD2x: listen server - the host client still has the pure IWD list of the previous map from its
    // systeminfo. FS_Restart would load only those IWD files and loose files from folders (main/*.gsc of a mod
    // in development) could not be opened, so every map change while the host was
    // connected ended with "Could not find script". Cleared like on disconnect, the host gets the list of the
    // new map again when it connects.
    if (dedicated->value.integer == 0)
        FS_PureServerSetLoadedIwds("", "");
    // CoD2x: End

    FS_Restart(checksumFeed);
}

#endif // COD2X_WIN32


#if COD2X_LINUX

// Called in FS_AddIwdFilesForGameDirectory when the game lists iwd files of a directory
// 080d6198    char** Sys_ListFiles(char* directory, char* extension, char* filter, int32_t* numFiles, int32_t wantsubs)
char** Sys_ListFiles_Linux(char* directory, char* extension, char* filter, int32_t* numFiles, int32_t wantsubs) {
    // Call the original function
    char** result;
    ASM_CALL(RETURN(result), 0x080d6198, 5, PUSH(directory), PUSH(extension), PUSH(filter), PUSH(numFiles), PUSH(wantsubs));

    // Load all IWD files, only the zPAM version is selected
    if (*numFiles > 0) {
        *numFiles = zpam_filterIwds(directory, result, *numFiles);
    }

    return result;
}

#endif // COD2X_LINUX



bool iwd_firstTime = true;

// Is called everytime FS system is restarted (every map change)
void FS_RegisterDvars() {
    ASM_CALL(RETURN_VOID, ADDR(0x00425110, 0x080a2c3c));

    #if COD2X_WIN32
        // Move the processed-file log of the finished FS session into 'previous' and
        // start a fresh log for the new session (see fs_processedList command).
        iwd_processedList_Rotate();
    #endif

    if (iwd_firstTime) {
        iwd_firstTime = false;

        // We moved loading cvars like dedicated, com_, etc here to be able to detect if its server or not
        // Com_RegisterDvars()
        ASM_CALL(RETURN_VOID, ADDR(0x00434040, 0x08061d90));

        #if COD2X_LINUX
            // The server has no CoD2x IWD files, delete the files of older versions
            iwd_cleanupCoD2xIwdFiles();
        #endif
    }

    #if COD2X_WIN32
        // CoD2x IWD files of the client, before the file system loads the IWD files. Every time and not only once: the
        // files are not checked by the server, so a file changed while the game runs is replaced before it is loaded
        // again. Not a dedicated server - it does not need them and can share the folder with a running client.
        if (Dvar_GetInt("dedicated") == 0) {
            // Cleanup old CoD2x IWD files that are no longer needed
            iwd_cleanupCoD2xIwdFiles();

            // Extract embedded iw_CoD2x_NN.iwd files into main folder
            for (int i = 0; i < NUM_IW_COD2X_IWDS; i++)
                iwd_extractIwdFileToMain(iwd_cod2xIwds[i].name, iwd_cod2xIwds[i].start, iwd_cod2xIwds[i].end);
        }
    #endif
}

/** Called every frame on frame start. */
void iwd_frame() {
    zpam_frame();

    #if COD2X_WIN32
        // Also when the map command ended with Com_Error and iwd_afterMapCommand was not called
        iwd_listenServerStarting = false;

        static int iwd_clientStateLast = -1;

        // Player disconnects (from the server, demo, etc)
        if (clientState != iwd_clientStateLast && clientState == CLIENT_STATE_DISCONNECTED) {

            // Fix crash when ui_joinGametype points to gametype that does not exists because of mod change
            if (Dvar_GetInt("ui_joinGametype") != 0)
                Dvar_SetInt(Dvar_GetDvarByName("ui_joinGametype"), 0);
        }

        iwd_clientStateLast = clientState;
    #endif
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void iwd_init() {
    com_writeConfig = Dvar_RegisterBool("com_writeConfig", true, DVAR_ARCHIVE);

    zpam_init();

    #if COD2X_WIN32
        // Prints the log of files processed by Sys_ListFiles (which were loaded/ignored and why),
        // for both the current and the previous FS session.
        Cmd_AddCommand("fs_processedList", iwd_processedList_Cmd);
    #endif
}


/** Called before the entry point is called. Used to patch the memory. */
void iwd_patch() {
    // Nop out the call to Com_RegisterDvars
    // Its called in FS_RegisterDvars so we can detect if its server or not
    patch_nop(ADDR(0x0043455d, 0x0806212e), 5); 

    patch_call(ADDR(0x00425284, 0x080a2dfc), (unsigned int)&FS_RegisterDvars);

    patch_call(ADDR(0x0043bb47, 0x080654fa), (unsigned int)&WL(FS_iwIwd_Win32, FS_iwIwd_Linux));  
    patch_call(ADDR(0x00455455, 0x0808ff2c), (unsigned int)&WL(FS_iwIwd_Win32, FS_iwIwd_Linux)); // 
    patch_call(ADDR(0x0045ab96, 0x08094fce), (unsigned int)&WL(FS_iwIwd_Win32, FS_iwIwd_Linux)); // SVC_Status
    patch_call(ADDR(0x0045b2e5, 0x08095822), (unsigned int)&WL(FS_iwIwd_Win32, FS_iwIwd_Linux)); // SVC_Info

    #if COD2X_WIN32
    patch_call(0x00422962, (unsigned int)FS_IwdIsPure_Win32); // in FS_FOpenFileRead
    patch_call(0x00423bc2, (unsigned int)FS_IwdIsPure_Win32); // in the file list (0x00423a70)
    patch_call(0x0040d689, (unsigned int)FS_ReferencedIwdPureChecksums); // in CL_SendPureChecksums
    patch_call(0x00424869, (unsigned int)Sys_ListFiles);
    patch_call(0x00413e4e, (unsigned int)CL_InitDownloads);
    patch_call(0x0040d5fb, (unsigned int)CL_Disconnect_CMD_disconnect);
    patch_call(0x004220fc, (unsigned int)FS_BuildOSPath_Internal_FS_Write); // FS_BuildOSPath_Internal in FS_FOpenFileWrite
    patch_call(0x00422283, (unsigned int)FS_BuildOSPath_Internal_FS_Write); // FS_BuildOSPath_Internal in FS_FOpenFileAppend
    patch_call(0x00422a2a, (unsigned int)FS_BuildOSPath_Internal_FS_Read); // FS_BuildOSPath_Internal in FS_FOpenFileRead
    patch_call(0x00422b2e, (unsigned int)FS_BuildOSPath_Internal_FS_Read); // FS_BuildOSPath_Internal in FS_FOpenFileRead
    patch_call(0x004229db, (unsigned int)FS_BuildOSPath_Internal_FS_Read); // FS_BuildOSPath_Internal in FS_FOpenFileRead
    patch_call(0x004227ec, (unsigned int)FS_BuildOSPath_Internal_FS_Read); // FS_BuildOSPath_Internal in FS_FOpenFileRead
    patch_call(0x0042572f, (unsigned int)FS_AddCommands); // in FS_Startup
    patch_call(0x00458cd3, (unsigned int)SV_SpawnServer_FS_Restart); // FS_Restart in SV_SpawnServer

    patch_call(0x00434b6a, (unsigned int)Com_WriteConfigToFile); // in Com_WriteConfigOnChange
    #endif

    #if COD2X_LINUX
    patch_call(0x080a2487, (unsigned int)Sys_ListFiles_Linux); // in FS_AddIwdFilesForGameDirectory
    #endif
}