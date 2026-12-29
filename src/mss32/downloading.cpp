// http_download.h pulls in mongoose -> winsock2.h, which must be included before windows.h.
#include "../shared/http_download.h"

#include "downloading.h"
#include "downloading_internal.h"

#include "shared.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "../shared/cod2_common.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_file.h"
#include "../shared/cod2_shared.h"
#include "../shared/cod2_client.h"
#include "../shared/zpam.h"


// How a missing file gets to the client (client = CL_*, server = SV_* in the Linux database):
//
//   CL_InitDownloads     - FS_CompareIwds builds the list "@remote@local@remote@local"
//   CL_NextDownload      - takes one file, CL_BeginDownload sends "download <remote>"
//   SV_WriteDownloadToClient - with sv_wwwDownload sends a redirect (URL, size, flags), otherwise the file
//   CL_ParseWWWDownload  - reads the redirect, sends "wwwdl ack", calls DL_BeginDownload
//   CL_Frame             - while dl_running calls CL_WWWDownload, which finishes the file with DL_DownloadLoop
//   CL_DownloadsComplete - when the list is empty sends "donedl", the server sends the gamestate again
//
// CoD2x replaces only the transport: DL_BeginDownload, DL_DownloadLoop and DL_CancelDownload use HttpDownload
// for https (libwww can not do it), http stays on libwww. Everything around them works the same.
//
// After "wwwdl fail" the server sends the gamestate again and the list is made again. CoD2x fixes it there
// (downloading_fixList in FS_CompareIwds), the original game repeats it forever when two files are missing.
//
// Every missing file is asked from the server first, so a server with its own version of a file gets it to the
// player in one download. The server answers "download <remote>" with svc_download (CL_ParseDownload), the block
// number tells what it is:
//
//   -1                 www redirect: URL, size, flags (sv_wwwDownload 1 and the client has cl_wwwDownload 1)
//    0, size >= 0      first block of the UDP download (the server has no www download, or the client said "wwwdl fail")
//    0, size < 0       refused, an error text follows: sv_allowDownload 0, the file is not on the server
//
// The www settings of the server are not in its serverinfo / systeminfo, the client learns them only from this answer.
//
// zPAM iwds (zpam_getDownloadUrl) have a second source, https://cod2x.me/zpam/main/<file>. It is used when:
//
//   the redirect fails    bad URL, 404, refused connection, wrong size. The server waits for "wwwdl done" or
//                         "wwwdl fail" and does not care where the file came from: "wwwdl done" after cod2x.me.
//                         If cod2x.me fails too: "wwwdl fail" as in the original game, the server sends the file by UDP.
//   UDP download starts   it is slow. "stopdl", the blocks that are still on the way are skipped. If cod2x.me fails:
//                         "download <remote>" again, and the UDP download is used.
//   the server refuses    the same without "stopdl". If cod2x.me fails: "download <remote>" again, and the error
//                         of the server is shown.
//
// A file is taken from cod2x.me only once until the client is in the game (downloading_triedNames). A server with
// a changed iwd under the official name and a broken URL gets the file of cod2x.me first, finds a wrong checksum
// and asks again: then its own download is used.
//
// With cl_wwwDownload 0 nothing of this is done.
//
// The download screen is in downloading_screen.cpp.


static HttpDownload downloading_https;

// The file the server was asked for (names of the download list)
static char downloading_localName[64];
static char downloading_remoteName[64];
// Not empty while the file is downloaded from cod2x.me in place of the server
static std::string downloading_url;
// The server redirected this file to its www download, it waits for "wwwdl done" or "wwwdl fail"
static bool downloading_redirected = false;
// The file the server was told "wwwdl fail" for, until the next file is asked for. See downloading_fixList.
static char downloading_failedName[64];
// Files of the download list that were downloaded and are not loaded yet, and if the asked file is still on its way
static std::vector<std::string> downloading_doneNames;
static bool downloading_pending = false;
// clc_reliableSequence of the last "stopdl". UDP blocks of a message with an older reliableAcknowledge were sent
// before the server ran it: they belong to the stopped download.
static int downloading_stopSequence = 0;
// Files that were taken from cod2x.me on this server, each only once until the client is in the game
static std::vector<std::string> downloading_triedNames;
static netaddr_s downloading_triedServer;

