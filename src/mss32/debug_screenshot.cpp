#include "debug_screenshot.h"

/**
 * Debug-only console command for automated tests (debug builds, client only), like the commands of debug_input.cpp:
 *
 *   debug_screenshot <file.bmp>      saves the next rendered frame (with the HUD) as a 24-bit BMP, path relative to the game folder;
 *                                    read from the back buffer, so it works while the window is in the background (the game's
 *                                    screenshot / screenshotJPEG are black then). Prints "debug_screenshot: wrote <file>" when the
 *                                    file is written (next frame). With developer 1 / 2 the debug lines and texts of the game
 *                                    (CL_AddDebugLine, CL_AddDebugString) are in it too.
 *
 * The command (main thread) stores the request, the end frame callback (frontend) turns it into the last render command of the
 * frame - after the HUD - with the path in the command data, the backend (render thread) runs the command and writes the file,
 * the next debug_screenshot_frame (main thread) prints the result.
 */

#if DEBUG

#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared.h"
#include "renderer.h"
#include "debug_pipe.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_file.h"

// Data of the render command
struct debug_screenshot_cmdData_t {
    char path[MAX_OSPATH];
};

static int debug_screenshot_cmdType = -1;
static char debug_screenshot_request[MAX_OSPATH];       // main thread: path of the requested screenshot, "" = none
static char debug_screenshot_resultPath[MAX_OSPATH];    // backend -> main thread: path of the written / failed screenshot
static char debug_screenshot_resultError[128];          // backend -> main thread: why it failed
static volatile LONG debug_screenshot_result = 0;       // backend -> main thread: 1 = written, -1 = failed, 0 = nothing new
static dvar_t* debug_screenshot_developer = NULL;       // dvar developer: the game draws its debug lines and texts only with 1 / 2

/** Prints the error and makes the reply of the pipe request an error. */
static void debug_screenshot_error(const char* msg) {
    Com_Printf("^1%s\n", msg);
    debug_pipe_commandError(msg);
}

/** Writes the surface (X8R8G8B8 / A8R8G8B8 in system memory) as a bottom-up 24-bit BMP. Backend. */
static bool debug_screenshot_writeBmp(const char* path, IDirect3DSurface9* surface, UINT width, UINT height) {
    D3DLOCKED_RECT rect;
    if (FAILED(surface->LockRect(&rect, NULL, D3DLOCK_READONLY))) {
        snprintf(debug_screenshot_resultError, sizeof(debug_screenshot_resultError), "LockRect failed");
        return false;
    }
    UINT rowSize = (width * 3 + 3) & ~3u;
    uint8_t* row = (uint8_t*)calloc(1, rowSize);
    FILE* f = row ? fopen(path, "wb") : NULL;
    if (!f) {
        free(row);
        surface->UnlockRect();
        snprintf(debug_screenshot_resultError, sizeof(debug_screenshot_resultError), row ? "can not open the file" : "out of memory");
        return false;
    }

    uint32_t dataSize = rowSize * height;
    uint8_t header[54] = { 'B', 'M' };
    *(uint32_t*)(header + 2) = 54 + dataSize;   // file size
    *(uint32_t*)(header + 10) = 54;             // offset of the pixels
    *(uint32_t*)(header + 14) = 40;             // BITMAPINFOHEADER
    *(int32_t*)(header + 18) = (int32_t)width;
    *(int32_t*)(header + 22) = (int32_t)height; // bottom-up
    *(uint16_t*)(header + 26) = 1;              // planes
    *(uint16_t*)(header + 28) = 24;             // bits per pixel
    *(uint32_t*)(header + 34) = dataSize;
    fwrite(header, sizeof(header), 1, f);

    for (int y = (int)height - 1; y >= 0; y--) {
        const uint8_t* src = (const uint8_t*)rect.pBits + y * rect.Pitch;
        for (UINT x = 0; x < width; x++) {
            row[x * 3 + 0] = src[x * 4 + 0];    // B
            row[x * 3 + 1] = src[x * 4 + 1];    // G
            row[x * 3 + 2] = src[x * 4 + 2];    // R
        }
        fwrite(row, rowSize, 1, f);
    }
    free(row);
    fclose(f);
    surface->UnlockRect();
    return true;
}

