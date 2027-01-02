/*
 * Release notes of the CoD2x versions in the menus. They are written in the GitHub releases, the master server
 * reads them from there. Two menu items (see ownerdraw.cpp), both markdown texts with links, scrolled when they are
 * higher than the item (ownerdraw_text_md.cpp). No background, the menu draws its own.
 *
 *   ownerdraw 402   Changes of the available update, for the update dialog (ui_mp/auto_update.menu): the lines
 *                   of "update.changeList" in the response of the update check (POST /api/updater/check, see
 *                   shared/updater_https.cpp), the updater gives them to ownerdraw_release_notes_setChangeList.
 *
 *   ownerdraw 403   Release notes of all versions, for the versions dialog (menu "cod2x_versions" in
 *                   ui_mp/auto_update.menu, opened by a click on the version in the main menu): the installed
 *                   version first, then the other ones from the newest. They are downloaded from the master
 *                   server while the dialog is open (GET /api/updater/versions). The versions the player can install
 *                   are in the same response ("downloadUrl"), they are given to version_select.cpp.
 *
 * The texts are too long for the value of a dvar (1023 characters), so they are not drawn by the markdown text
 * item (ownerdraw_text_md.cpp).
 */

#include "../shared/http_client.h" // has to be first, winsock2.h before windows.h

#include "ownerdraw_release_notes.h"

#include "shared.h"
#include "version_select.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_shared.h"
#include "../shared/json.h"
#include "../shared/version.h"
#include "ownerdraw_text_md.h"


#define RELEASENOTES_TIMEOUT        10000               // ms, download of the release notes
#define RELEASENOTES_KEEP           (10 * 60 * 1000)    // ms the downloaded release notes are used before they are downloaded again
#define RELEASENOTES_RETRY          (15 * 1000)         // ms after a failed download before the next one
#define RELEASENOTES_MAX_VERSIONS   200                 // versions read from the response

static textMd_t ownerdraw_release_notes_changes;     // changes of the available update
static textMd_t ownerdraw_release_notes_versions;    // release notes of all versions

// Download of the release notes of all versions
static struct {
    HttpClient* client = NULL;
    bool loading = false;
    bool loaded = false;                    // the notes were downloaded (they stay when a newer download fails)
    uint64_t nextTime = 0;                  // time of the next download, when the dialog is open
} ownerdraw_release_notes_load;

// Debug builds: asked instead of the master server, without a certificate check; the DLL of a chosen version can be
// on a http server then (tests/test_version_select.py)
#if DEBUG
static dvar_t* cl_versionsUrl = NULL;
#endif

std::string ownerdraw_release_notes_getTestUrl()
{
    #if DEBUG
    if (cl_versionsUrl)
        return cl_versionsUrl->value.string;
    #endif
    return "";
}


/**
 * Sets the changes of the available update shown in the update dialog: the lines the master server sent with the
 * update check - the markdown of the release notes of all versions up to the available one, newest first.
 * Called by the updater on the main thread, with no lines when they are not known.
 */
void ownerdraw_release_notes_setChangeList(const std::vector<std::string>& lines)
{
    std::string text;
    for (const std::string& line : lines)
        text += line + "\n";

    if (text.find_first_not_of(" \t\r\n") == std::string::npos)
        text = "*The list of changes is not available.*";

    ownerdraw_text_md_setText(&ownerdraw_release_notes_changes, text);
}

/** Draws the changes of the available update. */
void ownerdraw_release_notes_drawChanges(const ownerDraw_t& draw)
{
    ownerdraw_text_md_draw(&ownerdraw_release_notes_changes, draw);
}

// Day of a release for the player, "" when it is not known
static std::string ownerdraw_release_notes_day(const std::string& publishedAt)
{
    char day[64];
    return publishedAt.empty() ? "" : time_iso8601_to_local(publishedAt.c_str(), false, day, sizeof(day));
}

// Markdown of the notes of a version: heading with the version and what it is for the player, day of the release, notes
static std::string ownerdraw_release_notes_versionText(const std::string& version, const std::string& day, const std::string& notes, const char* label)
{
    std::string text = "### CoD2x " + markdown_oneLine(version);
    if (label[0])
        text += std::string("   *") + label + "*";
    text += "\n";
    if (!day.empty())
        text += "*" + day + "*\n";
    text += "\n" + (notes.empty() ? std::string("*No release notes.*") : notes) + "\n\n";
    return text;
}

