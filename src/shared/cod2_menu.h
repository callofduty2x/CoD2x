#ifndef COD2_MENU_H
#define COD2_MENU_H

// UI menus of the Windows client: the structures of Quake 3 (displayContextDef_t, windowDef_t, menuDef_t, itemDef_t) -
// the Windows build has no names. Only the fields CoD2x knows are named, the rest is field_<offset>. The offsets
// are checked by the static_asserts under the structures. Windows only.

#include <stddef.h>
#include <stdint.h>

#include "assembly.h"

struct menuDef_t;
struct itemDef_t;


// ======================================================================================================
// Window - menuDef_t and itemDef_t start with it
// ======================================================================================================

struct rectDef_t {
    float x, y, w, h;               // in units of the 640x480 screen
    int32_t horzAlign;              // horizontalAlign_e
    int32_t vertAlign;              // verticalAlign_e
};

struct windowDef_t {
    rectDef_t rect;                 // 0x00  "rect"
    rectDef_t rectClient;           // 0x18
    char field_30[0x90];
    const char* name;               // 0xc0  "name", NULL if none
    char field_c4[0x14];
    int32_t ownerDraw;              // 0xd8  "ownerdraw"
    int32_t ownerDrawFlags;         // 0xdc  "ownerdrawFlag"
    char field_e0[0x4];
    int32_t staticFlags;            // 0xe4  WINDOW_DECORATION, set by the menu file
    int32_t flags;                  // 0xe8  WINDOW_*
    char field_ec[0xe0];
    float foreColor[4];             // 0x1cc "forecolor"
    float backColor[4];             // 0x1dc "backcolor"
    float borderColor[4];           // 0x1ec "bordercolor"
    float outlineColor[4];          // 0x1fc "outlinecolor"
    char field_20c[0x4];
};                                  // 0x210, the size is not verified (by the fields of the menu that follow)

#define WINDOW_HASFOCUS             0x2
#define WINDOW_VISIBLE              0x4

// windowDef_t::staticFlags
#define WINDOW_DECORATION           0x100000    // "decoration", the item never gets the focus
#define WINDOW_POPUP                0x1000000   // "popup", a focused menu with it takes the mouse from the other menus (Display_MouseMove)


// ======================================================================================================
// Menu (menuDef) and menu item (itemDef)
// ======================================================================================================

struct itemDef_t {
    windowDef_t window;
    rectDef_t textRect;             // 0x210 the text (label) as drawn, set by Item_Text_Paint
    char field_228[0x48];
    int32_t type;                   // 0x270 ITEM_TYPE_* (ITEM_TYPE_EDITFIELD)
    char field_274[0x8];
    int32_t textFont;               // 0x27c "textfont" (UI_GetFontHandle)
    char field_280[0x4];
    float textalignx;               // 0x284 "textalignx"
    float textaligny;               // 0x288 "textaligny"
    float textScale;                // 0x28c "textscale"
    char field_290[0x4];
    const char* text;               // 0x294 "text", "@KEY" = localized string, NULL if none
    char field_298[0x4];
    menuDef_t* parent;              // 0x29c menu of the item
    char field_2a0[0x8];
    const char* mouseEnter;         // 0x2a8 script "mouseEnter"
    char field_2ac[0x4];
    const char* action;             // 0x2b0 script "action"
    char field_2b4[0xc];
    const char* dvar;               // 0x2c0 name of the dvar, "dvar"
    char field_2c4[0xc];
    int32_t dvarFlags;              // 0x2d0 CVAR_* conditions of the item
    char field_2d4[0x4];
    float special;                  // 0x2d8 "feeder" of a list box
    int32_t cursorPos;              // 0x2dc cursor of an edit field (bytes), selected row of a list box
    void* typeData;                 // 0x2e0 data of the item type (list box, edit field, ...)
    char field_2e4[0x8];
    void* listBoxData;              // 0x2ec data of a list box (listBoxDef_t)
};                                  // 0x2f0

// Edit field of an item (the typeData of an edit field item, Item_GetEditFieldDef)
struct editFieldDef_t {
    char field_0[0x10];
    int32_t maxChars;               // 0x10 "maxChars", 0 = no limit
    char field_14[0x4];
    int32_t maxPaintChars;          // 0x18 "maxPaintChars", bytes drawn from paintOffset, 0 = all, -1 (CoD2x) = what fits into the width
    int32_t paintOffset;            // 0x1c the first byte drawn
};                                  // the end is not known

