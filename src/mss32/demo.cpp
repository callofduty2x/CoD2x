#include "demo.h"
#include "../shared/http_client.h"

#include <unordered_set>
#include <dirent.h>
#include <string>
#include <vector>

#include "shared.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_shared.h"
#include "../shared/cod2_file.h"
#include "../shared/cod2_client.h"
#include "client_data.h"
#include "drawing.h"


dvar_t*        cl_demoAutoRecordName;
dvar_t*        cl_demoAutoRecordUploadUrl;
dvar_t*        cl_demoAutoRecordUploadTimeout;
bool           demo_isUploading = false;
bool           demo_checkNextDemoForUpload = false;
HttpClient*    demo_httpClient = nullptr;
int            demo_lastClientState = -1;
uint64_t       demo_uploadingStartTime = 0;
uint64_t       demo_uploadingLastChangeTime = 0;
size_t         demo_uploadingTotalBytes = 0;
size_t         demo_uploadingUploadedBytes = 0;
size_t         demo_uploadingBytesPerSecond = 0;
std::string    demo_uploadingErrorMessage = "";
bool           demo_uploadingDoneSuccessfully = false;
int            demo_uploadingErrorCount = 0;
uint64_t       demo_uploadingHideAtTime = 0;
bool           demo_isScheduledToCloseAfterUpload = false;
char           demo_filePath[MAX_OSPATH];
char           demo_markerFilePath[MAX_OSPATH];
std::unordered_set<std::string> demo_failedUploadMarkerPaths;



// Called if demo is being recorded and client disconnects
void cmd_StopRecord_onDisconnect() {
    ASM_CALL(RETURN_VOID, 0x0040c0c0); // Original disconnect function

    if (cl_demoAutoRecordName->value.string[0] != '\0') {
        Dvar_SetString(cl_demoAutoRecordName, ""); // Clear auto-record dvar to stop recording
    }
}


// Called from console on command "stoprecord"
// is not called when client disconnects - then original function is called directly
void cmd_StopRecord() {

    if (cl_demoAutoRecordName->value.string[0] != '\0') {
        // Prevent stopping the demo recording if auto-recording is enabled
        Com_Printf("Auto demo recording is enabled, ignoring stoprecord command.\n");
        return;
    }

    ASM_CALL(RETURN_VOID, 0x0040c0c0); // stoprecord
}

static bool demo_isFirstMessage = false;    // the recording has started, but no message of the server was written yet

// Console command "record", also of the automatic recording (demo_frame). It writes the gamestate, the messages follow from the first whole snapshot.
// 0040c140    void cmd_Record()
void cmd_Record() {
    bool wasRecording = cl_recording;

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040c140);

    // CoD2x: see CL_WriteDemoMessage
    if (cl_recording && !wasRecording)
        demo_isFirstMessage = true;
    // CoD2x: End
}

// Writes a message of the server into the demo without its first headerBytes.
// 0040c060    void CL_WriteDemoMessage(struct msg* msg @ ebx, int32_t headerBytes @ edi)
static void demo_writeMessage(msg_t* msg, int32_t headerBytes) {
    ASM_CALL(RETURN_VOID, 0x0040c060, 0, EBX(msg), EDI(headerBytes));
}

/**
 * Writes server commands with the number 0 into the demo, as own messages before the first one of the server. The original game ignores commands
 * with a number it already has, CoD2x reads them in CL_ParseCommandString. reliableAcknowledge = the first 4 bytes of a message, they are not packed.
 */
static void demo_writeCommands(const std::vector<std::string>& commands, const uint8_t* reliableAcknowledge) {
    std::vector<uint8_t> data;
    for (size_t i = 0; i < commands.size(); i++) {
        data.push_back(svc_serverCommand);
        data.insert(data.end(), 4, 0);                          // the number
        data.insert(data.end(), commands[i].c_str(), commands[i].c_str() + commands[i].size() + 1);
        if (data.size() < MAX_MSGLEN && i + 1 < commands.size())
            continue;

        data.push_back(svc_EOF);
        std::vector<uint8_t> packed(4 + data.size() * 8);       // the code of a rare byte is longer than the byte
        memcpy(packed.data(), reliableAcknowledge, 4);
        msg_t msg = {};
        msg.data = packed.data();
        msg.maxsize = (int)packed.size();
        msg.cursize = 4 + MSG_WriteBitsCompress(data.data(), packed.data() + 4, (int)data.size());
        demo_writeMessage(&msg, 0);
        data.clear();
    }
}

