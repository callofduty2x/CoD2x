/*
 * Sharing of language files - collects the language files of the installs of the players, so CoD2x can add the
 * languages it does not have yet (texts and fonts of the localized versions).
 *
 * Once per game start, on a background thread:
 *   1. Scan: the localized IWDs in main (localized_*.iwd, not the CoD2x one) are read - only their zip directory, no
 *      file is unpacked. The language files of each IWD are listed with the CRC32 and size the zip has for them:
 *        localizedstrings/<name>.str, fonts/<path>, materials/fonts/<name>, images/gamefonts<name>.iwi
 *   2. Manifest: the list (IWD names, file paths, CRC32, sizes - no content) with the game language and the language of
 *      Windows is sent to the master server (a translation in the english IWDs, like the czech 1.0 version, is told
 *      apart by its files and the language of Windows). A manifest that was already delivered (its CRC32 in the
 *      registry, COD2X_LANGUAGE_FILES) is not sent again.
 *   3. The master server answers with the files it does not have yet ("<crc32>-<size>").
 *   4. Upload: only those files are sent, in one zip - its entries are copied from the IWDs as they are (compressed),
 *      named "<iwd name>/<path>".
 *
 * Cvar cl_shareLanguageFiles 0 turns it off (archived, on by default). Nothing else from the install is sent.
 */

#include "language_internal.h"

// http_client.h pulls in mongoose -> winsock2.h, which must be included before windows.h.
#include "../shared/http_client.h"

#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <thread>
#include <vector>

#include "shared.h"
#include "main.h"
#include "version.h"
#include "logger.h"
#include "system.h"
#include "registry.h"
#include "zip.h"
#include "../shared/error.h"
#include "../shared/json.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_shared.h"
#include "../shared/cod2_client.h"
#include "../shared/iwd.h"

#define LANGUAGE_SHARE_URL          "https://master.cod2x.me/api/telemetry/language-files"
//#define LANGUAGE_SHARE_URL        "http://localhost:8080/api/telemetry/language-files"
#define LANGUAGE_SHARE_TEST         0       // 1 = also in debug builds

#define LANGUAGE_SHARE_REG_VALUE    "COD2X_LANGUAGE_FILES"                 // CRC32 of the last delivered manifest
#define LANGUAGE_SHARE_MAX_FILE     (4 * 1024 * 1024)   // bigger files are not listed (gamefonts.iwi has 700 KB)
#define LANGUAGE_SHARE_MAX_UPLOAD   (8 * 1024 * 1024)   // max size of one upload, more files go into more uploads

static dvar_t* cl_shareLanguageFiles = NULL;

static bool language_share_started = false;


// ======================================================================================================
// Zip directory of an IWD
// ======================================================================================================

// Language file of an IWD
struct languageShareFile_t {
    std::string iwd;            // IWD file name, "localized_polish_iw00.iwd"
    std::string path;           // path in the IWD as the game reads it (the name of the local header), "fonts/polish/bigFont"
    zipEntry_t entry;           // CRC32, sizes, method of the zip directory
    uint32_t dataOffset;        // compressed data, after the local header
    char key[24];               // "<crc32>-<size>"
};

static bool language_share_startsWith(const std::string& s, const char* prefix) {
    return I_strnicmp(s.c_str(), prefix, (int)strlen(prefix)) == 0;
}

static bool language_share_endsWith(const std::string& s, const char* suffix) {
    size_t len = strlen(suffix);
    return s.size() >= len && _stricmp(s.c_str() + s.size() - len, suffix) == 0;
}

// Language files: texts, fonts, font materials and font images
static bool language_share_isLanguageFile(const std::string& path) {
    return (language_share_startsWith(path, "localizedstrings/") && language_share_endsWith(path, ".str")) ||
           language_share_startsWith(path, "fonts/") ||
           language_share_startsWith(path, "materials/fonts/") ||
           (language_share_startsWith(path, "images/gamefonts") && language_share_endsWith(path, ".iwi"));
}