// List box of an item (itemDef_t::listBoxData)
struct listBoxDef_t {
    int32_t startPos;               // 0x0  the first row drawn
    char field_4[0x20];
    int32_t cursorPos;              // 0x24 the selected row, also in itemDef_t::cursorPos
    char field_28[0x10];
    float elementHeight;            // 0x38 "elementheight"
    char field_3c[0x4];
    int32_t numColumns;             // 0x40 "columns"
    struct {
        int32_t pos;                // left side in the list
        int32_t width;
        int32_t maxChars;           // characters drawn
    } columnInfo[16];               // 0x44
};                                  // the end is not known

// Item types (itemDef_t::type) of ui/menudef.h CoD2x uses
#define ITEM_TYPE_BUTTON            1
#define ITEM_TYPE_EDITFIELD         4       // the value of "dvar" is edited
#define ITEM_TYPE_BIND              14      // a key of the command "dvar"
#define ITEM_TYPE_DECIMALFIELD      17      // an edit field of a float cvar, drawn with 2 decimals (the value of a slider)

// Non-zero while a bind item of the options (ITEM_TYPE_BIND) waits for its new key (Quake 3 g_waitingForKey)
#define g_waitingForKey             (*((int32_t*)0x019a1c90))

// A command of the bind items with its keys (Quake 3 bind_t)
struct bind_t {
    const char* command;
    int32_t defaultbind1;           // key number, -1 = none
    int32_t defaultbind2;
    int32_t bind1;                  // the keys bound now, set by Controls_GetConfig
    int32_t bind2;
};
static_assert(sizeof(bind_t) == 0x14, "bind_t");

// The commands of the game - CoD2x uses its own longer table in place of it (menu_binds.cpp)
#define G_BINDINGS_COUNT            56
#define g_bindings                  ((bind_t*)0x005dcd60)

// The edit field of a menu being edited (Quake 3 g_editingField, g_editItem): set when the editing starts (click,
// ENTER, setfocus), the item gets the keys until ENTER / ESC / a click elsewhere
#define g_editingField              (*((int32_t*)0x019a1c94))
#define g_editItem                  (*((itemDef_t**)0x019a1c9c))

// Dvar conditions of an item (itemDef_t::dvarFlags), checked with Item_EnableShowViaCvar
#define CVAR_ENABLE                 0x1     // "enableDvar"
#define CVAR_DISABLE                0x2     // "disableDvar"
#define CVAR_SHOW                   0x4     // "showDvar"
#define CVAR_HIDE                   0x8     // "hideDvar"

struct menuDef_t {
    windowDef_t window;
    char field_210[0x8];
    int32_t itemCount;              // 0x218
    char field_21c[0x38];
    const char* soundName;          // 0x254 "soundLoop", the looping sound alias played while the menu is drawn, NULL if none
    char field_258[0x4];
    float focusColor[4];            // 0x25c "focusColor"
    float disableColor[4];          // 0x26c "disableColor", the text of an item disabled by enableDvar / disableDvar
    itemDef_t** items;              // 0x27c
};                                  // the end is not known

