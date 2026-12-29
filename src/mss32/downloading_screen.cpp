#include "downloading_internal.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "shared.h"
#include "drawing.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_shared.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_menu.h"


// The download screen (UI_DisplayDownloadInfo, called by UI_DrawConnectScreen) reads the running download from
// legacyHacks: size, bytes received, start time, name. CL_BeginDownload sets the start time when the server is asked
// for the file, CoD2x sets it again when a www download starts (DL_BeginDownload in downloading.cpp).
// The function is reimplemented with its bugs fixed: the percent above 21.47 MB, the time left of big files, the
// sizes above 1 GB, the transfer rate.


// Time left: the estimates of the last 80 frames (tleEstimates), their average is shown
#define ESTIMATES             80
// legacyHacks->downloadTime of the download the estimates belong to
static int downloading_screen_estimatesTime = 0;

#if DEBUG
// Debug builds: the texts of the download screen are printed into the console twice a second (tests/test_download.py)
static dvar_t* cl_downloadScreenPrint = NULL;
#endif


/** Debug builds: prints the texts of the screen for a test. percent below 0: the size is not known. */
static void downloading_screen_print(const char* downloadName, int percent, const char* timeLeft, const char* rate, const char* copied) {
    #if DEBUG
    static int printTime = 0;
    if (!cl_downloadScreenPrint || !cl_downloadScreenPrint->value.boolean || abs(ui_displayContext->realTime - printTime) < 500)
        return;
    printTime = ui_displayContext->realTime;

    char name[256];
    if (percent >= 0)
        snprintf(name, sizeof(name), "%s (%d%%)", downloadName, percent);
    else
        snprintf(name, sizeof(name), "%s", downloadName);
    Com_Printf("Download screen: %s | time left: %s | rate: %s | %s\n", name, timeLeft[0] ? timeLeft : "estimating", rate, copied);
    #endif
}


// Writes a size in bytes as a text into buf: "512 bytes", "100 KB", "21.47 MB", "1.25 GB" (localized units).
// The name is the one of Enemy Territory.
// 00538830    void UI_ReadableSize(int32_t bufsize @ eax, char* buf @ ecx, int32_t value @ ebx)
static void UI_ReadableSize(char* buf, int bufsize, int value) {
    if (value > 1024 * 1024 * 1024) { // gigs
        snprintf(buf, bufsize, "%d", value / (1024 * 1024 * 1024));
        // CoD2x: the hundredths overflowed 32 bits above 1 GB ((value % 1 GB) * 100)
        //snprintf(buf + strlen(buf), bufsize - strlen(buf), ".%02d %s", (value % (1024 * 1024 * 1024)) * 100 / (1024 * 1024 * 1024), UI_SafeTranslateString("EXE_GIGABYTE"));
        snprintf(buf + strlen(buf), bufsize - strlen(buf), ".%02d %s",
            (int)((int64_t)(value % (1024 * 1024 * 1024)) * 100 / (1024 * 1024 * 1024)), UI_SafeTranslateString("EXE_GIGABYTE"));
        // CoD2x: End
    } else if (value > 1024 * 1024) { // megs
        snprintf(buf, bufsize, "%d", value / (1024 * 1024));
        snprintf(buf + strlen(buf), bufsize - strlen(buf), ".%02d %s",
            (value % (1024 * 1024)) * 100 / (1024 * 1024), UI_SafeTranslateString("EXE_MEGABYTE"));
    } else if (value > 1024) { // kilos
        snprintf(buf, bufsize, "%d %s", value / 1024, UI_SafeTranslateString("EXE_KILOBYTE"));
    } else { // bytes
        snprintf(buf, bufsize, "%d %s", value, UI_SafeTranslateString("EXE_BYTES"));
    }
}