// Reads the language files of an IWD from its zip directory. The path is the name of the local header, like the
// game reads it - some IWDs have another name in the directory ("fonts^bigFont").
static void language_share_readIwd(const char* filePath, const char* iwdName, std::vector<languageShareFile_t>& files) {
    std::vector<zipEntry_t> entries;
    if (!zip_readDirectory(filePath, entries))
        return;

    FILE* f = NULL;
    for (const zipEntry_t& e : entries) {
        // Quick filter with the directory name (a broken name still starts with the folder name)
        if (!language_share_startsWith(e.name, "localizedstrings") && !language_share_startsWith(e.name, "fonts") &&
            !language_share_startsWith(e.name, "materials") && !language_share_startsWith(e.name, "images"))
            continue;
        // The compressed size too: it is the size of the buffer the file is read into (language_share_readCompressed)
        if (e.size == 0 || e.size > LANGUAGE_SHARE_MAX_FILE || e.compressedSize > LANGUAGE_SHARE_MAX_FILE || (e.method != 0 && e.method != 8))
            continue;

        // The name of the local header
        if (!f && !(f = fopen(filePath, "rb")))
            return;
        uint8_t local[ZIP_LOCAL_HEADER_SIZE];
        if (fseek(f, e.localHeaderOffset, SEEK_SET) != 0 || fread(local, 1, ZIP_LOCAL_HEADER_SIZE, f) != ZIP_LOCAL_HEADER_SIZE || zip_u32(local) != ZIP_LOCAL_HEADER_SIGNATURE)
            continue;
        uint16_t localNameLen = zip_u16(local + 26);
        std::string path(localNameLen, '\0');
        if (localNameLen == 0 || fread(&path[0], 1, localNameLen, f) != localNameLen)
            continue;
        std::replace(path.begin(), path.end(), '\\', '/');

        if (!language_share_isLanguageFile(path))
            continue;

        languageShareFile_t file;
        file.iwd = iwdName;
        file.path = path;
        file.entry = e;
        file.dataOffset = e.localHeaderOffset + ZIP_LOCAL_HEADER_SIZE + localNameLen + zip_u16(local + 28);
        snprintf(file.key, sizeof(file.key), "%08x-%u", e.crc32, e.size);
        files.push_back(file);
    }

    if (f)
        fclose(f);
}