// 0040c060    void CL_WriteDemoMessage(struct msg* msg @ ebx, int32_t headerBytes @ edi)
static void CL_WriteDemoMessage(msg_t* msg, int32_t headerBytes) {
    // CoD2x: the demo has no commands from before its start, so write the data of the CoD2x features the client already has
    if (demo_isFirstMessage) {
        demo_isFirstMessage = false;
        demo_writeCommands(client_data_getCommands(), msg->data + headerBytes);
    }
    // CoD2x: End

    // Call the original function
    demo_writeMessage(msg, headerBytes);
}

static void CL_WriteDemoMessage_Win32() {
    msg_t* msg;
    int32_t headerBytes;
    ASM( movr, msg, "ebx" );
    ASM( movr, headerBytes, "edi" );

    CL_WriteDemoMessage(msg, headerBytes);
}

// Called from console on command "quit"
void cmd_quit() {

    // Prevent the window from closing
    if (demo_getDemoForUpload()) {
        demo_scheduleCloseAfterUpload();
        return;
    }

    ASM_CALL(RETURN_VOID, 0x004326c0);
}

void demo_scheduleCloseAfterUpload() {
    Dvar_SetString(cl_demoAutoRecordName, ""); // Clear auto-record dvar to stop recording

    demo_isScheduledToCloseAfterUpload = true;
    demo_checkNextDemoForUpload = true;
}


bool demo_getDemoForUpload(char* demoFileNameBuffer, size_t bufferSize, char* demoMarkerFileBuffer, size_t demoMarkerFileBufferSize) {
    // Check for demo upload marker files
    char demoDir[MAX_OSPATH];
    FS_BuildOSPath(demoDir, "demos", fs_gamedir, fs_homePath->value.string);

    // Normalize path separators
    for (char* p = demoDir; *p; ++p) {
        if (*p == '/') {
            *p = '\\';
        }
    }

    Com_Printf("Checking for demos to upload in directory: '%s'...\n", demoDir);

    DIR* dir;
    struct dirent* entry;

    dir = opendir(demoDir);
    if (!dir) {
        Com_Printf("Failed to open directory: %s\n", demoDir);
        return false;
    }

    while ((entry = readdir(dir)) != NULL) {
        struct stat entry_stat;
        char entry_path[MAX_OSPATH];
        if (snprintf(entry_path, sizeof(entry_path), "%s\\%s", demoDir, entry->d_name) >= (int)sizeof(entry_path)) {
            Com_Printf("Path too long, skipping: %s\\%s\n", demoDir, entry->d_name);
            continue;
        }
        if (stat(entry_path, &entry_stat) == 0 && !S_ISDIR(entry_stat.st_mode)) {
            const char* ext = strrchr(entry->d_name, '.');
            if (ext && strcmp(ext, ".upload") == 0) {
                char filePath[MAX_OSPATH];
                if (snprintf(filePath, sizeof(filePath), "%s\\%s", demoDir, entry->d_name) >= (int)sizeof(filePath)) {
                    Com_Printf("File path too long, skipping: %s\\%s\n", demoDir, entry->d_name);
                    continue;
                }

                // Skip previously failed uploads
                if (demo_failedUploadMarkerPaths.find(filePath) != demo_failedUploadMarkerPaths.end()) {
                    continue;
                }

                // Process the .upload file
                Com_Printf("Found demo upload marker file: '%s'\n", filePath);

                if (demoMarkerFileBuffer && demoMarkerFileBufferSize > 0) {
                    strncpy(demoMarkerFileBuffer, filePath, demoMarkerFileBufferSize - 1);
                    demoMarkerFileBuffer[demoMarkerFileBufferSize - 1] = '\0';  // Ensure null-termination
                }

                // Copy the file path to the provided buffer
                if (demoFileNameBuffer && bufferSize > 0) {

                    // Remove .upload extension to get actual demo file name
                    size_t len = strlen(filePath);
                    if (len > 7 && strcmp(&filePath[len - 7], ".upload") == 0) {
                        filePath[len - 7] = '\0'; // Truncate the string to remove .upload
                    }

                    strncpy(demoFileNameBuffer, filePath, bufferSize - 1);
                    demoFileNameBuffer[bufferSize - 1] = '\0';  // Ensure null-termination
                }

                Com_Printf("Demo file for upload: '%s'\n", demoFileNameBuffer);
                
                closedir(dir);

                return true;
            }
        }
    }

    closedir(dir);
    Com_Printf("No demo upload marker files found.\n");

    return false;
}


