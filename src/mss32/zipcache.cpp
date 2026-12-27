#include "zipcache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "shared.h"
#include "../shared/cod2_file.h"

/*
 * Faster loading of the IWD files on game start.
 *
 * FS_LoadZipFile walks the directory of the zip twice (count the names, then fill the file table). For every entry
 * unzlocal_GetCurrentFileInfoInternal seeks in the file - and it is called twice per entry (for the name, and again by
 * unzGoToNextFile). A seek of the C runtime of the game (0x0057bef2) throws away the read buffer, moves the file pointer
 * of Windows and makes the buffer small (512 bytes) - so every call is a SetFilePointer and a 512 byte ReadFile.
 * With the tens of thousands of entries of the game's IWDs it is about half a second of the game start.
 *
 * While FS_LoadZipFile runs, the directory (the end of the file, from its first entry) is read into memory once, and the
 * seeks and reads of unzlocal_GetCurrentFileInfoInternal are served from it. When FS_LoadZipFile ends, the file is put on
 * the position it would have without the cache.
 */

#define ZIPCACHE_CHUNK      0x40000     // the directory is read by 256 KB
#define ZIPCACHE_MAX        0x2000000   // 32 MB: a bigger "directory" (a broken zip pointing to its start) is not cached

static struct {
    DWORD thread;       // thread that runs FS_LoadZipFile, 0 = it does not run (the cache is not used)
    void* file;         // FILE* of the zip (C runtime of the game) whose directory is in the buffer, NULL = none
    uint8_t* buffer;
    int size;           // bytes in the buffer
    int base;           // offset of the buffer in the file
    int pos;            // position in the buffer the game thinks the file is on
} zipcache;


/** fread of the C runtime of the game (the original of the FS_FileRead hook). */
static int zipcache_fileRead(void* buffer, int size, int count, void* file)
{
    int ret;
    ASM_CALL(RETURN(ret), 0x0057bd53, 4, PUSH(buffer), PUSH(size), PUSH(count), PUSH(file));
    return ret;
}

/** fseek of the C runtime of the game (the original of the FS_FileSeek hook). */
static int zipcache_fileSeek(void* file, int offset, int origin)
{
    int ret;
    ASM_CALL(RETURN(ret), 0x0057bf81, 3, PUSH(file), PUSH(offset), PUSH(origin));
    return ret;
}

/** Stops using the cache: frees the directory and puts the file on the position the game thinks it is on. */
static void zipcache_end()
{
    if (zipcache.file) {
        zipcache_fileSeek(zipcache.file, zipcache.base + zipcache.pos, SEEK_SET);
    }
    free(zipcache.buffer);
    zipcache.thread = 0;
    zipcache.file = NULL;
    zipcache.buffer = NULL;
    zipcache.size = 0;
}

/** Reads the file from the offset to its end into the buffer. False when it can not be read, the cache is not used then. */
static bool zipcache_load(void* file, int offset)
{
    if (zipcache_fileSeek(file, offset, SEEK_SET) != 0) {
        return false;
    }

    uint8_t* buffer = NULL;
    int size = 0;
    for (;;) {
        uint8_t* bigger = (uint8_t*)realloc(buffer, size + ZIPCACHE_CHUNK);
        if (!bigger) {
            free(buffer);
            return false;
        }
        buffer = bigger;

        int read = zipcache_fileRead(buffer + size, 1, ZIPCACHE_CHUNK, file);
        if (read > 0) {
            size += read;
        }
        if (read < ZIPCACHE_CHUNK) {
            break;
        }
        if (size >= ZIPCACHE_MAX) {
            free(buffer);
            return false;
        }
    }

    zipcache.file = file;
    zipcache.buffer = buffer;
    zipcache.size = size;
    zipcache.base = offset;
    zipcache.pos = 0;
    return true;
}

/**
 * Seek of unzlocal_GetCurrentFileInfoInternal: the first seek of FS_LoadZipFile (to the first entry of the directory)
 * reads the directory into memory, the next ones only move in it. False when the seek has to be done in the file.
 * Files opened by another thread at the same time are not touched.
 */