#if DEBUG
// Debug builds: url used in place of https://cod2x.me/zpam, for a local web server of a test (tests/test_download.py)
static dvar_t* cl_zpamUrl = NULL;
#endif


int EventListTimerHandler (void * timer, void * param) {

    // CoD2x: Fix crash at 0x0054e658 when trying to access param->timeouts
    if (param == NULL || timer == NULL || IsBadReadPtr(param, 0x20)) {
        Com_Printf("EventListTimerHandler: preventing crash\n");
        return -1; // HT_ERROR
    }

    int ret;
    ASM_CALL(RETURN(ret), 0x0054e650, 2, PUSH(timer), PUSH(param));

    return ret;
}


static void downloading_cancelHttps() {
    if (downloading_https.getState() != HttpDownload::Idle) {
        downloading_https.cancel();
        dl_running = 0;
    }
}

// Full path of the file in fs_homepath
static void downloading_getOSPath(char* ospath, const char* name) {
    FS_BuildOSPath(ospath, "", (void*)name, fs_homePath->value.string);
    ospath[strlen(ospath) - 1] = '\0'; // trailing slash of the empty qpath
}

static bool downloading_beginFallback(bool redirected);


// Stops the running www download and frees its request.
// 004b59c0    void* DL_CancelDownload()
void DL_CancelDownload() {
    // CoD2x: https download
    downloading_cancelHttps();
    // An interrupted download was not really tried, the next connect starts it again
    if (!downloading_url.empty()) {
        downloading_triedNames.pop_back();
        downloading_url.clear();
    }
    downloading_redirected = false;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004b59c0);
}


// Starts a www download of the URL remoteName into the file localName (any previous content is replaced).
// Returns true if the request was started, the download then runs from CL_WWWDownload in CL_Frame.
// 004b5ad0    int32_t DL_BeginDownload(char* localName, char* remoteName)
int DL_BeginDownload(char* localName, const char* remoteName) {
    // CoD2x: the download screen counts the time left and the transfer rate from here. The original game has only
    // the time when the server was asked for the file (CL_BeginDownload): the wait for its answer and a source that
    // failed before this one made the rate lower.
    legacyHacks->downloadCount = 0;
    legacyHacks->downloadTime = clc_realTime;
    // CoD2x: End

    // CoD2x: libwww can not do https. The download from cod2x.me always goes this way, also with the http url of a test.
    downloading_cancelHttps();

    if (I_strnicmp(remoteName, "https://", 8) == 0 || !downloading_url.empty()) {
        FS_CreatePath(localName);

        snprintf(legacyHacks->downloadName, sizeof(legacyHacks->downloadName), "%s", remoteName);
        // A redirect of the game server can lead to a host with a self-signed certificate, our url can not
        bool verify = !downloading_url.empty();
        #if DEBUG
        if (cl_zpamUrl && cl_zpamUrl->value.string[0])
            verify = false; // the local web server of a test is http
        #endif
        downloading_https.start(remoteName, localName, "PK", verify);
        dl_running = 1;
        return 1;
    }
    // CoD2x: End

    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), 0x004b5ad0, 2, PUSH(localName), PUSH(remoteName));

    // CoD2x: the redirect of the server has a URL that can not be started, CL_ParseWWWDownload sends "wwwdl fail"
    if (!ret && downloading_beginFallback(true))
        return 1;
    if (!ret) {
        snprintf(downloading_failedName, sizeof(downloading_failedName), "%s", downloading_remoteName);
        downloading_pending = false;
    }
    // CoD2x: End

    return ret;
}