// Draws the download of a file on the connect screen: the progress bar, the name of the file with the percent,
// the estimated time left, the transfer rate and "(1.50 MB of 169.84 MB copied)". Reads the download from
// legacyHacks, the time left and the rate are known 4 KB and one second after the download started.
// 00538af0    void UI_DisplayDownloadInfo(void* font @ eax, char* downloadName, float centerPoint, float yStart, float scale)
void UI_DisplayDownloadInfo(fontHandle_t* font, const char* downloadName, float centerPoint, float yStart, float scale) {
    int downloadSize, downloadCount, downloadTime;
    char dlSizeBuf[64], totalSizeBuf[64], xferRateBuf[64], dlTimeBuf[64];
    int xferRate = 0;
    const char* s;
    const char* copied;

    vec4_t bg_color = { 0.0f, 0.0f, 0.0f, 0.2f };
    vec4_t bar_color = { 1.0f, 0.0f, 0.0f, 0.15f };
    vec4_t text_color = { 0.75f, 0.75f, 0.75f, 1.0f };

    // CoD2x: smaller font (0.35 in place of 0.5, see downloading_screen_patch), the lines are closer together
    //float yDownloading = yStart + 210, yTimeLeft = yStart + 235, yRate = yStart + 260;
    float yDownloading = yStart + 210, yTimeLeft = yStart + 230, yRate = yStart + 250;
    int percent = -1;
    // CoD2x: End

    downloadSize = legacyHacks->downloadSize;
    downloadCount = legacyHacks->downloadCount;
    downloadTime = legacyHacks->downloadTime;

    dlTimeBuf[0] = '\0';
    xferRateBuf[0] = '\0';

    UI_FillRect(0, yStart + 184, 640, 85, bg_color, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP);
    UI_FillRect(0, yStart + 185, 640, 83, bg_color, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP);
    UI_FillRect(0, yStart + 186, 640, 81, bg_color, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP);

    if (downloadSize > 0) {
        int width = (int)((float)downloadCount / (float)downloadSize * 640.0f);
        UI_FillRect(0, yStart + 184, (float)(width + 2), 85, bar_color, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP);
        UI_FillRect(0, yStart + 185, (float)(width + 1), 83, bar_color, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP);
        UI_FillRect(0, yStart + 186, (float)width, 81, bar_color, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP);
    }

    UI_DrawText(UI_SafeTranslateString("EXE_DOWNLOADING"), 64, font, 24, yDownloading, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, scale, text_color, TEXT_STYLE_SHADOWED);
    UI_DrawText(UI_SafeTranslateString("EXE_EST_TIME_LEFT"), 64, font, 24, yTimeLeft, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, scale, text_color, TEXT_STYLE_SHADOWED);
    UI_DrawText(UI_SafeTranslateString("EXE_TRANS_RATE"), 64, font, 24, yRate, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, scale, text_color, TEXT_STYLE_SHADOWED);

    if (downloadSize > 0) {
        // CoD2x: the percent overflowed 32 bits above 21.47 MB (count * 100), it jumped between -100 and 100
        //s = va("%s (%d%%)", downloadName, downloadCount * 100 / downloadSize);
        percent = (int)((int64_t)downloadCount * 100 / downloadSize);
        s = va("%s (%d%%)", downloadName, percent);
        // CoD2x: End
    } else {
        s = downloadName;
    }
    UI_DrawText(s, 0x7fffffff, font, 192, yDownloading, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, scale, text_color, TEXT_STYLE_SHADOWED);

    UI_ReadableSize(dlSizeBuf, sizeof(dlSizeBuf), downloadCount);
    UI_ReadableSize(totalSizeBuf, sizeof(totalSizeBuf), downloadSize);

    if (downloadCount < 4096 || !downloadTime) {
        Text_PaintCenter(UI_SafeTranslateString("EXE_ESTIMATING"), font, centerPoint, yTimeLeft, scale, text_color);
        copied = va("(%s %s %s %s)", dlSizeBuf, UI_SafeTranslateString("EXE_OF"), totalSizeBuf, UI_SafeTranslateString("EXE_COPIED"));
        Text_PaintCenter(copied, font, centerPoint, yStart + 340, scale, text_color);
    } else {
        // CoD2x: the rate was counted with whole seconds, so it jumped in the first seconds of a download
        // (4.49, 5.99, 3.74 MB/sec of a steady 3 MB/sec)
        //if ((ui_displayContext->realTime - downloadTime) / 1000) {
        //    xferRate = downloadCount / ((ui_displayContext->realTime - downloadTime) / 1000);
        //} else {
        //    xferRate = 0;
        //}
        int elapsed = ui_displayContext->realTime - downloadTime;
        if (elapsed >= 1000) {
            xferRate = (int)((int64_t)downloadCount * 1000 / elapsed);
        } else {
            xferRate = 0;
        }
        // CoD2x: End
        UI_ReadableSize(xferRateBuf, sizeof(xferRateBuf), xferRate);

        // Extrapolate estimated completion time
        if (downloadSize && xferRate) {
            int n = downloadSize / xferRate; // estimated time for entire d/l in secs
            int timeleft = 0, i;

            // CoD2x: done in KB against an overflow, but (count / 1024) * n overflowed 32 bits too: a big file
            // with a slow download (500 MB at 25 KB/sec)
            //tleEstimates[tleIndex] = (n - (((downloadCount / 1024) * n) / (downloadSize / 1024)));
            tleEstimates[tleIndex] = n - (int)((int64_t)downloadCount * n / downloadSize);

            // The average started with the estimates of the last download, or with 60 seconds each for the first
            // one: a wrong time ("52 sec") for the first 80 frames
            if (downloading_screen_estimatesTime != downloadTime) {
                downloading_screen_estimatesTime = downloadTime;
                for (i = 0; i < ESTIMATES; i++)
                    tleEstimates[i] = tleEstimates[tleIndex];
            }
            // CoD2x: End
            tleIndex++;
            if (tleIndex >= ESTIMATES) {
                tleIndex = 0;
            }

            for (i = 0; i < ESTIMATES; i++)
                timeleft += tleEstimates[i];

            timeleft /= ESTIMATES;

            UI_PrintTime(dlTimeBuf, sizeof(dlTimeBuf), timeleft);

            UI_DrawText(dlTimeBuf, 0x7fffffff, font, 264, yTimeLeft, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, scale, text_color, TEXT_STYLE_SHADOWED);
            copied = va("(%s %s %s %s)", dlSizeBuf, UI_SafeTranslateString("EXE_OF"), totalSizeBuf, UI_SafeTranslateString("EXE_COPIED"));
            Text_PaintCenter(copied, font, centerPoint, yStart + 320, scale, text_color);
        } else {
            Text_PaintCenter(UI_SafeTranslateString("EXE_ESTIMATING"), font, centerPoint, yTimeLeft, scale, text_color);
            if (downloadSize) {
                copied = va("(%s %s %s %s)", dlSizeBuf, UI_SafeTranslateString("EXE_OF"), totalSizeBuf, UI_SafeTranslateString("EXE_COPIED"));
            } else {
                copied = va("(%s %s)", dlSizeBuf, UI_SafeTranslateString("EXE_COPIED"));
            }
            Text_PaintCenter(copied, font, centerPoint, yStart + 320, scale, text_color);
        }

        if (xferRate) {
            UI_DrawText(va("%s/%s", xferRateBuf, UI_SafeTranslateString("EXE_SECONDS")), 0x7fffffff, font, 200, yRate, HORIZONTAL_ALIGN_SUBLEFT, VERTICAL_ALIGN_SUBTOP, scale, text_color, TEXT_STYLE_SHADOWED);
        }
    }

    // CoD2x: the texts of the screen for a test (va() has two buffers, copied is still in the other one)
    downloading_screen_print(downloadName, percent, dlTimeBuf, xferRate ? xferRateBuf : "", copied);
    // CoD2x: End
}

void UI_DisplayDownloadInfo_Win32(const char* downloadName, float centerPoint, float yStart, float scale) {
    fontHandle_t* font;
    ASM( movr, font, "eax" );

    UI_DisplayDownloadInfo(font, downloadName, centerPoint, yStart, scale);
}


/** Called only once on game start after common inicialization. */
void downloading_screen_init() {
    #if DEBUG
    cl_downloadScreenPrint = Dvar_RegisterBool("cl_downloadScreenPrint", false, (dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    #endif
}


/** Called before the entry point to patch memory. */
void downloading_screen_patch() {
    patch_float(0x00539351 + 1, 0.35f); // font size (0.5f original)
    patch_call(0x00539363, (unsigned int)UI_DisplayDownloadInfo_Win32); // in UI_DrawConnectScreen
}