static_assert(sizeof(rectDef_t) == 0x18, "rectDef_t");
static_assert(offsetof(windowDef_t, name) == 0xc0, "windowDef_t::name");
static_assert(offsetof(windowDef_t, ownerDraw) == 0xd8, "windowDef_t::ownerDraw");
static_assert(offsetof(windowDef_t, staticFlags) == 0xe4, "windowDef_t::staticFlags");
static_assert(offsetof(windowDef_t, flags) == 0xe8, "windowDef_t::flags");
static_assert(offsetof(windowDef_t, foreColor) == 0x1cc, "windowDef_t::foreColor");
static_assert(sizeof(windowDef_t) == 0x210, "windowDef_t");
static_assert(offsetof(itemDef_t, type) == 0x270, "itemDef_t::type");
static_assert(offsetof(itemDef_t, textRect) == 0x210, "itemDef_t::textRect");
static_assert(offsetof(itemDef_t, textFont) == 0x27c, "itemDef_t::textFont");
static_assert(offsetof(itemDef_t, textalignx) == 0x284, "itemDef_t::textalignx");
static_assert(offsetof(itemDef_t, textScale) == 0x28c, "itemDef_t::textScale");
static_assert(offsetof(itemDef_t, text) == 0x294, "itemDef_t::text");
static_assert(offsetof(itemDef_t, parent) == 0x29c, "itemDef_t::parent");
static_assert(offsetof(itemDef_t, mouseEnter) == 0x2a8, "itemDef_t::mouseEnter");
static_assert(offsetof(itemDef_t, action) == 0x2b0, "itemDef_t::action");
static_assert(offsetof(itemDef_t, dvar) == 0x2c0, "itemDef_t::dvar");
static_assert(offsetof(itemDef_t, dvarFlags) == 0x2d0, "itemDef_t::dvarFlags");
static_assert(offsetof(itemDef_t, cursorPos) == 0x2dc, "itemDef_t::cursorPos");
static_assert(offsetof(itemDef_t, typeData) == 0x2e0, "itemDef_t::typeData");
static_assert(offsetof(itemDef_t, listBoxData) == 0x2ec, "itemDef_t::listBoxData");
static_assert(offsetof(listBoxDef_t, cursorPos) == 0x24, "listBoxDef_t::cursorPos");
static_assert(offsetof(listBoxDef_t, elementHeight) == 0x38, "listBoxDef_t::elementHeight");
static_assert(offsetof(listBoxDef_t, columnInfo) == 0x44, "listBoxDef_t::columnInfo");
static_assert(sizeof(itemDef_t) == 0x2f0, "itemDef_t");
static_assert(offsetof(editFieldDef_t, maxChars) == 0x10, "editFieldDef_t::maxChars");
static_assert(offsetof(editFieldDef_t, maxPaintChars) == 0x18, "editFieldDef_t::maxPaintChars");
static_assert(offsetof(editFieldDef_t, paintOffset) == 0x1c, "editFieldDef_t::paintOffset");
static_assert(offsetof(menuDef_t, itemCount) == 0x218, "menuDef_t::itemCount");
static_assert(offsetof(menuDef_t, soundName) == 0x254, "menuDef_t::soundName");
static_assert(offsetof(menuDef_t, focusColor) == 0x25c, "menuDef_t::focusColor");
static_assert(offsetof(menuDef_t, items) == 0x27c, "menuDef_t::items");


// ======================================================================================================
// Display context
// ======================================================================================================

struct displayContextDef_t {
    char field_0[0x4];
    int32_t realTime;               // 0x4   time of the frame in ms
    char field_8[0x4];
    int32_t cursorx;                // 0xc   cursor in units of the 640x480 screen
    int32_t cursory;                // 0x10
    char field_14[0x18];
    menuDef_t* menus[128];          // 0x2c  all loaded menus - CoD2x keeps them in its own longer list, menus[0] is its address (menu_list.cpp)
    int32_t menuCount;              // 0x22c Q3 Menu_Count()
    menuDef_t* menuStack[16];       // 0x230 open menus, the last one is on top
    int32_t openMenuCount;          // 0x270
};                                  // the end is not known

static_assert(offsetof(displayContextDef_t, realTime) == 0x4, "displayContextDef_t::realTime");
static_assert(offsetof(displayContextDef_t, cursorx) == 0xc, "displayContextDef_t::cursorx");
static_assert(offsetof(displayContextDef_t, menus) == 0x2c, "displayContextDef_t::menus");
static_assert(offsetof(displayContextDef_t, menuCount) == 0x22c, "displayContextDef_t::menuCount");
static_assert(offsetof(displayContextDef_t, menuStack) == 0x230, "displayContextDef_t::menuStack");
static_assert(offsetof(displayContextDef_t, openMenuCount) == 0x270, "displayContextDef_t::openMenuCount");

// Display context of the UI menus
#define ui_displayContext           (*((displayContextDef_t**)0x005dcb10))
// Display context of the HUD menus of cgame (cgDC in Quake 3)
#define cg_displayContext           ((displayContextDef_t*)0x014b5940)

// Download screen (UI_DisplayDownloadInfo): estimates of the time left of the last 80 frames, a ring written at
// tleIndex. All are 60 seconds at the game start. The names are the ones of Enemy Territory.
#define tleEstimates                ((int*)0x005ddae0)
#define tleIndex                    (*((int*)0x019a1dd8))

// Menus of a menu file (a list of menus like ui_mp/menus.txt) loaded by UI_LoadMenus, added to a display context by
// UI_AddMenuList. Named after CoD4 (MenuList, which also has the name).
struct menuList_t {
    int32_t menuCount;
    menuDef_t** menus;
};

// Scale of the cursor (units of the 640x480 screen) to real screen pixels, x and y - the item hit test (0053a460) multiplies the cursor by it
#define scrPlace_scaleVirtualToFull     ((float*)0x00c94c10)


