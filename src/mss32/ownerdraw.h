#ifndef OWNERDRAW_H
#define OWNERDRAW_H

#include "../shared/cod2_menu.h"

// Menu items drawn by CoD2x, see ownerdraw.cpp. CG_OwnerDraw uses 5 .. 109, UI_OwnerDraw 205 .. 270.

// 401 ..: items of the menus of CoD2x
#define UI_OWNERDRAW_COD2X_ANNOUNCEMENTS    401
#define UI_OWNERDRAW_COD2X_UPDATE_CHANGES   402
#define UI_OWNERDRAW_COD2X_VERSIONS         403
#define UI_OWNERDRAW_COD2X_HUD_PREVIEW      404
#define UI_OWNERDRAW_COD2X_CONSOLE_PREVIEW  405
#define UI_OWNERDRAW_COD2X_OPTIONS_INFO     406
#define UI_OWNERDRAW_COD2X_TEAMMATES_PREVIEW 407
#define UI_OWNERDRAW_COD2X_NAME_PREVIEW     408
#define UI_OWNERDRAW_COD2X_DEMO_DETAILS     409
#define UI_OWNERDRAW_COD2X_DEMO_POPUP       410
#define UI_OWNERDRAW_COD2X_BIND_INFO        411
#define UI_OWNERDRAW_COD2X_BIND_POPUP       412
#define UI_OWNERDRAW_COD2X_CONFIG_INFO      413
#define UI_OWNERDRAW_COD2X_CONFIG_POPUP     414
#define UI_OWNERDRAW_COD2X_VERSION_POPUP    415

// 501 ..: universal items, also for the menus of mods
#define UI_OWNERDRAW_COD2X_TEXT_MD          501
#define UI_OWNERDRAW_COD2X_WEB_IMAGE        502
#define UI_OWNERDRAW_COD2X_COLOR_BOX        503
#define UI_OWNERDRAW_COD2X_COLOR_PICKER     504
#define UI_OWNERDRAW_COD2X_RESET            505
#define UI_OWNERDRAW_COD2X_SCOREBOARD       506

// Where and how a menu item is drawn: the arguments of UI_OwnerDraw
struct ownerDraw_t {
    itemDef_t* item;                // the menu item
    float x, y, w, h;               // its rectangle in units of the 640x480 screen, placed by the aligns
    float paddingX, paddingY;       // of the text inside the rectangle (textalignx / textaligny of the item)
    int horzAlign, vertAlign;
    float scale;                    // of the text
    const float* color;             // of the text
    int textStyle;
};

float ownerdraw_getDvarFloat(const char* name, float def);
void ownerdraw_drawItemText(const ownerDraw_t& draw, float x, float width, bool centered, const float* color);

// The hook of the keys of a menu (0x0053ea00): a module passes a key to the menu with it (editfield.cpp: a click)
void* Menu_HandleKey(void* dc, menuDef_t* menu, int32_t key, int32_t down);

void ownerdraw_patch();

#endif