// Language files of the localized IWDs in main (sorted by IWD and path, so the manifest of an install is always the same)
static std::vector<languageShareFile_t> language_share_scan(const std::string& mainPath, std::vector<std::string>& iwds) {
    std::vector<languageShareFile_t> files;

    WIN32_FIND_DATAA data;
    HANDLE find = FindFirstFileA((mainPath + "\\localized_*.iwd").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return files;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        if (I_strnicmp(data.cFileName, IWD_LOCALIZED_COD2X_PREFIX, (int)strlen(IWD_LOCALIZED_COD2X_PREFIX)) == 0)
            continue; // the CoD2x language IWD
        iwds.push_back(data.cFileName);
    } while (FindNextFileA(find, &data));
    FindClose(find);

    std::sort(iwds.begin(), iwds.end(), [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    for (const std::string& iwd : iwds)
        language_share_readIwd((mainPath + "\\" + iwd).c_str(), iwd.c_str(), files);

    return files;
}


// ======================================================================================================
// Upload zip
// ======================================================================================================

static void language_share_put16(std::string& out, uint16_t v) { out += (char)(v & 0xFF); out += (char)(v >> 8); }
static void language_share_put32(std::string& out, uint32_t v) { language_share_put16(out, (uint16_t)(v & 0xFFFF)); language_share_put16(out, (uint16_t)(v >> 16)); }

// Compressed data of a file as it is in the IWD
static bool language_share_readCompressed(const std::string& mainPath, const languageShareFile_t& file, std::string& out) {
    FILE* f = fopen((mainPath + "\\" + file.iwd).c_str(), "rb");
    if (!f)
        return false;
    uint32_t compressedSize = file.entry.compressedSize;
    out.resize(compressedSize);
    bool ok = fseek(f, file.dataOffset, SEEK_SET) == 0 && (compressedSize == 0 || fread(&out[0], 1, compressedSize, f) == compressedSize);
    fclose(f);
    return ok;
}

// The fields the local header and the central directory entry have in common: version needed ... extra length
static void language_share_putEntryFields(std::string& out, const languageShareFile_t& file, const std::string& name) {
    language_share_put16(out, 20);                       // version needed
    language_share_put16(out, 0);                        // flags
    language_share_put16(out, file.entry.method);
    language_share_put32(out, 0);                        // time, date
    language_share_put32(out, file.entry.crc32);
    language_share_put32(out, file.entry.compressedSize);
    language_share_put32(out, file.entry.size);
    language_share_put16(out, (uint16_t)name.size());
    language_share_put16(out, 0);                        // extra
}

// Zip with the files, entries named "<iwd>/<path>", the data copied as it is (stored or deflate)
static std::string language_share_buildZip(const std::string& mainPath, const std::vector<const languageShareFile_t*>& files) {
    std::string zip, dir;
    uint16_t count = 0;
    for (const languageShareFile_t* file : files) {
        std::string data;
        if (!language_share_readCompressed(mainPath, *file, data))
            continue;
        std::string name = file->iwd + "/" + file->path;
        uint32_t offset = (uint32_t)zip.size();

        language_share_put32(zip, ZIP_LOCAL_HEADER_SIGNATURE);
        language_share_putEntryFields(zip, *file, name);
        zip += name;
        zip += data;

        language_share_put32(dir, ZIP_DIRECTORY_SIGNATURE);
        language_share_put16(dir, 20);                   // version made by
        language_share_putEntryFields(dir, *file, name);
        language_share_put16(dir, 0);                    // comment
        language_share_put16(dir, 0);                    // disk
        language_share_put16(dir, 0);                    // internal attributes
        language_share_put32(dir, 0);                    // external attributes
        language_share_put32(dir, offset);
        dir += name;
        count++;
    }
    if (count == 0)
        return "";

    uint32_t dirOffset = (uint32_t)zip.size();
    zip += dir;
    language_share_put32(zip, ZIP_END_SIGNATURE);
    language_share_put16(zip, 0);
    language_share_put16(zip, 0);
    language_share_put16(zip, count);
    language_share_put16(zip, count);
    language_share_put32(zip, (uint32_t)dir.size());
    language_share_put32(zip, dirOffset);
    language_share_put16(zip, 0);
    return zip;
}


// ======================================================================================================
// Sending
// ======================================================================================================

struct languageShareInfo_t {
    std::string mainPath;       // fs_basepath/main
    std::string language;       // loc_language name
    std::string systemLanguage; // language of Windows ("cs") - tells a translation in the english IWDs
    std::string installId;
    std::string hwid2;
};

static std::string language_share_buildManifest(const languageShareInfo_t& info, const std::vector<std::string>& iwds, const std::vector<languageShareFile_t>& files) {
    std::string json = "{";
    json += "\"version\":\"" + json_escape_string(APP_VERSION) + "\",";
    json += "\"installId\":\"" + json_escape_string(info.installId) + "\",";
    json += "\"hwid2\":\"" + json_escape_string(info.hwid2) + "\",";
    json += "\"language\":\"" + json_escape_string(info.language) + "\",";
    json += "\"systemLanguage\":\"" + json_escape_string(info.systemLanguage) + "\",";
    json += "\"iwds\":[";
    for (size_t i = 0; i < iwds.size(); i++)
        json += (i ? ",\"" : "\"") + json_escape_string(iwds[i]) + "\"";
    json += "],\"files\":[";
    for (size_t i = 0; i < files.size(); i++) {
        if (i) json += ",";
        json += "{\"iwd\":\"" + json_escape_string(files[i].iwd) + "\",\"path\":\"" + json_escape_string(files[i].path) +
                "\",\"key\":\"" + files[i].key + "\",\"size\":" + std::to_string(files[i].entry.size) + "}";
    }
    json += "]}";
    return json;
}

// Synchronous POST, returns the HTTP status (0 = failed)
static int language_share_post(const std::string& url, const std::string& body, bool isJson, std::string& response) {
    HttpClient client;
    int status = 0;
    auto onDone = [&](const HttpClient::Response& res) { status = res.status; response = res.body; };
    auto onError = [&](const std::string& err) { logger_add("[LANGUAGE] %s: %s", url.c_str(), err.c_str()); };
    if (isJson)
        client.postJson(url.c_str(), body.c_str(), onDone, onError, 10000);
    else
        client.upload(url.c_str(), body.data(), body.size(), nullptr, onDone, onError, 60000);
    client.poll_max(isJson ? 15000 : 90000);
    return status;
}

// CRC32 of the last delivered manifest (hex), empty if none
static void language_share_getDigest(char* out, DWORD size) {
    out[0] = '\0';
    HKEY key;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_COD2_PATH, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    DWORD type = 0;
    DWORD read = size - 1; // room for the terminator, a REG_SZ is not always terminated
    if (RegQueryValueExA(key, LANGUAGE_SHARE_REG_VALUE, NULL, &type, (LPBYTE)out, &read) != ERROR_SUCCESS || type != REG_SZ)
        read = 0;
    out[read] = '\0';
    RegCloseKey(key);
}

static void language_share_setDigest(const char* digest) {
    HKEY key;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_COD2_PATH, 0, KEY_WRITE, &key) != ERROR_SUCCESS)
        return;
    RegSetValueExA(key, LANGUAGE_SHARE_REG_VALUE, 0, REG_SZ, (const BYTE*)digest, (DWORD)strlen(digest) + 1);
    RegCloseKey(key);
}