static bool zipcache_seek(void* file, int offset, int origin)
{
    if (zipcache.thread != GetCurrentThreadId()) {
        return false;
    }

    // First seek in the zip
    if (!zipcache.file) {
        if (origin != SEEK_SET) {
            return false;
        }
        if (!zipcache_load(file, offset)) {
            zipcache_end();
            return false;
        }
        return true;
    }

    if (zipcache.file != file) {
        return false;
    }

    if (origin == SEEK_SET || origin == SEEK_CUR) {
        // 64 bits: the offsets come from the zip, a broken one must not overflow
        int64_t pos = origin == SEEK_SET ? (int64_t)offset - zipcache.base : (int64_t)zipcache.pos + offset;
        if (pos >= 0 && pos <= zipcache.size) {
            zipcache.pos = (int)pos;
            return true;
        }
    }

    // Outside of the directory (never by FS_LoadZipFile): the rest of the zip is read from the file
    zipcache_end();
    return false;
}

/** Read of unzlocal_GetCurrentFileInfoInternal from the directory in memory. False when it has to be read from the file. */
static bool zipcache_read(void* buffer, int size, int count, void* file, int* countRead)
{
    if (zipcache.thread != GetCurrentThreadId() || zipcache.file != file || size <= 0 || count <= 0) {
        return false;
    }

    // End of the file, like fread: the rest of the bytes is copied and the position is at the end, but only whole
    // items are counted
    int64_t bytes = (int64_t)size * count;
    int available = zipcache.size - zipcache.pos;
    if (bytes > available) {
        bytes = available;
        count = available / size;
    }
    memcpy(buffer, zipcache.buffer + zipcache.pos, (size_t)bytes);
    zipcache.pos += (int)bytes;
    *countRead = count;
    return true;
}


// 0057bf81    int32_t FS_FileSeek(int32_t* file, int32_t offset, enum SET_FILE_POINTER_MOVE_METHOD whence)
// (fseek of the C runtime, hooked in unzlocal_GetCurrentFileInfoInternal)
static int FS_FileSeek(void* file, int offset, int whence)
{
    // CoD2x: the directory of the zip is in memory while FS_LoadZipFile runs
    if (zipcache_seek(file, offset, whence)) {
        return 0;
    }
    // CoD2x: End

    // Call the original function
    return zipcache_fileSeek(file, offset, whence);
}

// 0057bd53    uint32_t FS_FileRead(char* buffer, int32_t size, uint32_t count, int32_t* file)
// (fread of the C runtime, hooked in unzlocal_GetCurrentFileInfoInternal)
static int FS_FileRead(void* buffer, int size, int count, void* file)
{
    // CoD2x: the directory of the zip is in memory while FS_LoadZipFile runs
    int countRead;
    if (zipcache_read(buffer, size, count, file, &countRead)) {
        return countRead;
    }
    // CoD2x: End

    // Call the original function
    return zipcache_fileRead(buffer, size, count, file);
}

// 004234e0    void* FS_LoadZipFile(char* zipfile, char* basename)
static iwd_t* FS_LoadZipFile(const char* zipfile, const char* basename)
{
    // CoD2x: the directory of the zip is read from memory
    zipcache.thread = GetCurrentThreadId();
    // CoD2x: End

    // Call the original function
    iwd_t* iwd;
    ASM_CALL(RETURN(iwd), 0x004234e0, 2, PUSH(zipfile), PUSH(basename));

    // CoD2x: the file continues as without the cache
    zipcache_end();
    // CoD2x: End

    return iwd;
}


/** Called before the entry point is executed. Used to patch memory. */
void zipcache_patch()
{
    patch_call(0x00424b48, (unsigned int)FS_LoadZipFile);   // in FS_AddIwdFilesForGameDirectory

    // fseek / fread of the C runtime in unzlocal_GetCurrentFileInfoInternal (0x004aa440)
    static const unsigned int seeks[] = { 0x004aa46a, 0x004aa6f3, 0x004aa774 };
    static const unsigned int reads[] = {
        0x004aa48c, 0x004aa4b6, 0x004aa4d0, 0x004aa4ea, 0x004aa504, 0x004aa521, 0x004aa585, 0x004aa59e, 0x004aa5b7, 0x004aa5d3,
        0x004aa5ed, 0x004aa607, 0x004aa624, 0x004aa641, 0x004aa65b, 0x004aa674, 0x004aa6b1, 0x004aa725, 0x004aa7a5,
    };
    for (unsigned int address : seeks) {
        patch_call(address, (unsigned int)FS_FileSeek);
    }
    for (unsigned int address : reads) {
        patch_call(address, (unsigned int)FS_FileRead);
    }
}
