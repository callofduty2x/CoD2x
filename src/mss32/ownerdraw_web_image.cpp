/*
 * Pictures from the web in the menus. This module has two parts:
 *
 *   - The pictures themselves (ownerdraw_web_image_*): downloaded, kept in memory and given by their url. Also used by the
 *     markdown texts (ownerdraw_text_md.cpp).
 *
 *   - The menu item with a picture from the web (ownerdraw 502, see ownerdraw.cpp), for the menus of mods (also
 *     HUD menus).
 *
 * A picture is an uncompressed 24 / 32 bit BMP file (picture.cpp). It is downloaded once, kept in memory (never
 * saved to the disk) and drawn from a texture. The pictures used the longest time ago make room for new ones,
 * by their number and by the memory of their pixels. A failed download is tried again later.
 *
 * Who asks for the picture decides what can be downloaded:
 *   - trusted (the content of the CoD2x master server): any http(s) url
 *   - not trusted (a menu of a mod, the url comes from a server): what a web browser loads for a web page - a
 *     http(s) url without a user name and with a port of the web (HttpClient::is_public_url), of a host that does
 *     not resolve to the computer of the player or to its local network (HttpClient::publicOnly). A server must
 *     not be able to send requests to the devices around the player (router, ...).
 *
 * The request is a plain GET without cookies or other data of the player and the mod can not read the response.
 * Redirects are followed, every one has to pass the same checks as the url. The player can not turn the pictures
 * off, a mod can count on them.
 *
 * Debug builds: a url without http(s):// is a file on the disk, relative to the game folder (bin/windows).
 *
 *
 * Menu item (ownerdraw 502)
 *
 * The url is the value of the dvar of the item, the picture is fitted into the rect of the item and keeps its ratio:
 *
 *       itemDef {
 *           ownerdraw   502
 *           dvar        "ui_my_picture"
 *           rect        20 20 128 64
 *           visible     1
 *           decoration
 *       }
 *
 * The url is set by the script of the mod:   self setClientCvar("ui_my_picture", "https://example.com/picture.bmp");
 * or by the menu:                            onOpen { setdvar ui_my_picture "https://example.com/picture.bmp"; }
 * Nothing is drawn until the picture is downloaded, or when the download fails. The url is not trusted (see above).
 */

#include "../shared/http_client.h" // has to be first, winsock2.h before windows.h

#include "ownerdraw_web_image.h"

#include <map>
#include <memory>
#include <string>

#include "shared.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_shared.h"
#include "../shared/files.h"
#include "drawing.h"


// ======================================================================================================
// Pictures from the web
// ======================================================================================================

#define WEBIMAGE_TIMEOUT_MS         15000               // of one request
#define WEBIMAGE_MAX_REDIRECTS      5                   // redirects followed from the url to the picture
#define WEBIMAGE_MAX_FILE_SIZE      (2560 * 1024)       // the HTTP client keeps the whole response in memory, at most MG_MAX_RECV_SIZE (3 MB)
#define WEBIMAGE_MAX_IMAGES         32                  // pictures kept in memory
#define WEBIMAGE_MAX_PIXEL_BYTES    (48 * 1024 * 1024)  // ... and the memory of their pixels (the texture takes the same again)
#define WEBIMAGE_KEEP_MS            5000                // a picture used in this time is not replaced by a new one
#define WEBIMAGE_RETRY_MS           (60 * 1000)         // a failed download is tried again after this time

struct webimage_t {
    picture_t* picture = nullptr;   // NULL while it is downloaded, or when the download failed
    bool loading = false;
    bool publicUrl = false;         // a request that is not trusted asked for it: the url was checked, the host is checked by the download
    uint64_t lastUsed = 0;
    uint64_t retryTime = 0;         // when a failed download is started again, 0 = never (the file is not a picture)
};

static HttpClient* ownerdraw_web_image_httpClient = nullptr;
static int ownerdraw_web_image_requests = 0;           // downloads in progress (one with its redirects)
static std::map<std::string, webimage_t, std::less<>> ownerdraw_web_image_all; // by the url


// Starts with http:// or https://
static bool ownerdraw_web_image_isHttpUrl(const char* url)
{
    return I_strnicmp(url, "http://", 7) == 0 || I_strnicmp(url, "https://", 8) == 0;
}

/**
 * True for a valid http(s) url - of a picture, or of a web page that can be given to the web browser.
 */
bool ownerdraw_web_image_isWebUrl(const char* url)
{
    return ownerdraw_web_image_isHttpUrl(url) && HttpClient::is_valid_url(url);
}

// Memory of the pixels of the loaded pictures
static size_t ownerdraw_web_image_getPixelBytes()
{
    size_t bytes = 0;
    for (const auto& entry : ownerdraw_web_image_all) {
        if (entry.second.picture)
            bytes += (size_t)entry.second.picture->width * entry.second.picture->height * 4;
    }
    return bytes;
}