void demo_drawing() {

    if (demo_isScheduledToCloseAfterUpload) {
        CG_DrawRotatedPic(0, 0, 896, 480, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, 0, (vec4_t){0.0f, 0.0f, 0.0f, .9f}, shaderWhite);
        const char* msg = "The game will be closed after the demo upload is complete.";
        float width = UI_TextWidth(msg, INT_MAX, fontNormal, 0.3);
        float height = UI_TextHeight(fontNormal, 0.3);
        CG_DrawRotatedPic(-width / 2 - 10, -height / 2 - 5, width + 20, height + 10, HORIZONTAL_ALIGN_CENTER, VERTICAL_ALIGN_CENTER, 0, (vec4_t){0.0f, 0.0f, 0.0f, .9f}, shaderWhite);
        UI_DrawText(msg, INT_MAX, fontNormal,
            -width / 2, +height / 2, HORIZONTAL_ALIGN_CENTER, VERTICAL_ALIGN_CENTER, 0.3f, (vec4_t){1.0f, 1.0f, 1.0f, 1.0f}, TEXT_STYLE_NORMAL);
    }

    if ((demo_isUploading || ticks_ms() < demo_uploadingHideAtTime) && (clientState == CLIENT_STATE_DISCONNECTED || clientState == CLIENT_STATE_ACTIVE)) {

        // Get file name without path and extension.
        const char* fileName = strrchr(demo_filePath, '\\');
        fileName = fileName ? fileName + 1 : demo_filePath;


        // Draw text in left bottom corner about uploading status
        char uploadText[256];
        double percentage = 0.0;
        vec4_t textColor;
        if (!demo_uploadingErrorMessage.empty()) {
            snprintf(uploadText, sizeof(uploadText), "Uploading demo '%s': %s", fileName, demo_uploadingErrorMessage.c_str());
            Vector4Set(textColor, 1.0f, 0.0f, 0.0f, 1.0f);
        } else if (demo_uploadingDoneSuccessfully) {
            snprintf(uploadText, sizeof(uploadText), "Uploading demo '%s': Successfully uploaded", fileName);
            Vector4Set(textColor, 0.0f, 1.0f, 0.0f, 1.0f);
        } else {
            percentage = demo_uploadingTotalBytes > 0 ? (double)demo_uploadingUploadedBytes / demo_uploadingTotalBytes * 100.0 : 0.0;
            double uploadedMB = demo_uploadingUploadedBytes / (1024.0 * 1024.0);
            double totalMB = demo_uploadingTotalBytes / (1024.0 * 1024.0);
            double speedMBps = demo_uploadingBytesPerSecond / (1024.0 * 1024.0);
            uploadText[0] = '\0';
            snprintf(uploadText, sizeof(uploadText), "Uploading demo '%s': %7.2f MB / %7.2f MB (%6.2f%%) Speed: %6.2f MB/s",
                fileName,
                uploadedMB,
                totalMB,
                percentage,
                speedMBps
            );
            Vector4Set(textColor, 1.0f, 1.0f, 1.0f, 1.0f);
        }

        float fontSize = 0.2;
        float width = UI_TextWidth(uploadText, INT_MAX, fontConsole, fontSize);
        float height = UI_TextHeight(fontConsole, fontSize);
        float padding = 4.0f;
        float offset = 0.0f;

        // Draw background bar
        vec4_t radarColorBg = { .1, .1, .1, 0.9f };
        CG_DrawRotatedPic(offset, (-offset - height - padding*2), (width + padding*2), (height + padding * 2), HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_BOTTOM, 0, radarColorBg, shaderWhite);

        // Draw progress bar
        vec4_t progressBarColor = { 0.0f, 0.0f, 1.0f, 0.2f };
        CG_DrawRotatedPic(offset, (-offset - height - padding*2), ((width + padding*2) * (percentage / 100.0f)), (height + padding * 2), HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_BOTTOM, 0, progressBarColor, shaderWhite);

        UI_DrawText(uploadText, INT_MAX, fontConsole, offset + padding, -offset - padding, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_BOTTOM, fontSize, textColor, TEXT_STYLE_NORMAL);
    }
}