// The response of the master server with the release notes: { versions: [{ version, publishedAt, notes, downloadUrl? }] },
// newest first
static bool ownerdraw_release_notes_setVersions(const char* json)
{
    if (mg_json_get_tok(mg_str(json), "$.versions").buf == NULL)
        return false;

    std::string installed, others;
    std::vector<versionSelect_t> versions; // the ones that can be installed and the installed one
    for (int i = 0; i < RELEASENOTES_MAX_VERSIONS; i++) {
        std::string path = "$.versions[" + std::to_string(i) + "]";
        if (mg_json_get_tok(mg_str(json), path.c_str()).buf == NULL)
            break;

        std::string version = json_get_string(json, (path + ".version").c_str());
        std::string day = ownerdraw_release_notes_day(json_get_string(json, (path + ".publishedAt").c_str()));
        std::string notes = json_get_string(json, (path + ".notes").c_str());
        std::string url = json_get_string(json, (path + ".downloadUrl").c_str());
        if (version.empty())
            continue;

        int compared = version_compare(version.c_str(), APP_VERSION);
        if (compared == 0) {
            installed = ownerdraw_release_notes_versionText(version, day, notes, "installed");
            versions.push_back({ version, day, "" });
            continue;
        }
        if (!url.empty())
            versions.push_back({ version, day, url });

        // The notes of a test version: for the players of a test version, for the others only when they can install it
        if (APP_VERSION_IS_TEST || !url.empty() || version.find("-test") == std::string::npos) {
            if (!others.empty())
                others += "---\n";
            others += ownerdraw_release_notes_versionText(version, day, notes, compared > 0 ? "newer" : "");
        }
    }

    // The installed version first, also when it has no release (a build that is not released yet)
    if (installed.empty())
        installed = ownerdraw_release_notes_versionText(APP_VERSION, "", "*This version is not released yet, it has no release notes.*", "installed");

    ownerdraw_text_md_setText(&ownerdraw_release_notes_versions, installed + (others.empty() ? "" : "---\n" + others));
    version_select_setVersions(versions);
    return true;
}

// The download of the release notes has finished
static void ownerdraw_release_notes_downloaded(bool ok, const std::string& body)
{
    auto& load = ownerdraw_release_notes_load;
    if (!load.loading)
        return; // the client can report an error after the response
    load.loading = false;

    if (ok && ownerdraw_release_notes_setVersions(body.c_str())) {
        load.loaded = true;
        load.nextTime = ticks_ms() + RELEASENOTES_KEEP;
        return;
    }

    // The notes downloaded before stay
    load.nextTime = ticks_ms() + RELEASENOTES_RETRY;
    if (!load.loaded)
        ownerdraw_text_md_setText(&ownerdraw_release_notes_versions, "*The release notes could not be downloaded.*\n\nThey are also on [github.com/callofduty2x/CoD2x/releases](https://github.com/callofduty2x/CoD2x/releases).");
}

// Downloads the release notes when they are not known or old
static void ownerdraw_release_notes_download()
{
    auto& load = ownerdraw_release_notes_load;
    if (load.loading || ticks_ms() < load.nextTime)
        return;

    std::string testUrl = ownerdraw_release_notes_getTestUrl();
    if (!load.client)
        load.client = new HttpClient();
    load.client->verifyTls = testUrl.empty();
    load.loading = true;
    if (!load.loaded)
        ownerdraw_text_md_setText(&ownerdraw_release_notes_versions, "*Loading the release notes...*");

    load.client->get(
        testUrl.empty() ? SERVER_VERSIONS_HTTPS_URL : testUrl.c_str(),
        [](const HttpClient::Response& res) {
            if (res.status != 200)
                Com_DPrintf("Release notes: status %d\n", res.status);
            ownerdraw_release_notes_downloaded(res.status == 200, res.body);
        },
        [](const std::string& error) {
            Com_DPrintf("Release notes: %s\n", error.c_str());
            ownerdraw_release_notes_downloaded(false, std::string());
        },
        RELEASENOTES_TIMEOUT
    );
}



/** Draws the release notes of all versions. They are downloaded while the dialog is drawn. */
void ownerdraw_release_notes_drawVersions(const ownerDraw_t& draw)
{
    ownerdraw_release_notes_download();
    ownerdraw_text_md_draw(&ownerdraw_release_notes_versions, draw);
}

/** Key of the menu that gets the keys, pressed (down) or released. Returns true if one of the texts used it. */
bool ownerdraw_release_notes_handleKey(menuDef_t* menu, int key, int down)
{
    bool used = ownerdraw_text_md_handleKey(&ownerdraw_release_notes_changes, menu, key, down);
    used |= ownerdraw_text_md_handleKey(&ownerdraw_release_notes_versions, menu, key, down);
    return used;
}



/** Called every frame on frame start. */
void ownerdraw_release_notes_frame() {
    if (ownerdraw_release_notes_load.loading)
        ownerdraw_release_notes_load.client->poll();
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void ownerdraw_release_notes_init() {
    #if DEBUG
    cl_versionsUrl = Dvar_RegisterString("cl_versionsUrl", "", (dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    #endif

    // Texts of CoD2x from the master server (for their pictures, see ownerdraw_web_image_get)
    ownerdraw_release_notes_changes.trusted = true;
    ownerdraw_release_notes_versions.trusted = true;

    // Until the updater knows them
    ownerdraw_release_notes_setChangeList(std::vector<std::string>());
}