// Background thread: scan, manifest, upload. Works only with its copy of the game state (info).
static void language_share_thread(languageShareInfo_t info) {
    thread_setName(GetCurrentThread(), L"CoD2x LanguageShare");

    std::vector<std::string> iwds;
    std::vector<languageShareFile_t> files = language_share_scan(info.mainPath, iwds);
    if (files.empty())
        return;

    std::string manifest = language_share_buildManifest(info, iwds, files);

    // The same manifest was already delivered
    char digest[16];
    snprintf(digest, sizeof(digest), "%08x", mg_crc32(0, manifest.data(), manifest.size()));
    char cached[16];
    language_share_getDigest(cached, sizeof(cached));
    if (strcmp(cached, digest) == 0)
        return;

    std::string response;
    int status = language_share_post(LANGUAGE_SHARE_URL, manifest, true, response);
    if (status < 200 || status >= 300) {
        logger_add("[LANGUAGE] Manifest of %d language files not sent (HTTP %d)", (int)files.size(), status);
        return;
    }

    // Files the master server wants - only the ones of the manifest, each once
    std::vector<std::string> wanted;
    json_get_str_array(response.c_str(), "$.wanted", &wanted);
    std::vector<const languageShareFile_t*> upload;
    for (const std::string& key : wanted) {
        for (const languageShareFile_t& file : files) {
            if (key == file.key) {
                upload.push_back(&file);
                break;
            }
        }
    }

    // Uploads, max LANGUAGE_SHARE_MAX_UPLOAD each
    bool ok = true;
    size_t uploaded = 0;
    for (size_t i = 0; i < upload.size() && ok;) {
        std::vector<const languageShareFile_t*> part;
        size_t partSize = 0;
        while (i < upload.size() && (part.empty() || partSize + upload[i]->entry.compressedSize <= LANGUAGE_SHARE_MAX_UPLOAD)) {
            partSize += upload[i]->entry.compressedSize;
            part.push_back(upload[i++]);
        }
        std::string zip = language_share_buildZip(info.mainPath, part);
        if (zip.empty())
            continue;
        status = language_share_post(std::string(LANGUAGE_SHARE_URL) + "/upload", zip, false, response);
        ok = status >= 200 && status < 300;
        if (ok)
            uploaded += part.size();
    }
    logger_add("[LANGUAGE] Manifest of %d language files sent, %d of %d wanted files uploaded", (int)files.size(), (int)uploaded, (int)upload.size());

    if (ok)
        language_share_setDigest(digest);
}


// ======================================================================================================
// Module
// ======================================================================================================

/** Called every frame on frame start. Starts the sharing once, in the first frame. */
void language_share_frame() {
    if (language_share_started || !cl_shareLanguageFiles || !cl_shareLanguageFiles->value.boolean)
        return;
    language_share_started = true;

    #if DEBUG && !LANGUAGE_SHARE_TEST
        return;
    #endif

    dvar_t* fs_basepath = Dvar_GetDvarByName("fs_basepath");
    if (!fs_basepath)
        return;

    languageShareInfo_t info;
    ErrorPlatformInfo platform = error_getPlatformInfo();
    info.mainPath = std::string(fs_basepath->value.string) + "\\main";
    info.language = language_getCurrentName();
    info.systemLanguage = SYS_LANGUAGE_CODE;
    info.installId = platform.installId;
    info.hwid2 = platform.hwid2;

    std::thread(language_share_thread, info).detach();
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void language_share_init() {
    cl_shareLanguageFiles = Dvar_RegisterBool("cl_shareLanguageFiles", true, (enum dvarFlags_e)(DVAR_ARCHIVE));
}
