/*
 * Zip directory of an IWD - read without unpacking anything (the locked localized IWDs, the sharing of language files).
 */

#include "zip.h"

#include <stdio.h>

// Offset of the end of central directory record in tail, -1 if there is none
static long zip_findEnd(const std::vector<uint8_t>& tail)
{
    for (long i = (long)tail.size() - ZIP_END_SIZE; i >= 0; i--) {
        if (zip_u32(&tail[i]) == ZIP_END_SIGNATURE)
            return i;
    }
    return -1;
}

bool zip_readDirectory(const char* filePath, std::vector<zipEntry_t>& entries)
{
    FILE* f = fopen(filePath, "rb");
    if (!f)
        return false;

    bool ok = false;
    do {
        // End of central directory: the last 22 bytes (an IWD has no comment), else searched in the last 22 bytes + a
        // comment of max 64 KB
        if (fseek(f, 0, SEEK_END) != 0) break;
        long fileSize = ftell(f);
        if (fileSize < ZIP_END_SIZE) break;
        std::vector<uint8_t> tail;
        long end = -1;
        for (long tailSize : { (long)ZIP_END_SIZE, fileSize < ZIP_END_SIZE + 0xFFFF ? fileSize : ZIP_END_SIZE + 0xFFFFL }) {
            tail.resize(tailSize);
            if (fseek(f, fileSize - tailSize, SEEK_SET) != 0 || fread(tail.data(), 1, tailSize, f) != (size_t)tailSize) break;
            end = zip_findEnd(tail);
            if (end >= 0) break;
        }
        if (end < 0) break;

        uint32_t count = zip_u16(&tail[end + 10]);
        uint32_t dirSize = zip_u32(&tail[end + 12]);
        uint32_t dirOffset = zip_u32(&tail[end + 16]);
        if (dirSize > 16 * 1024 * 1024 || (uint64_t)dirOffset + dirSize > (uint64_t)fileSize) break;

        std::vector<uint8_t> dir(dirSize);
        if (fseek(f, dirOffset, SEEK_SET) != 0 || fread(dir.data(), 1, dirSize, f) != dirSize) break;

        size_t pos = 0;
        for (uint32_t n = 0; n < count && pos + ZIP_DIRECTORY_ENTRY_SIZE <= dir.size(); n++) {
            const uint8_t* e = &dir[pos];
            if (zip_u32(e) != ZIP_DIRECTORY_SIGNATURE) break;
            uint32_t nameLen = zip_u16(e + 28);
            if (pos + ZIP_DIRECTORY_ENTRY_SIZE + nameLen > dir.size()) break;
            zipEntry_t entry;
            entry.name.assign((const char*)e + ZIP_DIRECTORY_ENTRY_SIZE, nameLen);
            entry.method = zip_u16(e + 10);
            entry.crc32 = zip_u32(e + 16);
            entry.compressedSize = zip_u32(e + 20);
            entry.size = zip_u32(e + 24);
            entry.localHeaderOffset = zip_u32(e + 42);
            entries.push_back(std::move(entry));
            pos += ZIP_DIRECTORY_ENTRY_SIZE + nameLen + zip_u16(e + 30) + zip_u16(e + 32);
        }
        ok = true;
    } while (0);

    fclose(f);
    return ok;
}
