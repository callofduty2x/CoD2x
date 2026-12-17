#ifndef COD2_FILE_H
#define COD2_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "shared.h"
#include "assembly.h"

#define MAX_QPATH           64      // max length of a quake game pathname
#define MAX_OSPATH          256     // max length of a filesystem pathname

#define fs_homePath (*((dvar_t**)( ADDR(0x00b1e7e0, 0x0849fd44) )))
#define fs_gamedir ((char*)(ADDR(0x00b1a4a8, 0x08141080)))

// Read file in path
inline int FS_ReadFile(const char* path, void** buffer) {
    int ret;
    ASM_CALL(RETURN(ret), ADDR(0x00423240, 0x080a0a9c), 2, PUSH(path), PUSH(buffer));
    return ret;
}

// Write file in location fs_homepath + fs_game + filename
inline bool FS_WriteFile(const char* filename, const char* buffer, size_t size) {
    int ret;
    ASM_CALL(RETURN(ret), ADDR(0x00423340, 0x080a0ba8), 3, PUSH(filename), PUSH(buffer), PUSH(size));
    return ret;
}

// Delete file in location fs_homepath + fs_game + filename
inline bool FS_Delete(const char *filename)
{
    int ret;
	ASM_CALL(RETURN(ret), ADDR(0x00422e00, 0x080a03dc), WL(0, 1), WL(EAX, PUSH)(filename));
    return ret;
}

inline int FS_FileExists(const char *filename)
{
    int ret;
    ASM_CALL(RETURN(ret), ADDR(0x00421ea0, 0x080a0352), 1, PUSH(filename));
    return ret;
}

inline bool FS_FreeFile(void* buffer) {
    int ret;
    ASM_CALL(RETURN(ret), ADDR(0x004232f0, 0x0809ece0), 1, PUSH(buffer));
    return ret;
}

inline int FS_FilenameCompare(const char *s1, const char *s2)
{
    int ret;
	ASM_CALL(RETURN(ret), ADDR(0x00422300, 0x0809f32c), WL(0, 2), WL(EDX, PUSH)(s1), WL(EAX, PUSH)(s2));
    return ret;
}

inline void FS_Restart(int checksumFeed) {
    ASM_CALL(RETURN_VOID, ADDR(0x00425920, 0x080a337a), 1, PUSH(checksumFeed));
}

#if COD2X_WIN32
// File of an IWD (FS_LoadZipFile, one per entry of the zip directory, in its order)
struct fileInIwd_t {
    uint32_t pos;           // offset of the entry in the zip directory
    char* name;             // path, lowercase
    fileInIwd_t* next;      // next file of the hash chain
};

// IWD loaded by FS_LoadZipFile
struct iwd_t {
    char iwdFilename[256];  // OS path
    char iwdBasename[256];  // file name without ".iwd"
    char iwdGamename[256];  // "main", mod folder
    void* handle;           // unzFile
    int32_t checksum;
    int32_t pure_checksum;
    int32_t numfiles;
    int32_t referenced;     // a file was read from the IWD (not .menu, .str, .cfg, ...), its checksum is sent to a pure server
    int32_t hashSize;
    fileInIwd_t** hashTable;
    fileInIwd_t* buildBuffer; // numfiles entries
};
static_assert(offsetof(iwd_t, handle) == 0x300, "iwd_t");
static_assert(offsetof(iwd_t, numfiles) == 0x30c, "iwd_t");
static_assert(offsetof(iwd_t, buildBuffer) == 0x31c, "iwd_t");

// Folder of the search path (FS_AddGameDirectoryInternal)
struct directory_t {
    char path[256];         // base path
    char gamedir[256];      // "main", mod folder, "main/<language>" of a localized folder
};

// Search path of the file system - an IWD or a folder, the first one with the file wins.
// Localized assets ("localized_<language>_*.iwd", folder "main/<language>") are used only for their language
// (FS_UseSearchPath, inlined in the Windows build: !fs_ignoreLocalized && (!localized || language == loc_language)).
struct searchpath_t {
    searchpath_t* next;
    iwd_t* iwd;             // NULL for a folder
    directory_t* dir;       // NULL for an IWD
    int32_t localized;      // localized assets
    int32_t language;       // language of the localized assets
};
#define fs_searchpaths                  (*((searchpath_t**)0x019a1b6c))
// Number of the buffers of FS_ReadFile that are not freed yet (FS_ReadFile +1, FS_FreeFile -1)
#define fs_loadStack                    (*((int32_t*)0x00b1b6d4))

// Opens the file for reading, the first one of the search path wins. file NULL: only looks for it, returns 1 if it
// exists and -1 if not. Else returns its size (-1 = not found, file 0). uniqueFILE 1 = own handle of an IWD.
// 00422700    int32_t FS_FOpenFileRead(char* qpath, int32_t* file @ ebx, int32_t uniqueFILE, int32_t thread)
inline int FS_FOpenFileRead(const char* qpath, int32_t* file, int32_t uniqueFILE, int32_t thread) {
    int ret;
    ASM_CALL(RETURN(ret), 0x00422700, 3, PUSH(qpath), EBX(file), PUSH(uniqueFILE), PUSH(thread));
    return ret;
}

// Allocates temporary memory, the buffer of FS_ReadFile (freed by FS_FreeFile). While the hunk is in use the memory is
// a stack: the buffers must be freed in the reverse order they were allocated. Too much temporary memory ends with
// an error (ERR_DROP).
// 0042cd60    void* Hunk_AllocateTempMemory(int32_t size)
inline void* Hunk_AllocateTempMemory(int32_t size) {
    void* ret;
    ASM_CALL(RETURN(ret), 0x0042cd60, 1, PUSH(size));
    return ret;
}

// Creates all the folders of the path, the last part is the file name and is not created.
// Returns non-zero if the path is invalid (contains ".." or "::").
// 00421d50    int32_t FS_CreatePath(char* ospath @ edi)
inline int FS_CreatePath(char* ospath) {
    int ret;
    ASM_CALL(RETURN(ret), 0x00421d50, 0, EDI(ospath));
    return ret;
}

// Copies the file with full paths, a failed read or write ends with a fatal error.
// 00421dc0    int32_t* FS_CopyFile(char* fromOSPath @ eax, char* toOSPath @ ecx)
inline void FS_CopyFile(const char* fromOSPath, const char* toOSPath) {
    ASM_CALL(RETURN_VOID, 0x00421dc0, 0, EAX(fromOSPath), ECX(toOSPath));
}
#endif

// 00421d30    int32_t FS_BuildOSPath(char* ospath @ eax, char* qpath @ ecx, void* game @ edx, char* base)
inline void FS_BuildOSPath(char* ospath, const char* qpath, void* game, const char* base) {
    WL(
        ASM_CALL(RETURN_VOID, 0x00421d30, 1, EAX(ospath), ECX(qpath), EDX(game), PUSH(base)),
        ASM_CALL(RETURN_VOID, 0x0809eab0, 4, PUSH(ospath), PUSH(qpath), PUSH(game), PUSH(base))
    );
}

#endif