// Runs the www download. Returns 0 if it is still running, 1 if finished, 2 if failed.
// 004b5ee0    int32_t DL_DownloadLoop()
static int DL_DownloadLoop() {
    // CoD2x: https download
    HttpDownload::State state = downloading_https.getState();
    if (state != HttpDownload::Idle) {
        // The server sends the size in the redirect, a download started by the client gets it here
        if (downloading_https.getTotal() > 0)
            legacyHacks->downloadSize = (int)downloading_https.getTotal();
        legacyHacks->downloadCount = (int)downloading_https.getDownloaded();

        if (state == HttpDownload::Running)
            return 0;

        downloading_https.join();
        dl_running = 0;

        // Without a known size a cut connection looks like the end of the file
        if (state == HttpDownload::Finished && downloading_https.getDownloaded() == (size_t)legacyHacks->downloadSize)
            return 1;

        if (state == HttpDownload::Finished)
            Com_Printf("DL_DownloadLoop: size does not match, expected %d bytes\n", legacyHacks->downloadSize);
        else
            Com_Printf("DL_DownloadLoop: request terminated with failure: %s\n", downloading_https.getError().c_str());
        return 2;
    }
    // CoD2x: End

    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), 0x004b5ee0);
    return ret;
}


// URL of cod2x.me for the file the server was asked for. Empty if the file is not a zPAM iwd, was already taken
// from there, is being downloaded from there right now, or the player turned the www download off.
static std::string downloading_getFallbackUrl() {
    if (!downloading_url.empty() || !downloading_remoteName[0] || dl_isMotd)
        return "";

    dvar_t* cl_wwwDownload = Dvar_GetDvarByName("cl_wwwDownload");
    if (!cl_wwwDownload || !cl_wwwDownload->value.boolean)
        return "";

    if (std::find(downloading_triedNames.begin(), downloading_triedNames.end(), downloading_remoteName) != downloading_triedNames.end())
        return "";

    std::string url = zpam_getDownloadUrl(downloading_remoteName);
    #if DEBUG
    if (!url.empty() && cl_zpamUrl && cl_zpamUrl->value.string[0])
        url = std::string(cl_zpamUrl->value.string) + "/" + downloading_remoteName;
    #endif
    return url;
}

// Starts the download of the file the server was asked for from cod2x.me, in place of the server.
// redirected: the server sent a www redirect for it and waits for "wwwdl done" or "wwwdl fail".
// Same setup as the www redirect in CL_ParseWWWDownload. Returns false if there is nothing to download from there.
static bool downloading_beginFallback(bool redirected) {
    char tempName[256];

    std::string url = downloading_getFallbackUrl();
    if (url.empty())
        return false;

    downloading_triedNames.push_back(downloading_remoteName);
    downloading_url = url;
    downloading_redirected = redirected;

    snprintf(cl_downloadLocalName, 64, "%s", downloading_localName);
    snprintf(tempName, sizeof(tempName), "%s.tmp", downloading_localName);
    downloading_getOSPath(cl_downloadTempName, tempName);
    remove(cl_downloadTempName);

    snprintf(cl_downloadName, 256, "%s", url.c_str());
    // The size of the redirect is the one of the file of the server, this file can have another one
    legacyHacks->downloadSize = 0;

    Com_Printf("Downloading '%s'\n", cl_downloadName);
    if (!DL_BeginDownload(cl_downloadTempName, cl_downloadName)) {
        downloading_url.clear();
        return false;
    }
    cl_downloadingWWW = 1;
    return true;
}

// Asks the server again for the file, after cod2x.me failed. The file is not taken from cod2x.me a second time,
// so the answer of the server is used: the UDP download, or its error.
static void downloading_askServer() {
    downloading_url.clear();
    cl_downloadingWWW = 0;

    // Call the original function
    const char* localName = downloading_localName;
    const char* remoteName = downloading_remoteName;
    ASM_CALL(RETURN_VOID, 0x0040dde0, 1, EAX(localName), PUSH(remoteName));
}


