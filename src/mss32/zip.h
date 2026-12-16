#ifndef ZIP_H
#define ZIP_H

#include <stdint.h>
#include <string>
#include <vector>

// Entry of the directory of a zip file (IWD)
struct zipEntry_t {
    std::string name;           // as in the directory (may differ from the name of the local header the game reads)
    uint32_t crc32;
    uint32_t size;              // uncompressed
    uint32_t compressedSize;
    uint16_t method;            // 0 stored, 8 deflate
    uint32_t localHeaderOffset;
};

// Records of a zip file
#define ZIP_LOCAL_HEADER_SIGNATURE 0x04034b50
#define ZIP_LOCAL_HEADER_SIZE 30
#define ZIP_DIRECTORY_SIGNATURE 0x02014b50
#define ZIP_DIRECTORY_ENTRY_SIZE 46
#define ZIP_END_SIGNATURE 0x06054b50
#define ZIP_END_SIZE 22

// Little-endian numbers of a zip file
inline uint16_t zip_u16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t zip_u32(const uint8_t* p) { return (uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24)); }

// Reads the directory of a zip file (only the directory, no file is unpacked)
bool zip_readDirectory(const char* filePath, std::vector<zipEntry_t>& entries);

#endif