// Frees the pictures used the longest time ago until there is room for one more. False if there is none.
static bool ownerdraw_web_image_makeRoom(uint64_t now)
{
    while (ownerdraw_web_image_all.size() >= WEBIMAGE_MAX_IMAGES || ownerdraw_web_image_getPixelBytes() > WEBIMAGE_MAX_PIXEL_BYTES) {
        auto oldest = ownerdraw_web_image_all.end();
        for (auto i = ownerdraw_web_image_all.begin(); i != ownerdraw_web_image_all.end(); ++i) {
            if (i->second.loading || now - i->second.lastUsed < WEBIMAGE_KEEP_MS)
                continue;
            if (oldest == ownerdraw_web_image_all.end() || i->second.lastUsed < oldest->second.lastUsed)
                oldest = i;
        }
        if (oldest == ownerdraw_web_image_all.end())
            return false;
        picture_free(oldest->second.picture);
        ownerdraw_web_image_all.erase(oldest);
    }
    return true;
}

// The download of the picture has finished
static void ownerdraw_web_image_loaded(const std::string& url, bool ok, const std::string& data)
{
    auto it = ownerdraw_web_image_all.find(url);
    if (it == ownerdraw_web_image_all.end())
        return;
    webimage_t& image = it->second;
    image.loading = false;

    if (!ok) {
        image.retryTime = ticks_ms() + WEBIMAGE_RETRY_MS;
        return;
    }

    image.retryTime = 0;
    image.picture = picture_loadBmp((const uint8_t*)data.data(), data.size());
    if (!image.picture)
        Com_DPrintf("Web image: '%s' is not an uncompressed 24 / 32 bit BMP\n", url.c_str());
}

// Url a redirect leads to: the Location header of the response, a whole url or relative to the url of the request.
// Empty when the response is not a redirect.
static std::string ownerdraw_web_image_getRedirectUrl(const std::string& url, const HttpClient::Response& res)
{
    if (res.status != 301 && res.status != 302 && res.status != 303 && res.status != 307 && res.status != 308)
        return std::string();

    std::string location;
    for (const auto& header : res.headers) {
        if (mg_strcasecmp(mg_str(header.first.c_str()), mg_str("Location")) == 0)
            location = header.second;
    }
    location = location.substr(0, location.find('#')); // the part for the web browser is not sent
    if (location.empty())
        return std::string();

    // http://host[:port] and the path of the request, without the query
    size_t hostStart = url.find("://") + 3;
    size_t originEnd = url.find_first_of("/?#", hostStart);
    std::string origin = url.substr(0, originEnd);
    std::string path = originEnd == std::string::npos || url[originEnd] != '/' ? "/" : url.substr(originEnd, url.find_first_of("?#", originEnd) - originEnd);

    if (location.compare(0, 2, "//") == 0)
        return url.substr(0, hostStart - 2) + location;         // other host, the same scheme
    if (location[0] == '/')
        return origin + location;                               // path of the same host
    if (HttpClient::is_valid_url(location.c_str()))
        return location;                                        // whole url
    return origin + path.substr(0, path.rfind('/') + 1) + location; // relative to the folder of the request
}

// Requests the picture of 'url' from 'address': the url itself, or where the redirects of it lead. A redirect has
// to pass the same checks as the url. ownerdraw_web_image_loaded is called once, from ownerdraw_web_image_frame.
static void ownerdraw_web_image_request(const std::string& url, const std::string& address, bool publicOnly, int redirects)
{
    // The client can report an error after the response, the request is finished once
    auto finished = std::make_shared<bool>(false);
    auto finish = [url, finished](bool ok, const std::string& data) {
        if (*finished)
            return;
        *finished = true;
        ownerdraw_web_image_requests--;
        ownerdraw_web_image_loaded(url, ok, data);
    };

    ownerdraw_web_image_httpClient->publicOnly = publicOnly;
    ownerdraw_web_image_httpClient->get(
        address.c_str(),
        [url, address, publicOnly, redirects, finished, finish](const HttpClient::Response& res) {
            std::string redirectUrl = ownerdraw_web_image_getRedirectUrl(address, res);
            if (!redirectUrl.empty() && !*finished) {
                bool allowed = redirects < WEBIMAGE_MAX_REDIRECTS && ownerdraw_web_image_isWebUrl(redirectUrl.c_str())
                    && (!publicOnly || HttpClient::is_public_url(redirectUrl.c_str()));
                if (allowed) {
                    // The next request takes the place of this one
                    *finished = true;
                    ownerdraw_web_image_request(url, redirectUrl, publicOnly, redirects + 1);
                    return;
                }
                Com_DPrintf("Web image: %s, redirect to '%s' is not allowed\n", url.c_str(), redirectUrl.c_str());
            }

            bool ok = res.status == 200 && res.body.size() <= WEBIMAGE_MAX_FILE_SIZE;
            if (!ok)
                Com_DPrintf("Web image: %s failed, status %d, %u bytes\n", address.c_str(), res.status, (unsigned int)res.body.size());
            finish(ok, res.body);
        },
        [address, finish](const std::string& error) {
            Com_DPrintf("Web image: %s failed, %s\n", address.c_str(), error.c_str());
            finish(false, std::string());
        },
        WEBIMAGE_TIMEOUT_MS
    );
}