// Starts the download of a missing file by asking the server for it. Both names point into the download list.
// 0040dde0    int32_t CL_BeginDownload(char* localName @ eax, char* remoteName)
void CL_BeginDownload(const char* localName, const char* remoteName) {
    // CoD2x: the names are needed when the file is taken from cod2x.me after the answer of the server
    if (!NET_CompareAdr(clc_serverAddress, downloading_triedServer)) {
        downloading_triedServer = clc_serverAddress;
        downloading_triedNames.clear();
    }
    // The next file of the list is asked for only after the last one was downloaded
    if (downloading_pending && downloading_remoteName[0])
        downloading_doneNames.push_back(downloading_remoteName);
    downloading_pending = true;

    snprintf(downloading_localName, sizeof(downloading_localName), "%s", localName);
    snprintf(downloading_remoteName, sizeof(downloading_remoteName), "%s", remoteName);
    downloading_url.clear();
    downloading_redirected = false;
    downloading_failedName[0] = '\0';
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040dde0, 1, EAX(localName), PUSH(remoteName));
}

void CL_BeginDownload_Win32(const char* remoteName) {
    const char* localName;
    ASM( movr, localName, "eax" );

    CL_BeginDownload(localName, remoteName);
}


// Fixes the download list "@remote@local@remote@local" that is made after "wwwdl fail". The server answers it with
// the gamestate, so the list is made again from its first file, and two things of the original game go wrong:
//  - The server sends by UDP only the first file it is asked for (client->wwwFallback is used once), every other file
//    gets a redirect again. The failed file is moved to the front.
//  - The files that were downloaded before are in the list again: they are loaded only when the list is finished
//    (FS_Restart in CL_DownloadsComplete). They are removed. With two missing files and a broken sv_wwwBaseURL each of
//    them failed in turn and started the list again, forever.
static void downloading_fixList(char* list, int len) {
    downloading_pending = false;

    // Not after "wwwdl fail": the downloaded files are loaded, one that is in the list has a wrong checksum
    if (!downloading_failedName[0]) {
        downloading_doneNames.clear();
        return;
    }
    if (!list || list[0] != '@')
        return;

    std::string failed, others;
    const char* p = list;
    while (*p == '@') {
        const char* remoteEnd = strchr(p + 1, '@');
        if (!remoteEnd)
            return;
        const char* localEnd = strchr(remoteEnd + 1, '@');
        if (!localEnd)
            localEnd = remoteEnd + strlen(remoteEnd);

        std::string remote(p + 1, remoteEnd);
        std::string pair(p, localEnd);
        if (failed.empty() && Q_stricmp(remote.c_str(), downloading_failedName) == 0)
            failed = pair;
        else if (std::find(downloading_doneNames.begin(), downloading_doneNames.end(), remote) == downloading_doneNames.end())
            others += pair;
        p = localEnd;
    }

    // Without the failed file the list is not changed: an empty one would skip the restart of the file system
    if (!failed.empty())
        snprintf(list, len, "%s%s", failed.c_str(), others.c_str());
}

// Compares the iwd files the server uses with the loaded ones. Returns 1 if some are missing, their names are
// written into neededIwds: with dlstring as the download list "@remote@local@remote@local", otherwise as a text.
// 0043bb00    int32_t FS_CompareIwds(char* neededIwds, int32_t len, int32_t dlstring)
int FS_CompareIwds(char* neededIwds, int len, int dlstring) {
    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), 0x0043bb00, 3, PUSH(neededIwds), PUSH(len), PUSH(dlstring));

    // CoD2x: the list after a failed www download, see downloading_fixList
    if (dlstring)
        downloading_fixList(ret ? neededIwds : NULL, len);
    // CoD2x: End

    return ret;
}