// ======================================================================================================
// Parsing of the menu files
// ======================================================================================================

// A token of a menu file read by PC_ReadTokenHandle (Quake 3 pc_token_t)
struct pc_token_t {
    int32_t type;
    int32_t subtype;
    int32_t intvalue;
    float floatvalue;
    char string[1024];
};
static_assert(sizeof(pc_token_t) == 0x410, "pc_token_t");

// A keyword of the menu files and the function that parses its value (Quake 3 keywordHash_t). The keywords of menuDef are in
// menuParseKeywords (005dd1c0, ends with a NULL keyword), Menu_SetupKeywordHash (005442b0) links them into menuParseKeywordHash -
// 512 lists by KeywordHash_Key, chained by next. Menu_Parse (00545e80) looks the keywords up there (case insensitive).
struct keywordHash_t {
    const char* keyword;
    int (*func)(menuDef_t* menu, int handle);   // returns 0 when the value can not be parsed
    keywordHash_t* next;
};
static_assert(sizeof(keywordHash_t) == 0xc, "keywordHash_t");

#define KEYWORDHASH_SIZE            512
#define menuParseKeywordHash        ((keywordHash_t**)0x0199dc18)


// ======================================================================================================
// Keys of the menus
// ======================================================================================================

#define K_ENTER                     13
#define K_ESCAPE                    27
#define K_TAB                       9
#define K_UPARROW                   154
#define K_DOWNARROW                 155
#define K_LEFTARROW                 156
#define K_RIGHTARROW                157
#define K_CTRL                      159
#define K_SHIFT                     160
#define K_INS                       161
#define K_DEL                       162
#define K_PGDN                      163
#define K_PGUP                      164
#define K_HOME                      165
#define K_END                       166
#define K_F5                        171
#define K_MOUSE1                    200
#define K_MOUSE2                    201
#define K_MWHEELDOWN                205
#define K_MWHEELUP                  206
#define K_KP_HOME                   182     // the first key of the numeric keypad (7), K_KP_HOME .. K_KP_DEL are the keys of the digits and the dot
#define K_KP_LEFTARROW              185
#define K_KP_RIGHTARROW             187
#define K_KP_END                    188
#define K_KP_ENTER                  191
#define K_KP_INS                    192
#define K_KP_DEL                    193
#define K_CHAR_FLAG                 0x400   // a character event of the menus (CL_CharEvent: UI_KeyEvent(ch | K_CHAR_FLAG))


// ======================================================================================================
// Functions
// ======================================================================================================

/**
 * Returns the editFieldDef of an edit field item (its typeData), NULL for the other item types.
 */
// 00547080    int32_t CheckIfValid_ITEM_TYPE_XXX(struct itemDef_t* item @ ecx)
inline editFieldDef_t* Item_GetEditFieldDef(itemDef_t* item) {
    editFieldDef_t* editDef;
    ASM_CALL(RETURN(editDef), 0x00547080, 0, ECX(item));
    return editDef;
}

/**
 * Returns the menu that gets the keys: the last opened menu of the display context that is visible and has the focus
 * (a popup over the main menu, not the main menu), NULL when no menu is open.
 */
// 00542120    void* Menu_GetFocused(void* dc)
inline menuDef_t* Menu_GetFocused(displayContextDef_t* dc) {
    menuDef_t* menu;
    ASM_CALL(RETURN(menu), 0x00542120, 1, PUSH(dc));
    return menu;
}

/**
 * Opens the loaded menu with the name in the display context (the UI menus: ui_displayContext). Returns 0 when no menu
 * has the name. The menus get the keys only with KEYCATCH_UI (CL_SetKeyCatchers).
 */
// 0053e600    int32_t Menus_OpenByName(char* name @ eax, void* dc @ esi)
inline int Menus_OpenByName(const char* name, displayContextDef_t* dc) {
    int result;
    ASM_CALL(RETURN(result), 0x0053e600, 0, EAX(name), ESI(dc));
    return result;
}

/**
 * Runs a script of a menu item (the text of its action, mouseEnter, onFocus, ...): the commands separated by ';' are
 * looked up in the command list of the menus (play, open, close, setdvar, exec, ...) and executed with the item,
 * an unknown command is passed to the uiScript handler. Does nothing when the item or the script is NULL or empty.
 * dc is the display context of the menu (UI or HUD). Named after Quake 3, the function has no name in the Windows build.
 */