/** Called every frame on frame start. */
void demo_frame() {

    // Ignore for server
    if (dedicated->value.integer > 0) {
        return;
    }

    bool clientStateChanged = (demo_lastClientState != clientState);
    demo_lastClientState = clientState;

    // Ignore cvar change while replaying demo
    if (cl_demoAutoRecordName->modified && demo_isPlaying) {
        Dvar_SetString(cl_demoAutoRecordName, "");
        Dvar_SetString(cl_demoAutoRecordUploadUrl, "");
        cl_demoAutoRecordName->modified = false;
        cl_demoAutoRecordUploadUrl->modified = false;
    }

    // Mod filled name of demo to auto record
    if (cl_demoAutoRecordName->modified) {
        cl_demoAutoRecordName->modified = false;

        // Reset error count on new recording
        demo_uploadingErrorCount = 0;

        const char* demoName = cl_demoAutoRecordName->value.string;
        if (cl_recording) {
            ASM_CALL(RETURN_VOID, 0x0040c0c0); // stoprecord
        }
        if (demoName && demoName[0] != '\0') {
            
            char validName[MAX_OSPATH - 32]; // space for the folder, suffix and extension
            char newDemoName[MAX_OSPATH];
            char qpath[MAX_OSPATH];
            int suffix = 0;

            // Replace invalid characters in the demo name with underscores
            const char* invalidChars = "\\/:*?\"<>|";
            strncpy(validName, demoName, sizeof(validName) - 1);
            validName[sizeof(validName) - 1] = '\0';

            for (char* p = validName; *p; ++p) {
                if (strchr(invalidChars, *p)) {
                    *p = '_';
                }
            }

            // Check for existing file and add suffix if necessary
            strcpy(newDemoName, validName);
            do {
                if (suffix > 0) {
                    snprintf(newDemoName, sizeof(newDemoName), "%s_%d", validName, suffix);
                }
                snprintf(qpath, sizeof(qpath), "demos/%s.dm_1", newDemoName);
                suffix++;
            } while (FS_FileExists(qpath));

            // Set the dvar to the new unique name
            Dvar_SetString(cl_demoAutoRecordName, newDemoName);
            cl_demoAutoRecordName->modified = false;

            Cmd_ExecuteString(va("record %s\n", newDemoName)); // execute immediately

            if (cl_recording && cl_demoAutoRecordUploadUrl && cl_demoAutoRecordUploadUrl->value.string[0] != '\0') {
                // Create helper file that indicated the demo needs to be uploaded later
                char url[1024];
                snprintf(url, sizeof(url), "%s%s", cl_demoAutoRecordUploadUrl->value.string, newDemoName);
                FS_WriteFile(va("demos/%s.dm_1.upload", newDemoName), url, strlen(url));
            }
        }

        demo_checkNextDemoForUpload = true;
    }


    // Check for demos to upload
    bool checkDemosForUpload = !cl_recording && !demo_isUploading && ticks_ms() > demo_uploadingHideAtTime;
    if (checkDemosForUpload && (clientState == CLIENT_STATE_DISCONNECTED || clientState == CLIENT_STATE_ACTIVE) && (clientStateChanged || demo_checkNextDemoForUpload)) {

        demo_checkNextDemoForUpload = false;

        do {
            bool demo_found = demo_getDemoForUpload(demo_filePath, sizeof(demo_filePath), demo_markerFilePath, sizeof(demo_markerFilePath));
            if (!demo_found) break;

            // Check if the demo file exists and is readable before opening
            if (access(demo_filePath, R_OK) != 0) {
                Com_Printf("Demo file not found or not readable, removing marker file: '%s'\n", demo_markerFilePath);
                if (remove(demo_markerFilePath) != 0) {
                    Com_Error(ERR_FATAL, "Failed to delete marker file: %s\n", demo_markerFilePath);
                }
                continue;
            }

            FILE* demoFile = fopen(demo_filePath, "rb");
            if (!demoFile) {
                Com_Error(ERR_FATAL, "Failed to open demo file: %s\n", demo_filePath);
                continue;
            }

            // Get the file size
            fseek(demoFile, 0, SEEK_END);
            long fileSize = ftell(demoFile);
            rewind(demoFile);

            if (fileSize <= 0) {
                // Remove the marker file since the demo file is invalid
                Com_Printf("Demo file is empty or invalid, deleting marker file: %s\n", demo_markerFilePath);
                fclose(demoFile);
                if (remove(demo_markerFilePath) != 0) {
                    Com_Error(ERR_FATAL, "Failed to delete marker file: %s\n", demo_markerFilePath);
                }
                continue;
            }

            // Read marker file to get upload URL
            char url[1024] = {0};
            FILE* markerFile = fopen(demo_markerFilePath, "r");
            if (!markerFile) {
                Com_Error(ERR_FATAL, "Failed to open marker file for reading: %s\n", demo_markerFilePath);
                continue;
            }
            if (!fgets(url, sizeof(url), markerFile)) {
                fclose(markerFile);
                Com_Error(ERR_FATAL, "Failed to read URL from marker file: %s\n", demo_markerFilePath);
                continue;
            }
            // Remove newline characters
            url[strcspn(url, "\r\n")] = 0;
            fclose(markerFile);

            // If URL is not valid, remove marker file
            if (!HttpClient::is_valid_url(url)) {
                Com_Printf("Invalid upload URL in marker file, removing marker file: '%s'\n", demo_markerFilePath);
                if (remove(demo_markerFilePath) != 0) {
                    Com_Error(ERR_FATAL, "Failed to delete marker file: %s\n", demo_markerFilePath);
                }
                fclose(demoFile);
                continue;
            }

            demo_isUploading = true;
            if (demo_httpClient == nullptr)
                demo_httpClient = new HttpClient();

            demo_uploadingStartTime = ticks_ms();
            demo_uploadingLastChangeTime = ticks_ms();
            demo_uploadingUploadedBytes = 0;
            demo_uploadingTotalBytes = fileSize;
            demo_uploadingBytesPerSecond = 0;
            demo_uploadingErrorMessage = "";
            demo_uploadingDoneSuccessfully = false;

            // Get demo file name. Separators are both "/" and "\"
            const char* fileName = strrchr(demo_filePath, '\\');
            fileName++;

            Com_Printf("Starting upload of demo '%s' to URL: '%s'\n", fileName, url);

            demo_httpClient->upload_chunks(
                url,
                fileSize,
                [demoFile](char* buf, size_t maxLen, size_t offset) -> size_t {
                    if (fseek(demoFile, (long)offset, SEEK_SET) != 0) 
                        return 0;
                    size_t bytesRead = fread(buf, 1, maxLen, demoFile);
                    return bytesRead;
                },
                [](size_t uploaded, size_t total, size_t bytes_per_second) {
                    //double percentage = total > 0 ? (double)uploaded / total * 100.0 : 0.0;
                    //Com_Printf("Demo upload progress: %zu/%zu bytes (%.1f%%) Speed: %.2f MB/s\n", uploaded, total, percentage, bytes_per_second / (1024.0 * 1024.0));
                    demo_uploadingUploadedBytes = uploaded;
                    demo_uploadingTotalBytes = total;
                    demo_uploadingBytesPerSecond = bytes_per_second;
                    demo_uploadingLastChangeTime = ticks_ms();
                },
                [demoFile](const HttpClient::Response& response) {
                    Com_Printf("Demo upload completed! Status: %d\n", response.status);
                    if (response.status == 200 || response.status == 201 || response.status == 409) { // 409 = Conflict (demo already exists)
                        Com_Printf("^2Demo upload successful with status: %d!\n", response.status);
                        // Delete the .upload marker file
                        Com_Printf("Deleting marker file: %s\n", demo_markerFilePath);
                        if (DEBUG) {
                            if (rename(demo_markerFilePath, va("%s.old", demo_markerFilePath)) != 0) {
                                Com_Error(ERR_FATAL, "Failed to rename marker file: %s\n", demo_markerFilePath);
                            }
                        } else {
                            if (remove(demo_markerFilePath) != 0) {
                                Com_Error(ERR_FATAL, "Failed to delete marker file: %s\n", demo_markerFilePath);
                            }
                        }
                        // Verify if file exists after deletion
                        if (access(demo_markerFilePath, F_OK) != -1) {
                            Com_Error(ERR_FATAL, "Marker file still exists after deletion: %s\n", demo_markerFilePath);
                        }
                        demo_uploadingHideAtTime = ticks_ms() + 2000; // Hide after 2 seconds
                        demo_uploadingDoneSuccessfully = true;

                    } else {
                        Com_Printf("^1Demo upload failed with status: %d. Response: %s\n", response.status, response.body.c_str());
                        demo_uploadingErrorMessage = "Error: " + std::to_string(response.status);
                        demo_uploadingHideAtTime = ticks_ms() + 3000; // Hide after 3 seconds
                        demo_uploadingErrorCount++;
                        if (demo_uploadingErrorCount >= 3) {
                            demo_uploadingErrorCount = 0;
                            demo_failedUploadMarkerPaths.insert(demo_markerFilePath);
                        }
                    }
                    fclose(demoFile);
                    demo_isUploading = false;
                    demo_checkNextDemoForUpload = true;
                },
                [demoFile](const std::string& error) {
                    Com_Printf("^1Demo upload error: %s\n", error.c_str());
                    demo_uploadingErrorMessage = "Error: " + error;
                    demo_uploadingHideAtTime = ticks_ms() + 3000; // Hide after 3 seconds
                    demo_uploadingErrorCount++;
                    if (demo_uploadingErrorCount >= 3) {
                        demo_uploadingErrorCount = 0;
                        demo_failedUploadMarkerPaths.insert(demo_markerFilePath);
                    }
                    fclose(demoFile);
                    demo_isUploading = false;
                    demo_checkNextDemoForUpload = true;
                },
                cl_demoAutoRecordUploadTimeout->value.integer * 1000,
                3000,
                5 * 1024 * 1024 // 5MB/s bandwidth limit
            );

            break; // Process one file at a time
        } while(0);
    }

    // If we disconnected, clear cvars
    if (clientStateChanged && clientState == CLIENT_STATE_DISCONNECTED) {
        Com_Printf("Client disconnected, clearing demo auto-record and upload URL dvars.\n");
        Dvar_SetString(cl_demoAutoRecordName, ""); // Clear auto-record dvar to stop recording
        Dvar_SetString(cl_demoAutoRecordUploadUrl, ""); // Clear upload URL dvar
    }

    if (demo_httpClient != nullptr)
        demo_httpClient->poll();

    // Close the game if scheduled after upload is complete
    if (demo_isScheduledToCloseAfterUpload && !demo_isUploading && ticks_ms() > demo_uploadingHideAtTime) {
        Com_Printf("Demo upload complete, closing the game now.\n");
        Cmd_ExecuteString("quit\n");
    }
}