// The server answered "download <remote>" with a UDP block (not with a www redirect). Returns true if the block
// was read here and the original function must not see it:
//  - the first block or the error of a zPAM iwd, it is downloaded from cod2x.me now
//  - a block the server sent before it ran "stopdl"
static bool downloading_parseBlock(msg_t* msg) {
    int16_t block;
    int32_t size = 0;
    uint16_t length = 0;
    int readcount = msg->readcount;

    if (demo_isPlaying || readcount + 2 > msg->cursize)
        return false;
    memcpy(&block, msg->data + readcount, 2);
    readcount += 2;

    if (block == -1)
        return false; // www redirect

    if (block == 0) {
        if (readcount + 4 > msg->cursize)
            return false;
        memcpy(&size, msg->data + readcount, 4);
        readcount += 4;
    }
    bool refused = size < 0;

    // A new connection starts its commands from 0 again
    bool stale = downloading_stopSequence && clc_reliableSequence >= downloading_stopSequence &&
                 clc_reliableAcknowledge < downloading_stopSequence;
    if (!stale) {
        downloading_stopSequence = 0;

        if (block != 0 || cl_downloadingWWW || !cl_downloadTempName[0] || downloading_getFallbackUrl().empty())
            return false;
    }

    // Reads over the block: the error text, or the length and the data
    if (refused) {
        while (readcount < msg->cursize && msg->data[readcount++] != '\0') {}
    } else {
        if (readcount + 2 <= msg->cursize)
            memcpy(&length, msg->data + readcount, 2);
        readcount += 2 + length;
    }
    if (readcount > msg->cursize) {
        msg->overflowed = 1;
        readcount = msg->cursize;
    }
    msg->readcount = readcount;

    if (stale)
        return true;

    if (!refused) {
        CL_AddReliableCommand("stopdl");
        downloading_stopSequence = clc_reliableSequence;
    }

    if (!downloading_beginFallback(false))
        downloading_askServer();
    return true;
}

// Reads svc_download of a message of the server: a www redirect, a block of the UDP download or its error.
// 004140b0    void CL_ParseDownload(struct msg* msg @ esi)
void CL_ParseDownload(msg_t* msg) {
    // CoD2x: a zPAM iwd the server has no www download for is taken from cod2x.me
    if (downloading_parseBlock(msg))
        return;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004140b0, 0, ESI(msg));
}

void CL_ParseDownload_Win32() {
    msg_t* msg;
    ASM( movr, msg, "esi" );

    CL_ParseDownload(msg);
}


// Called every frame while downloading, finishes the file when the download ends.
// 004b5160    void CL_WWWDownload()
void CL_WWWDownload() {
    char ospath[256];

    int ret = DL_DownloadLoop();
    if (ret == 0)
        return;

    if (dl_isMotd) {
        if (ret == 1) {
            // CL_ReadMotd
            ASM_CALL(RETURN_VOID, 0x004b50f0);
        }
        cl_downloadingWWW = 0;
        return;
    }

    if (ret != 1) {
        // CoD2x: the redirect of the server failed, a zPAM iwd is taken from cod2x.me before the server is told
        if (downloading_url.empty() && downloading_beginFallback(true))
            return;

        // cod2x.me failed. After a redirect the original code tells the server, which then sends the file by UDP
        if (!downloading_url.empty()) {
            downloading_url.clear();
            remove(cl_downloadTempName);

            if (!downloading_redirected) {
                Com_Printf("Download failure while getting '%s'\n", cl_downloadName);
                downloading_askServer();
                return;
            }
        }
        // CoD2x: End

        if (cl_wwwDlDisconnected) {
            char* message = va("Download failure while getting '%s'\n", cl_downloadName);
            cl_wwwDlDisconnected = 0;
            CL_ClearStaticDownload();
            Com_Error(ERR_DROP, "%s", message);
            return;
        }

        Com_Printf("Download failure while getting '%s'\n", cl_downloadName);
        CL_AddReliableCommand("wwwdl fail");
        // CoD2x: the server sends the gamestate again, this file must be the first one that is asked for
        snprintf(downloading_failedName, sizeof(downloading_failedName), "%s", downloading_remoteName);
        downloading_pending = false;
        // CoD2x: End
        cl_downloadingWWW = 0;
        return;
    }

    cl_download = 0;

    downloading_getOSPath(ospath, cl_downloadLocalName);

    if (rename(cl_downloadTempName, ospath)) {
        FS_CopyFile(cl_downloadTempName, ospath);
        remove(cl_downloadTempName);
    }

    cl_downloadName[0] = '\0';
    cl_downloadTempName[0] = '\0';
    legacyHacks->downloadName[0] = '\0';

    if (cl_wwwDlDisconnected) {
        if (!autoupdateStarted)
            Cbuf_AddText("reconnect\n");
    }
    // CoD2x: a file from cod2x.me that the server did not redirect: it would drop the client after wwwdl done
    // (SV_WWWDownload_f). CL_DownloadsComplete then sends donedl, which works without a redirect.
    // A redirected one is answered with wwwdl done, the server does not know where the file came from.
    else if (downloading_url.empty() || downloading_redirected) {
    // CoD2x: End
        CL_AddReliableCommand("wwwdl done");
    }

    downloading_url.clear();
    downloading_redirected = false;
    cl_downloadingWWW = 0;
    CL_NextDownload();
}