/** Backend (render thread): the frame is drawn, copies the back buffer to system memory and writes it. */
static void debug_screenshot_cmd(const void* data) {
    const debug_screenshot_cmdData_t* cmd = (const debug_screenshot_cmdData_t*)data;
    IDirect3DDevice9* device = d3d9_device;
    IDirect3DSurface9* back = NULL;
    IDirect3DSurface9* resolved = NULL;
    IDirect3DSurface9* memory = NULL;
    bool ok = false;
    debug_screenshot_resultError[0] = '\0';

    // The debug drawings (debug lines and texts of the game, developer 1 / 2) are drawn after all the render commands, so
    // after this one: they are drawn now to be in the screenshot (and once more by the game)
    if (backEnd.viewParms && debug_screenshot_developer && debug_screenshot_developer->value.integer) {
        renderer_flushTess();
        RB_DrawDebug(backEnd.viewParms);
    }

    D3DSURFACE_DESC desc;
    if (!device || FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || !back || FAILED(back->GetDesc(&desc))) {
        snprintf(debug_screenshot_resultError, sizeof(debug_screenshot_resultError), "no back buffer");
    } else if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8) {
        snprintf(debug_screenshot_resultError, sizeof(debug_screenshot_resultError), "unsupported back buffer format %d", (int)desc.Format);
    } else {
        // A multisampled back buffer can not be read, it is resolved into a plain render target first
        IDirect3DSurface9* source = back;
        if (desc.MultiSampleType != D3DMULTISAMPLE_NONE) {
            if (SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &resolved, NULL)) &&
                SUCCEEDED(device->StretchRect(back, NULL, resolved, NULL, D3DTEXF_NONE)))
                source = resolved;
            else
                source = NULL;
        }
        if (!source)
            snprintf(debug_screenshot_resultError, sizeof(debug_screenshot_resultError), "can not resolve the multisampled back buffer");
        else if (FAILED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &memory, NULL)) ||
                 FAILED(device->GetRenderTargetData(source, memory)))
            snprintf(debug_screenshot_resultError, sizeof(debug_screenshot_resultError), "can not read the back buffer");
        else
            ok = debug_screenshot_writeBmp(cmd->path, memory, desc.Width, desc.Height);
    }

    if (memory) memory->Release();
    if (resolved) resolved->Release();
    if (back) back->Release();
    Q_strncpyz(debug_screenshot_resultPath, cmd->path, sizeof(debug_screenshot_resultPath));
    InterlockedExchange(&debug_screenshot_result, ok ? 1 : -1);
}

/** End of the frame (frontend): the requested screenshot becomes the last render command of the frame, after the HUD. */
static void debug_screenshot_endFrame() {
    if (!debug_screenshot_request[0] || debug_screenshot_cmdType < 0)
        return;
    debug_screenshot_cmdData_t* cmd = (debug_screenshot_cmdData_t*)renderer_addCmd(debug_screenshot_cmdType, sizeof(debug_screenshot_cmdData_t));
    if (!cmd)
        return;     // no space in the command list, the next frame
    Q_strncpyz(cmd->path, debug_screenshot_request, sizeof(cmd->path));
    debug_screenshot_request[0] = '\0';
}

/** debug_screenshot <file.bmp> */
static void debug_screenshot_cmdScreenshot() {
    if (Cmd_Argc() < 2) {
        debug_screenshot_error("usage: debug_screenshot <file.bmp> (relative to the game folder)");
        return;
    }
    const char* path = Cmd_Argv(1);
    size_t length = strlen(path);
    if (length < 5 || length >= MAX_OSPATH || _stricmp(path + length - 4, ".bmp") != 0 || strstr(path, "..") || strchr(path, ':') ||
        path[0] == '/' || path[0] == '\\') {
        debug_screenshot_error("the file must be a relative path of a .bmp file (no '..', no drive)");
        return;
    }
    if (!renderer_cmdsAvailable()) {
        debug_screenshot_error("the renderer is not running");
        return;
    }
    Q_strncpyz(debug_screenshot_request, path, sizeof(debug_screenshot_request));
    Com_Printf("debug_screenshot: %s requested\n", path);
}


/** Called every frame on frame start (client only). Prints the result of the screenshot written by the backend. */
void debug_screenshot_frame() {
    LONG result = InterlockedExchange(&debug_screenshot_result, 0);
    if (result > 0)
        Com_Printf("debug_screenshot: wrote %s\n", debug_screenshot_resultPath);
    else if (result < 0)
        Com_Printf("^1debug_screenshot: failed %s: %s\n", debug_screenshot_resultPath, debug_screenshot_resultError);
}

/** Called before hot reload. */
void debug_screenshot_unload() {
    Cmd_RemoveCommand("debug_screenshot");
}

/** Called once on client start (and after hot reload). */
void debug_screenshot_init() {
    Cmd_AddCommand("debug_screenshot", debug_screenshot_cmdScreenshot);
    debug_screenshot_developer = Dvar_GetDvarByName("developer");
    debug_screenshot_cmdType = renderer_registerCmd(debug_screenshot_cmd);
    renderer_addEndFrameCallback(debug_screenshot_endFrame);
}

#else

// Release build: no debug_screenshot command
void debug_screenshot_frame() {}
void debug_screenshot_unload() {}
void debug_screenshot_init() {}

#endif