// Starts the download of the picture, ownerdraw_web_image_loaded is called once from ownerdraw_web_image_frame (for a file at once).
// publicOnly: the url is not trusted, a host of the local network is refused.
static void ownerdraw_web_image_download(const std::string& url, bool publicOnly)
{
    if (!ownerdraw_web_image_isHttpUrl(url.c_str())) {
        std::string data;
        bool ok = false;

        #if DEBUG
        ok = files_read(url.c_str(), WEBIMAGE_MAX_FILE_SIZE, &data);
        if (!ok)
            Com_Printf("^3Web image: failed to read the file '%s'\n", url.c_str());
        #endif

        ownerdraw_web_image_loaded(url, ok, data);
        return;
    }

    if (!ownerdraw_web_image_httpClient)
        ownerdraw_web_image_httpClient = new HttpClient();

    ownerdraw_web_image_requests++;
    ownerdraw_web_image_request(url, url, publicOnly, 0);
}

/**
 * Returns the picture of the url. The first call starts the download, NULL is returned until it is finished,
 * when it failed and when the url is not allowed. See the top of the file for 'trusted'.
 */
picture_t* ownerdraw_web_image_get(const char* url, bool trusted)
{
    if (!url || !url[0])
        return NULL;

    uint64_t now = ticks_ms();

    auto it = ownerdraw_web_image_all.find(url);
    if (it == ownerdraw_web_image_all.end()) {
        // Debug builds: a file on the disk
        if (!trusted && !HttpClient::is_public_url(url) && !(DEBUG && !ownerdraw_web_image_isHttpUrl(url)))
            return NULL;
        if (!ownerdraw_web_image_makeRoom(now))
            return NULL;

        it = ownerdraw_web_image_all.emplace(url, webimage_t()).first;
        it->second.publicUrl = !trusted;
        it->second.retryTime = now;
    }
    webimage_t& image = it->second;

    // Known only from a trusted request: the url was not checked, and neither was the host of a picture that is
    // already downloaded or on its way - that one is thrown away and downloaded again
    if (!trusted && !image.publicUrl) {
        if (!HttpClient::is_public_url(url) || image.loading)
            return NULL;
        image.publicUrl = true;
        if (image.picture) {
            picture_free(image.picture);
            image.picture = nullptr;
            image.retryTime = now;
        }
    }

    image.lastUsed = now;

    if (!image.picture && !image.loading && image.retryTime != 0 && now >= image.retryTime) {
        image.loading = true;
        image.retryTime = 0;
        ownerdraw_web_image_download(it->first, image.publicUrl); // a file (debug builds) is loaded at once
    }
    return image.picture;
}

/**
 * Keeps a picture of a trusted url that was downloaded by someone else - the update check downloads the pictures of
 * the content of the main menu (updater.cpp) - as if it was downloaded here. Nothing is changed for a url that is
 * already downloaded or on its way.
 */
void ownerdraw_web_image_add(const char* url, const std::string& data)
{
    if (!url || !url[0] || data.empty())
        return;

    uint64_t now = ticks_ms();

    auto it = ownerdraw_web_image_all.find(url);
    if (it == ownerdraw_web_image_all.end()) {
        if (!ownerdraw_web_image_makeRoom(now))
            return;
        it = ownerdraw_web_image_all.emplace(url, webimage_t()).first;
        it->second.publicUrl = false;
    }
    webimage_t& image = it->second;
    if (image.picture || image.loading)
        return;

    image.lastUsed = now;
    image.loading = true;
    ownerdraw_web_image_loaded(it->first, true, data);
}


// ======================================================================================================
// Menu item with a picture from the web (ownerdraw 502)
// ======================================================================================================

/** Draws the picture of the url in the dvar of the menu item, fitted into the rectangle of the item. */
void ownerdraw_web_image_draw(const ownerDraw_t& draw)
{
    if (!draw.item || draw.w <= 0.0f || draw.h <= 0.0f)
        return;

    const char* dvarName = draw.item->dvar;
    if (!dvarName || !dvarName[0])
        return;

    // The url comes from a mod
    picture_t* picture = ownerdraw_web_image_get(Dvar_GetString(dvarName), false);
    if (!picture)
        return;

    // Fit into the rectangle, keep the ratio, centered
    float scaleX = draw.w / (float)picture->width;
    float scaleY = draw.h / (float)picture->height;
    float scale = scaleX < scaleY ? scaleX : scaleY;
    float drawWidth = (float)picture->width * scale;
    float drawHeight = (float)picture->height * scale;

    picture_draw(picture, draw.x + (draw.w - drawWidth) * 0.5f, draw.y + (draw.h - drawHeight) * 0.5f, drawWidth, drawHeight, draw.horzAlign, draw.vertAlign);
}



/** Called every frame on frame start. */
void ownerdraw_web_image_frame()
{
    if (ownerdraw_web_image_httpClient && ownerdraw_web_image_requests > 0)
        ownerdraw_web_image_httpClient->poll();
}