void demo_unload() {
    if (demo_httpClient) {
        delete demo_httpClient;
        demo_httpClient = nullptr;
    }
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void demo_init() {
    cl_demoAutoRecordName = Dvar_RegisterString("cl_demoAutoRecordName", "", (dvarFlags_e)(DVAR_CHANGEABLE_RESET | DEBUG_RELEASE(DVAR_NOFLAG, DVAR_NOWRITE)));
    cl_demoAutoRecordUploadUrl = Dvar_RegisterString("cl_demoAutoRecordUploadUrl", "", (dvarFlags_e)(DVAR_CHANGEABLE_RESET | DEBUG_RELEASE(DVAR_NOFLAG, DVAR_NOWRITE)));
    cl_demoAutoRecordUploadTimeout = Dvar_RegisterInt("cl_demoAutoRecordUploadTimeout", 60, 10, 600, (dvarFlags_e)(DVAR_CHANGEABLE_RESET | DVAR_ARCHIVE));

    #if DEBUG && 0
    //Dvar_SetString(cl_demoAutoRecordUploadUrl, "http://localhost:8080/api/match/12345/demo-upload/");
    //Dvar_SetString(cl_demoAutoRecordUploadUrl, "https://master.cod2x.me/api/match/12345/demo-upload/");
    #endif
}

// A message of a demo file, also when it is unpacked. CL_ReadDemoMessage and CL_ParseServerMessage give it a buffer of
// this size.
#define DEMO_MAX_MSGLEN 0x20000

/** MSG_ReadBitsCompress that stops at the end of the buffer. A damaged demo ends with an error in the main menu. */
static int32_t demo_unpackMessage(const uint8_t* from, uint8_t* to, int32_t size)
{
    int32_t length = 0;
    for (int32_t offset = 0; offset < size * 8; ) {
        if (length >= DEMO_MAX_MSGLEN)
            Com_Error(ERR_DROP, "Demo file is damaged: unpacked message is too long");

        int32_t ch;
        Huff_offsetReceive(msg_huffmanTree, &ch, from, &offset);
        to[length++] = (uint8_t)ch;
    }
    return length;
}

// 00444050    int32_t MSG_ReadBitsCompress(uint8_t const* from @ eax, uint8_t* to, int32_t size)
static int32_t MSG_ReadBitsCompress(const uint8_t* from, uint8_t* to, int32_t size)
{
    // CoD2x: the original does not check the size of the buffer, a message can be up to 4 times longer when unpacked
    if (demo_isPlaying)
        return demo_unpackMessage(from, to, size);
    // CoD2x: End

    // Call the original function
    int32_t length;
    ASM_CALL(RETURN(length), 0x00444050, 2, EAX(from), PUSH(to), PUSH(size));
    return length;
}

static int32_t MSG_ReadBitsCompress_Win32(uint8_t* to, int32_t size)
{
    const uint8_t* from;
    ASM( movr, from, "eax" );

    return MSG_ReadBitsCompress(from, to, size);
}

// 00444410    int32_t MSG_ReadLong(struct msg* msg @ ecx)
static int32_t demo_readReliableAcknowledge(msg_t* msg)
{
    // Call the original function
    int32_t reliableAcknowledge = MSG_ReadLong(msg);

    // CoD2x: CL_WritePacket goes from this number + 1 to the last command. INT32_MAX + 1 is the lowest number, the game
    // would freeze for many seconds at the end of the demo. A too low number is ignored together with its message.
    if (reliableAcknowledge == INT32_MAX)
        return INT32_MIN;
    // CoD2x: End

    return reliableAcknowledge;
}

static int32_t demo_readReliableAcknowledge_Win32()
{
    msg_t* msg;
    ASM( movr, msg, "ecx" );

    return demo_readReliableAcknowledge(msg);
}

/** Called before the entry point is called. Used to patch the memory. */
void demo_patch() {
    // Size of a demo message: jle -> jbe. A negative size is then too large too and ends with the same error. Without it
    // the rest of a demo in an .iwd file is read over the memory behind the buffer.
    patch_byte(0x0040c661, 0x76);
    patch_call(0x0040c6c9, (unsigned int)&demo_readReliableAcknowledge_Win32); // in CL_ReadDemoMessage
    patch_call(0x0041448a, (unsigned int)&MSG_ReadBitsCompress_Win32); // in CL_ParseServerMessage

    patch_int32(0x004346b1 + 1, (int32_t)&cmd_quit);
    patch_int32(0x00411421 + 1, (int32_t)&cmd_Record);
    patch_call(0x0040f45d, (unsigned int)&CL_WriteDemoMessage_Win32); // CL_PacketEvent
    patch_int32(0x00411430 + 1, (int32_t)&cmd_StopRecord);
    patch_call(0x0040cd2e, (unsigned int)&cmd_StopRecord_onDisconnect);
}