// 0053bd30    void Item_RunScript(void* dc, void* item, char* script)
inline void Item_RunScript(displayContextDef_t* dc, itemDef_t* item, const char* script) {
    ASM_CALL(RETURN_VOID, 0x0053bd30, 3, PUSH(dc), PUSH(item), PUSH(script));
}

/**
 * A key for a list box: arrows, page up / down, home, end and the mouse wheel move the selected row and scroll the list, a
 * click selects the row under the cursor. With force = 0 only when the list box has the focus and is under the cursor.
 * Returns nonzero if the key was used.
 */
// 0053c9b0    int32_t Item_ListBox_HandleKey(void* item @ eax, void* dc, int32_t key, int32_t force)
inline int Item_ListBox_HandleKey(itemDef_t* item, displayContextDef_t* dc, int key, int force) {
    ASM_CALL_RETURN(int, 0x0053c9b0, 3, EAX(item), PUSH(dc), PUSH(key), PUSH(force));
}

/**
 * Checks the dvar condition of a menu item (itemDef_t::dvarFlags): flag CVAR_ENABLE = enableDvar / disableDvar (the item reacts to
 * the mouse), CVAR_SHOW = showDvar / hideDvar (the item is drawn). Returns nonzero if the condition allows it. Call only when the
 * item has such a condition (CVAR_ENABLE | CVAR_DISABLE, CVAR_SHOW | CVAR_HIDE), like the item hit test Menu_HandleMouseMove
 * (00542330) does. Named after Quake 3, the function has no name in the Windows build.
 */
// 00546c50    int32_t Item_EnableShowViaCvar(struct itemDef_t* item, int32_t flag)
inline int Item_EnableShowViaCvar(itemDef_t* item, int flag) {
    ASM_CALL_RETURN(int, 0x00546c50, 2, PUSH(item), PUSH(flag));
}

/**
 * Hover of the menus at the cursor x y (units of the 640x480 screen): the open menus of the display context, the focused one
 * first, update the item under the cursor (focus, mouseEnter / mouseExit scripts). With an item, moves that item instead.
 * Called by UI_MouseEvent (00538490) when a menu is loaded. Named after Quake 3, the function has no name in the Windows build.
 */
// 00542d60    void Display_MouseMove(void* dc, void* item, int32_t x, int32_t y)
inline void Display_MouseMove(displayContextDef_t* dc, itemDef_t* item, int32_t x, int32_t y) {
    ASM_CALL(RETURN_VOID, 0x00542d60, 4, PUSH(dc), PUSH(item), PUSH(x), PUSH(y));
}

/**
 * Reads the next token of the menu file opened as handle into token (a string without its quotes, a number, a brace, ...).
 * Returns 0 at the end of the file or for an invalid handle (1 .. 63). The keyword functions of the menus read their values
 * with it.
 */
// 00441860    int32_t PC_ReadTokenHandle(int32_t handle @ eax, void* pc_token @ edi)
inline int PC_ReadTokenHandle(int handle, pc_token_t* token) {
    ASM_CALL_RETURN(int, 0x00441860, 0, EAX(handle), EDI(token));
}

/**
 * A copy of the string in the string pool of the menus (memory of the menus, 0042cb70); the same string gives the same
 * pointer, "" a shared empty string, NULL gives NULL. The keyword functions keep their strings with it (MenuParse_soundLoop:
 * menuDef_t::soundName).
 */
// 00547150    char* String_Alloc(char* p)
inline const char* String_Alloc(const char* p) {
    ASM_CALL_RETURN(const char*, 0x00547150, 1, PUSH(p));
}

/**
 * The list of a keyword in the keyword hashes of the menu files (menuParseKeywordHash): a hash of the letters, case
 * insensitive, 0 .. KEYWORDHASH_SIZE - 1.
 */
// 00543840    int32_t KeywordHash_Key(char* keyword @ esi)
inline int KeywordHash_Key(const char* keyword) {
    ASM_CALL_RETURN(int, 0x00543840, 0, ESI(keyword));
}

/**
 * The text of a localized string in the language of the game, by its reference without the "@" ("MENU_OPTIONS"). A
 * reference that is not found gives the reference (or "UNLOCALIZED(...)" with loc_warnings). The text is in a static buffer
 * of the engine for a reference that is not found, else in the string table.
 */
// 00539770    char* UI_SafeTranslateString(char* reference @ eax)
inline const char* UI_SafeTranslateString(const char* reference) {
    ASM_CALL_RETURN(const char*, 0x00539770, 0, EAX(reference));
}

#endif