/**
 * A command of the server was received (CL_ParseCommandString in client_data.cpp).
 * A client that downloads files gets stuck with a black screen when the round restarts meanwhile.
 * Every map_restart changes sv_serverid. The client learns the new one from the systeminfo config string
 * ("d 1 \..\sv_serverid\143\.."), but the commands are executed by cgame, which is not loaded yet. The server
 * ignores every command of a client with the old id (SV_ExecuteClientMessage), also "wwwdl done" and "donedl",
 * so the gamestate never comes. Fix: without cgame take the new id directly from the received command.
 */
void downloading_onServerCommand(const char* command) {
    if (clientState != CLIENT_STATE_CONNECTED || demo_isPlaying || strncmp(command, "d 1 ", 4) != 0)
        return;

    const char* serverId = Info_ValueForKey(command + 4, "sv_serverid");
    if (serverId[0] && atoi(serverId) != cl_serverId) {
        Com_Printf("Server restarted while connecting, server id changed from %d to %d\n", cl_serverId, atoi(serverId));
        cl_serverId = atoi(serverId);
    }
}


/** Called every frame of the client. */
void downloading_frame() {
    // In the game: the server accepted the files, the next connect can take them from cod2x.me again
    if (clientState >= CLIENT_STATE_LOADING && !downloading_triedNames.empty())
        downloading_triedNames.clear();
}


/** Called only once on game start after common inicialization. */
void downloading_init() {
    #if DEBUG
    cl_zpamUrl = Dvar_RegisterString("cl_zpamUrl", "", (dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    #endif

    downloading_screen_init();
}


/** Called when the DLL is unloaded, the thread would continue in the old code. */
void downloading_unload() {
    downloading_cancelHttps();
}


/** Called before the entry point to patch memory for downloading features. */
void downloading_patch() {
    patch_int32(0x0054e90c + 1, (unsigned int)EventListTimerHandler); // push EventListTimerHandler

    downloading_screen_patch();

    patch_call(0x0040f87f, (unsigned int)CL_WWWDownload); // in CL_Frame
    patch_call(0x0040ded6, (unsigned int)CL_BeginDownload_Win32); // in CL_NextDownload
    patch_call(0x00414049, (unsigned int)DL_BeginDownload); // in CL_ParseWWWDownload
    patch_call(0x0041453b, (unsigned int)CL_ParseDownload_Win32); // in CL_ParseServerMessage
    patch_call(0x0040e085, (unsigned int)FS_CompareIwds); // in CL_InitDownloads, the download list

    patch_jump(0x0040cc95, (unsigned int)DL_CancelDownload); // tail call in CL_ClearStaticDownload
    patch_call(0x0040ce58, (unsigned int)DL_CancelDownload); // in CL_Disconnect
    patch_call(0x0040dcee, (unsigned int)DL_CancelDownload); // in CL_DownloadsComplete
    patch_call(0x0040df56, (unsigned int)DL_CancelDownload); // in CL_InitDownloads
    patch_call(0x00413fa7, (unsigned int)DL_CancelDownload); // in CL_ParseWWWDownload
    patch_call(0x0041405f, (unsigned int)DL_CancelDownload); // in CL_ParseWWWDownload
}
