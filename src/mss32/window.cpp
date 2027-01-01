#include "window.h"

#include <windows.h>
#include <stdio.h>
#include <cstdint>

#include "shared.h"
#include "rinput.h"
#include "demo.h"
#include "charset.h"
#include "context_menu.h"
#include "drawing.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_renderer.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_menu.h"



#define vid_xpos                    (*((dvar_t**)0x00d77158))
#define vid_ypos                    (*((dvar_t**)0x00d77150))
#define r_fullscreen                (*((dvar_t**)0x00d77128))
#define in_mouse                    (*((dvar_t**)0x00d52a4c))
#define cl_bypassMouseInput         (*((dvar_t**)0x006067d0))   // 1 = control ingame mouse movement even if menu is opened

#define r_mode                      (*((dvar_t**)(gfx_module_addr + 0x001ce688)))
#define r_displayRefresh            (*((dvar_t**)(gfx_module_addr + 0x001ce804)))
#define r_fullscreen_rendered       (*((dvar_t**)(gfx_module_addr + 0x001ce60c)))
#define r_monitor                   (*((dvar_t**)(gfx_module_addr + 0x001ce610)))

#define mouse_center_x              (*((int*)0x00d52a5c))
#define mouse_center_y              (*((int*)0x00d52a54))
#define mouse_windowIsActive        (*((int*)0x00d52a60)) // true when window is activated (in foreground, not minimized)
#define mouse_ingameMouseActive     (*((bool*)0x00d52a68))
#define mouse_isEnabled             (*((bool*)0x00d52a69))
#define mouse_offset_x_arr          (((int*)0x0098fda8))
#define mouse_offset_y_arr          (((int*)0x0098fdb0))
#define mouse_offset_index          (*((int*)0x0098fdb8))

#define menu_cursorX                (ui_displayContext->cursorx)
#define menu_cursorY                (ui_displayContext->cursory)
#define menu_loaded                 (ui_displayContext->menuCount > 0)  // menus are loaded (Q3 UI_MouseEvent: Menu_Count() > 0)

#define win_wheelRool               (*((UINT*)0x00d7712c))

dvar_t* m_debug;
static dvar_t* m_menuSensitivity = NULL;   // speed of the menu cursor (fullscreen and window), 1 = original
static dvar_t* m_useDesktopCursor = NULL;  // menu cursor of a windowed game: 0 = moved by the steps of the mouse like in fullscreen, 1 = the cursor of Windows
static dvar_t* ui_desktopCursor = NULL; // set by the game: the menu cursor is the cursor of Windows now (window and m_useDesktopCursor 1)
dvar_t* m_enable = NULL;   // 1 = allow moving ingame and menu mouse cursor; 0 = bypass mouse movement, but still process the system cursor and mouse events

int minWidth = 0;
int minHeight = 0;

// Size of the windowed game window with its borders, as it was seen last (0 = no window yet)
static int window_lastWidth = 0;
static int window_lastHeight = 0;

// Style of the windowed game window with borders
#define WINDOW_STYLE                (WS_CAPTION | WS_SYSMENU | WS_OVERLAPPEDWINDOW)

bool in_menu_last = true;
static bool window_desktopCursorLast = false;  // the menu cursor was the cursor of Windows in the last frame (ui_desktopCursor)
int window_clientStateLast = -1;





// 004648e0
void Mouse_DeactivateIngameCursor()
{
    if (!mouse_isEnabled || !mouse_ingameMouseActive)
        return;

    mouse_ingameMouseActive = 0;
    ReleaseCapture();
    
	while (ShowCursor(TRUE) < 0); // show system cursor
}

// 00464750
void Mouse_ActivateIngameCursor()
{
    SetCapture(win_hwnd);
    
    struct tagRECT rect;
    GetWindowRect(win_hwnd, &rect);

    mouse_center_x = (rect.right + rect.left) / 2;
    mouse_center_y = (rect.bottom + rect.top) / 2;

	while (ShowCursor(FALSE) >= 0); // hide system cursor
}


// The cursor of the menus with fractions of the 640x480 units: it moves by real pixels. The engine keeps it in whole units
// (cursorx / cursory of the display context - 2.5 pixels of a 1600 wide screen); they are set from it for the items under
// the cursor (hover, clicks). CoD2x draws the cursor and reads it (drawing_getMenuCursor: the color picker, the click in an
// edit field) with the fractions.
static float window_menuCursorX = 320.0f;
static float window_menuCursorY = 240.0f;

/** The cursor of the menus in 640x480 units with fractions. Follows the whole units when something else moved them. */
void window_getMenuCursor(float* x, float* y) {
    if ((int)window_menuCursorX != menu_cursorX || (int)window_menuCursorY != menu_cursorY) {
        window_menuCursorX = (float)menu_cursorX;
        window_menuCursorY = (float)menu_cursorY;
    }
    *x = window_menuCursorX;
    *y = window_menuCursorY;
}

/** Moves the cursor of the menus (640x480 units with fractions) and updates the items under it. */
void Mouse_SetMenuCursorPos(float x, float y) {
    window_menuCursorX = x;
    window_menuCursorY = y;
    menu_cursorX = (int)x;
    menu_cursorY = (int)y;

    if (menu_loaded) {
        // Original function to process mouse movement. An open context menu is over the menus: what is under it is not hovered.
        bool covered = context_menu_hasMouse();
        Display_MouseMove(ui_displayContext, nullptr, covered ? -1 : menu_cursorX, covered ? -1 : menu_cursorY);
    }
}

/**
 * Called instead of UI_DrawHandlePic in UI_Refresh for the cursor of the menus (32 x 32 units around the cursor, the
 * fullscreen aligns): drawn at the place with the fractions, so it moves by real pixels. All menus are drawn already, the
 * open context menu is over them.
 */
// 00546620    void UI_DrawHandlePic(float x, float y, float w, float h, int horzAlign @ edi, int vertAlign @ ebx, float* color, void* shader)
static void window_drawMenuCursor(float x, float y, float w, float h, float* color, void* shader) {
    context_menu_draw();

    float cursorX, cursorY;
    window_getMenuCursor(&cursorX, &cursorY);
    UI_DrawHandlePic(cursorX - w / 2.0f, cursorY - h / 2.0f, w, h, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_FULLSCREEN, color, shader);
}


// Handing the cursor over between Windows and the menu of a windowed game takes two steps with a pause between them.
// The cursor of Windows is at the center of the window while the game has the mouse, and Windows does not change the
// place and the visibility of its cursor on the screen at the same moment: moved and shown (or hidden and moved) in one
// frame, the cursor was sometimes seen in the center of the window for a moment.
//   - capturing: the cursor is hidden where it entered, the menu cursor follows it, after the pause it is moved to the center
//   - releasing: the hidden cursor is moved out of the window, after the pause it is shown
enum {
    WINDOW_MENU_CURSOR_NONE,
    WINDOW_MENU_CURSOR_CAPTURING,
    WINDOW_MENU_CURSOR_RELEASING,
};
#define WINDOW_MENU_CURSOR_STEP_MS 16   // GetTickCount: 16 - 32 ms
static int window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
static DWORD window_menuCursorStepTime = 0;

// The steps the captured mouse made since the last frame: the way of the cursor of Windows from the center of the window
// (cursorPoint is where it is now), or the steps of the raw input. The cursor is put back to the center.
static void window_readMouseOffset(POINT cursorPoint, int32_t* x_offset, int32_t* y_offset) {
    *x_offset = (cursorPoint.x - mouse_center_x);
    *y_offset = (cursorPoint.y - mouse_center_y);

    // When raw input is enabled, use the raw input offsets
    if (rinput_isEnabled())
    {
        long rawX, rawY;
        rinput_getLastOffset(&rawX, &rawY);
        *x_offset = rawX;
        *y_offset = rawY;
    }

    SetCursorPos(mouse_center_x, mouse_center_y);

    if (m_debug->value.boolean && (*x_offset != 0 || *y_offset != 0))
        Com_Printf("Mouse move offset: (%d %d) (source: %s)\n", *x_offset, *y_offset, rinput_isEnabled() ? "rinput" : "system");
}

// Throws away the steps of the raw input that were collected while the game did not use them (rinput collects them
// until they are read)
static void window_discardMouseOffset() {
    long rawX, rawY;
    if (rinput_isEnabled())
        rinput_getLastOffset(&rawX, &rawY);
}

/** The menu cursor (640x480 units with fractions), the middle of the screen for a cursor that left the window. */
static void window_getMenuCursorInside(float* x, float* y) {
    window_getMenuCursor(x, y);
    if (*x < 0.0f || *x > 640.0f || *y < 0.0f || *y > 480.0f) {
        *x = 320.0f;
        *y = 240.0f;
    }
}

/** Keeps the menu cursor in the 640x480 screen. */
static void window_clampMenuCursor(float* x, float* y) {
    if (*x < 0.0f) *x = 0.0f;
    else if (*x > 640.0f) *x = 640.0f;
    if (*y < 0.0f) *y = 0.0f;
    else if (*y > 480.0f) *y = 480.0f;
}

/**
 * Menu of a windowed game with m_useDesktopCursor 1: the menu cursor is the cursor of Windows (its speed and
 * acceleration) translated to the menu.
 * cursorClient is the cursor of Windows in the window (width x height). placeCursor: the menu was opened or closed, or
 * the cvar was changed - the game had the cursor of Windows in the center of the window, it is put where the menu cursor is.
 */
static void window_moveMenuCursorByDesktop(POINT cursorClient, int width, int height, bool placeCursor) {

    window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;

    // The steps of the raw input are not used here: left for the game, they turned the view by the way of the mouse
    // in the menu when the menu was closed (m_rinput 1 in a window)
    window_discardMouseOffset();

    if (placeCursor) {
        // The cursor of the system is moved only by the game the player is in, a game in the background moved it
        // from the application he works in when a menu was opened or closed
        if (GetForegroundWindow() != win_hwnd)
            return;

        float menuX, menuY;
        window_getMenuCursorInside(&menuX, &menuY);
        POINT cursor = { (LONG)(menuX * width / 640.0f), (LONG)(menuY * height / 480.0f) };
        ClientToScreen(win_hwnd, &cursor);
        SetCursorPos(cursor.x, cursor.y);
        return;
    }

    // Check if rect has some size (might return 0 if the window is minimized)
    if (width <= 0 || height <= 0) {
        Mouse_DeactivateIngameCursor();
        return;
    }

    // Scale the cursor position to the game window resolution
    // So if width is 1280 and cursor is at 1280, it will be 640 in 640x480 resolution (with fractions: the pixel)
    float newMenuX = cursorClient.x * 640.0f / width;
    float newMenuY = cursorClient.y * 480.0f / height;

    // The cursor of Windows is hidden over the window and shown outside of it
    bool isInsideWindow = newMenuX >= 0.0f && newMenuX <= 640.0f && newMenuY >= 0.0f && newMenuY <= 480.0f;
    if (isInsideWindow && !mouse_ingameMouseActive) {
        Mouse_ActivateIngameCursor();
        mouse_ingameMouseActive = 1;
        if (m_debug->value.boolean)
            Com_Printf("Hiding system cursor\n");
    }
    else if (!isInsideWindow && mouse_ingameMouseActive) {
        Mouse_DeactivateIngameCursor();
        if (m_debug->value.boolean)
            Com_Printf("Show system cursor\n");
    }

    bool isCloseToWindow = newMenuX >= -20.0f && newMenuX <= 660.0f && newMenuY >= -20.0f && newMenuY <= 500.0f;
    if (m_debug->value.boolean && (menu_cursorX != (int)newMenuX || menu_cursorY != (int)newMenuY) && isCloseToWindow) {
        Com_Printf("New menu cursor: (%.2f %.2f) (source: system)\n", newMenuX, newMenuY);
    }

    Mouse_SetMenuCursorPos(newMenuX, newMenuY);
}

/**
 * Menu of a windowed game: the mouse is captured by the game like in fullscreen and the menu cursor is moved by the steps
 * of the mouse, so it moves the same as in fullscreen (same speed, raw input). The cursor of Windows takes over when the
 * menu cursor leaves the window, and the game captures the mouse again when the cursor of Windows enters the window.
 * cursorPoint is the cursor of Windows on the screen, cursorRelativePoint in the window (width x height).
 * desktopCursorChanged: m_useDesktopCursor was turned off in this frame.
 */
static void window_moveMenuCursorByMouse(POINT cursorPoint, POINT cursorRelativePoint, int width, int height, bool desktopCursorChanged) {

    // Check if rect has some size (might return 0 if the window is minimized)
    if (width <= 0 || height <= 0) {
        Mouse_DeactivateIngameCursor();
        return;
    }

    bool isActive = mouse_windowIsActive && GetForegroundWindow() == win_hwnd;

    // m_useDesktopCursor was turned off: the hidden cursor of Windows is on its row, the way from the center of the
    // window to it is not a move of the mouse. The menu cursor stays where it is.
    if (desktopCursorChanged && mouse_ingameMouseActive && isActive) {
        window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
        SetCursorPos(mouse_center_x, mouse_center_y);
        window_discardMouseOffset();
        return;
    }

    // The cursor of Windows is used: the game takes the mouse when it is over the game (not over a window that
    // covers it). Not for a game in the background - a click activates it first.
    bool isInsideWindow = cursorRelativePoint.x >= 0 && cursorRelativePoint.x < width && cursorRelativePoint.y >= 0 && cursorRelativePoint.y < height;
    // The place of the cursor of Windows in the menu (the middle of its pixel)
    float systemMenuX = (cursorRelativePoint.x + 0.5f) * 640.0f / width;
    float systemMenuY = (cursorRelativePoint.y + 0.5f) * 480.0f / height;

    if (!mouse_ingameMouseActive) {
        window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
        window_discardMouseOffset(); // the cursor of Windows is used, not the steps of the mouse
        if (!isActive || !isInsideWindow || WindowFromPoint(cursorPoint) != win_hwnd)
            return;

        // The cursor of Windows is hidden where it is and moved to the center of the window later
        // (WINDOW_MENU_CURSOR_CAPTURING), the menu cursor starts where it entered
        Mouse_ActivateIngameCursor(); // capture the mouse, hide system cursor
        mouse_ingameMouseActive = 1;
        window_menuCursorStep = WINDOW_MENU_CURSOR_CAPTURING;
        window_menuCursorStepTime = GetTickCount();

        if (m_debug->value.boolean)
            Com_Printf("Menu cursor captured at (%.2f %.2f)\n", systemMenuX, systemMenuY);
        Mouse_SetMenuCursorPos(systemMenuX, systemMenuY);
        return;
    }

    // The game lost the focus: the cursor of Windows is shown where it is (it is not moved, the player is in
    // another application)
    if (!isActive) {
        window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
        Mouse_DeactivateIngameCursor();
        return;
    }

    bool stepDone = GetTickCount() - window_menuCursorStepTime >= WINDOW_MENU_CURSOR_STEP_MS;

    // The cursor of Windows was hidden a moment ago: the menu cursor follows it until it can be moved to the center
    if (window_menuCursorStep == WINDOW_MENU_CURSOR_CAPTURING) {
        if (!isInsideWindow) { // left the window again
            window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
            Mouse_DeactivateIngameCursor();
            Mouse_SetMenuCursorPos(-100.0f, -100.0f);
            return;
        }
        Mouse_SetMenuCursorPos(systemMenuX, systemMenuY);
        if (stepDone) {
            window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
            SetCursorPos(mouse_center_x, mouse_center_y);
        }
        // The steps of the mouse from the time the cursor of Windows was used are not a move of the menu cursor
        window_discardMouseOffset();
        return;
    }

    // The cursor of Windows was moved out of the window a moment ago: now it is shown
    if (window_menuCursorStep == WINDOW_MENU_CURSOR_RELEASING) {
        if (stepDone) {
            window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
            Mouse_DeactivateIngameCursor(); // release the mouse, show system cursor
        }
        return;
    }

    int32_t x_offset, y_offset;
    window_readMouseOffset(cursorPoint, &x_offset, &y_offset);

    // A menu opened while the game had the mouse (from the game): a menu cursor that left the window before starts
    // in the middle
    float menuX, menuY;
    window_getMenuCursorInside(&menuX, &menuY);
    float newMenuX = menuX + x_offset * m_menuSensitivity->value.decimal;
    float newMenuY = menuY + y_offset * m_menuSensitivity->value.decimal;

    // The menu cursor left the window: the cursor of Windows is put at that place outside of the window
    if (newMenuX < 0.0f || newMenuX > 640.0f || newMenuY < 0.0f || newMenuY > 480.0f) {
        POINT outside = { (LONG)floorf(newMenuX * width / 640.0f), (LONG)floorf(newMenuY * height / 480.0f) };
        if (newMenuX < 0.0f && outside.x > -1) outside.x = -1;
        else if (newMenuX > 640.0f && outside.x < width) outside.x = width;
        if (newMenuY < 0.0f && outside.y > -1) outside.y = -1;
        else if (newMenuY > 480.0f && outside.y < height) outside.y = height;
        ClientToScreen(win_hwnd, &outside);

        // Only if there is a screen: at the edge of the desktop the menu cursor stays in the window
        if (MonitorFromPoint(outside, MONITOR_DEFAULTTONULL)) {
            // Moved while it is hidden and shown later (WINDOW_MENU_CURSOR_RELEASING)
            SetCursorPos(outside.x, outside.y);
            window_menuCursorStep = WINDOW_MENU_CURSOR_RELEASING;
            window_menuCursorStepTime = GetTickCount();
            if (m_debug->value.boolean)
                Com_Printf("Menu cursor released at (%.2f %.2f)\n", newMenuX, newMenuY);

            // Out of the menus: nothing is hovered and the menu cursor is not drawn at the edge
            Mouse_SetMenuCursorPos(newMenuX < 0.0f ? -100.0f : newMenuX > 640.0f ? 740.0f : newMenuX,
                                   newMenuY < 0.0f ? -100.0f : newMenuY > 480.0f ? 580.0f : newMenuY);
            return;
        }

        window_clampMenuCursor(&newMenuX, &newMenuY);
    }

    Mouse_SetMenuCursorPos(newMenuX, newMenuY);
}

void Mouse_ProcessMovement() {

    POINT cursorPoint;
    GetCursorPos(&cursorPoint);

    // Get the cursor position relative to the window client area (inner window)
    POINT cursorRelativePoint = cursorPoint;
    ScreenToClient(win_hwnd, &cursorRelativePoint);

    RECT clientRect;
    GetClientRect(win_hwnd, &clientRect); // Get the inner area of the window

    // in_menu = if we control menu cursor
    bool in_menu = ((cls_keyCatchers & KEYCATCH_UI) != 0 && !cl_bypassMouseInput->value.boolean && m_enable->value.boolean) || clientState < CLIENT_STATE_PRIMED;
    bool menu_changed = in_menu != in_menu_last;
    in_menu_last = in_menu;

    // For the options menu: the menu cursor is the cursor of Windows now, the row of m_menuSensitivity is disabled
    bool desktopCursor = !r_fullscreen->value.boolean && m_useDesktopCursor->value.boolean;
    if (ui_desktopCursor->value.boolean != desktopCursor)
        Dvar_SetBool(ui_desktopCursor, desktopCursor);

    // m_useDesktopCursor was changed (in the options, with the menu cursor on its row): the cursor of Windows is not
    // where the other way expects it
    bool desktopCursorChanged = desktopCursor != window_desktopCursorLast;
    window_desktopCursorLast = desktopCursor;

    // Menu of a windowed game: by the cursor of Windows, or by the steps of the captured mouse
    if (in_menu && !r_fullscreen->value.boolean) {
        int width = clientRect.right - clientRect.left;
        int height = clientRect.bottom - clientRect.top;
        if (desktopCursor)
            window_moveMenuCursorByDesktop(cursorRelativePoint, width, height, menu_changed || desktopCursorChanged);
        else
            window_moveMenuCursorByMouse(cursorPoint, cursorRelativePoint, width, height, desktopCursorChanged);

    // Fullscreen menu or windowed game, use centering offset method
    } else {

        // The menu was closed while its cursor was handed over (windowed menu): the cursor of Windows is not in the
        // center of the window yet, the way to it is not a move of the mouse
        if (window_menuCursorStep != WINDOW_MENU_CURSOR_NONE) {
            window_menuCursorStep = WINDOW_MENU_CURSOR_NONE;
            if (mouse_ingameMouseActive) {
                SetCursorPos(mouse_center_x, mouse_center_y);
                window_discardMouseOffset();
                return;
            }
        }

        // Menu has been opened or closed
        if (menu_changed) {
            // In windowed mode the system cursor is not in center, avoid artificial movement
            if (!r_fullscreen->value.boolean) {
                cursorPoint.x = mouse_center_x;
                cursorPoint.y = mouse_center_y;
            }
        }

        // The game does not have the mouse (the cursor of Windows is used): the steps of the raw input are not a move
        // of the view, kept they turned it when the game took the mouse again
        if (mouse_ingameMouseActive == 0)
            window_discardMouseOffset();

        // If the window is not active, deactivate the ingame cursor if it's active
        if (!mouse_windowIsActive || GetForegroundWindow() != win_hwnd)
        {
            Mouse_DeactivateIngameCursor();
            return;
        }

        // Activate the ingame cursor if it's not active yet
        if (mouse_ingameMouseActive == 0) {

            // Cursor is outside the inner area of the window
            if (r_fullscreen->value.boolean == false) {
                bool cursorIsOutside = 
                    cursorRelativePoint.x <= clientRect.left || cursorRelativePoint.x >= clientRect.right || 
                    cursorRelativePoint.y <= clientRect.top || cursorRelativePoint.y >= clientRect.bottom;
                if (cursorIsOutside)
                    return;
            }

            Mouse_ActivateIngameCursor();

            SetCursorPos(mouse_center_x, mouse_center_y);

            mouse_ingameMouseActive = 1;
            return;
        }

        int32_t x_offset, y_offset;
        window_readMouseOffset(cursorPoint, &x_offset, &y_offset);

        // Mouse movement is bypassed
        if (!m_enable->value.boolean) {
            return;
        }

        if (in_menu) {

            // A step of the mouse moves the cursor by one unit of the 640x480 screen like in vanilla (2.5 pixels of a
            // 1600 wide screen): the same speed on every resolution, the one the players know.
            // CoD2x: multiplied by m_menuSensitivity, the cursor keeps the fractions of a unit (a lower value moves it
            // by less than a unit, down to a pixel).
            float menuX, menuY;
            window_getMenuCursor(&menuX, &menuY);
            float newMenuX = menuX + x_offset * m_menuSensitivity->value.decimal;
            float newMenuY = menuY + y_offset * m_menuSensitivity->value.decimal;

            // Make sure the cursor is inside the window
            window_clampMenuCursor(&newMenuX, &newMenuY);

            Mouse_SetMenuCursorPos(newMenuX, newMenuY);

        // In game
        } else {
            // 2 dimensional array of mouse offsets used for mouse filtering and game movement
            // index is being swapped between 0 and 1
            mouse_offset_x_arr[mouse_offset_index] += x_offset;
            mouse_offset_y_arr[mouse_offset_index] += y_offset;
        }
    }
}


// 00464b30
void Mouse_Loop()
{
    if (!win_hwnd)
        return;

    rinput_mouseLoop();

    if (mouse_isEnabled)
    {
        Mouse_ProcessMovement();
    }
}




/** Remembers the size of the windowed game window (with borders) for window_getMonitorOfWindow. */
static void window_rememberSize(HWND hwnd) {
    RECT rect;
    if (GetWindowRect(hwnd, &rect) && rect.right > rect.left && rect.bottom > rect.top) {
        window_lastWidth = rect.right - rect.left;
        window_lastHeight = rect.bottom - rect.top;
    }
}

/**
 * The monitor of the windowed game: the one with the largest part of the window, the primary one for a window outside of
 * all monitors (R_CreateWindow moves it there).
 *
 * Vanilla took the monitor under the outer corner of the window (vid_xpos, vid_ypos). The corner includes the invisible
 * resize border, so a window at the left or top edge of a monitor (x = -8) has it on the neighbour monitor. The renderer
 * lists the resolutions (r_mode) of that monitor, the saved r_mode is not among them and is replaced by the first one:
 * next to a portrait 1080x1920 monitor the game started as 664x1176.
 *
 * The window does not exist yet (and its resolution is known only after the monitor), so its size is the one of the
 * last window (vid_restart), or the one of the saved r_mode (start of the game), or 640x480.
 */
static HMONITOR window_getMonitorOfWindow() {
    int width = window_lastWidth;
    int height = window_lastHeight;

    if (width <= 0 || height <= 0) {
        int clientWidth = 640;
        int clientHeight = 480;

        // Before the renderer registers r_mode as a list, it is a text of the config or of the command line ("1280x720").
        // Later its strings are in the renderer DLL, which is unloaded at this point of vid_restart - not read then.
        dvar_t* mode = Dvar_GetDvarByName("r_mode");
        if (mode && mode->type == DVAR_TYPE_STRING && mode->value.string) {
            int w, h;
            if (sscanf(mode->value.string, "%ix%i", &w, &h) == 2 && w >= 640 && h >= 480 && w <= 16384 && h <= 16384) {
                clientWidth = w;
                clientHeight = h;
            }
        }

        RECT rect = {0, 0, clientWidth, clientHeight};
        AdjustWindowRectEx(&rect, WINDOW_STYLE, FALSE, 0);
        width = rect.right - rect.left;
        height = rect.bottom - rect.top;
    }

    int x = vid_xpos->value.integer;
    int y = vid_ypos->value.integer;
    RECT windowRect = {x, y, x + width, y + height};

    HMONITOR monitor = MonitorFromRect(&windowRect, MONITOR_DEFAULTTONULL);
    if (!monitor)
        monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    return monitor;
}

/**
 * Hook of the call in R_GetMonitor (it selects the Direct3D adapter, whose display modes become the list of r_mode and
 * r_displayRefresh), also called for the borderless window.
 */
// 100127d0 (gfx)    HMONITOR R_GetMonitorFromCvars()
static HMONITOR R_GetMonitorFromCvars() {
    // CoD2x: windowed, the monitor with the largest part of the window instead of the one under its outer corner
    if (!r_fullscreen->value.boolean)
        return window_getMonitorOfWindow();
    // CoD2x: End

    // Call the original function (fullscreen: the monitor of r_monitor)
    return ((HMONITOR (__cdecl*)())(gfx_module_addr + 0x000127d0))();
}


// The original window procedure of the game
#define MainWndProc_Original ((LRESULT (CALLBACK *)(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam))0x00468db0)

// 00468db0
LRESULT CALLBACK CoD2WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    bool callOriginal = true;

    switch (uMsg)
    {
        case WM_CREATE: {
            win_hwnd = hwnd;
            win_wheelRool = RegisterWindowMessageA("MSWHEEL_ROLLMSG");

            callOriginal = false;        
            break;
        }


        case WM_CLOSE: {
            // Prevent the window from closing
            if (demo_getDemoForUpload()) {
                demo_scheduleCloseAfterUpload();
                return 0;
            }
            break; // allow default handling
        }


        case WM_DESTROY: {
            rinput_onMainWindowDestroy();

            win_hwnd = NULL;

            callOriginal = false;
            break;
        }

        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP: 
        case WM_RBUTTONDOWN: 
        case WM_RBUTTONUP: 
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP: 
        {
            // In windowed borderless mode the menu cursor is based on the system cursor.
            // Since we are hiding the system cursor, it wont automatically activate the window when clicking, so do it manually
            if (r_fullscreen->value.boolean == 0 && !win_isActivated) {
                SetForegroundWindow(hwnd);
            }
            break;
        }


        case WM_GETMINMAXINFO: {
            MINMAXINFO* pMinMaxInfo = (MINMAXINFO*)lParam;

            // Set minimum width and height for the client area
            RECT rect = {0, 0, minWidth, minHeight};
            AdjustWindowRect(&rect, WS_GROUP | WS_CAPTION | WS_SYSMENU | WS_OVERLAPPEDWINDOW, FALSE);

            pMinMaxInfo->ptMinTrackSize.x = rect.right - rect.left; // Minimum width
            pMinMaxInfo->ptMinTrackSize.y = rect.bottom - rect.top; // Minimum height

            return 0;
        }

        // Called when the window is moved
        case WM_MOVE: {
            // Windowed mode, ignore minimized window - Windows moves it to (-32000, -32000) which must not be saved into vid_xpos / vid_ypos
            if (r_fullscreen->value.boolean == 0 && !IsIconic(hwnd))
            {
                int xPos = (int)(short)LOWORD(lParam); // X-coordinate
                int yPos = (int)(short)HIWORD(lParam); // Y-coordinate
                RECT rect;
                if (GetWindowRect(hwnd, &rect)) { // Full 32-bit coordinate possible on high-DPI screens
                    xPos = rect.left; 
                    yPos = rect.top;
                }

                Dvar_SetInt(vid_xpos, xPos);
                Dvar_SetInt(vid_ypos, yPos);

                vid_xpos->modified = false;
                vid_ypos->modified = false;

                window_rememberSize(hwnd);

                if (win_isActivated)
                    mouse_windowIsActive = 1;
            }

            // Original function also contained logic to handle hiding the cursor, thats removed now

            callOriginal = false;

            break;
        }

        // Called when the window is resized
        case WM_SIZE: {
            if (r_fullscreen->value.boolean == 0 && !IsIconic(hwnd))
                window_rememberSize(hwnd);
            break;
        }

        // Called when the window is activated or deactivated with minimized state
        case WM_ACTIVATE: {
			bool bActivated = LOWORD(wParam) != WA_INACTIVE; // was activated (WA_ACTIVE or WA_CLICKACTIVE, not WA_INACTIVE)
			bool bMinimized = HIWORD(wParam) != 0;

            win_isMinimized = bMinimized;

            // Something with bindlist
            ((void (*)())0x0040bd50)();

            if (bActivated && bMinimized == 0) {
                win_isActivated = 1;              
                ((void (*)())0x0042c600)(); // Com_TouchMemory();

                logger_add("Window activated");
            } else {
                win_isActivated = 0;

                logger_add("Window deactivated / minimized");
            }

            mouse_windowIsActive = win_isActivated;

            if (!win_isActivated)
                Mouse_DeactivateIngameCursor();

            // Original function also contained logic to handle hiding the cursor, thats removed now as its handled in Mouse_Loop

            callOriginal = false;

            break;
        }

        case WM_INPUT: {
            rinput_onInput(lParam);
            break;
        }

        case WM_CHAR: {
            // CoD2x: the typed character in the code page of the fonts (chat between languages, charset.cpp)
            char chars[8];
            int count = charset_convertTypedChar((uint32_t)wParam, chars, sizeof(chars));
            if (count >= 0) {
                for (int i = 0; i < count; i++)
                    MainWndProc_Original(hwnd, uMsg, (uint8_t)chars[i], lParam);
                return 0;
            }
            // CoD2x: End
            break;
        }

        // The original sets the idle priority when the window loses the focus and the normal one when it gets it back (r_autopriority).
        // CoD2x: r_autopriority is removed, the priority is only set by com_priority (affinity.cpp).
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            callOriginal = false;
            break;
        }

    }

    if (!callOriginal) {
        return DefWindowProcA(hwnd, uMsg, wParam, lParam);
    }

    // Call the original function
	LRESULT ret = MainWndProc_Original(hwnd, uMsg, wParam, lParam);

    return ret;
}


struct GfxWindowParms
{
    HWND hwnd;
    int32_t hz;
    int32_t fullscreen;
    int32_t x;
    int32_t y;
    int32_t renderWidth;
    int32_t renderHeight;
    int32_t unk;
    int32_t aaSamples;
};



bool window_doBorderless(int renderWidth, int renderHeight, LONG *windowX, LONG *windowY) {
    bool doBorderless = false;

    // The monitor the game is displayed on according to r_monitor / vid_xpos / vid_ypos, the same one the renderer lists the resolutions of
    HMONITOR hMonitor = R_GetMonitorFromCvars();

    MONITORINFO monitorInfo;
    ZeroMemory(&monitorInfo, sizeof(MONITORINFO));
    monitorInfo.cbSize = sizeof(MONITORINFO);
    if (!GetMonitorInfoA(hMonitor, &monitorInfo)) {
        Com_Printf("Couldn't get monitor info for borderless window.");
    } else {
        int monitorWidth = monitorInfo.rcMonitor.right - monitorInfo.rcMonitor.left;
        int monitorHeight = monitorInfo.rcMonitor.bottom - monitorInfo.rcMonitor.top;

        // Check if monitor resolutions match the required game resolution
        if (monitorWidth == renderWidth && monitorHeight == renderHeight) {
            *windowX = monitorInfo.rcMonitor.left;
            *windowY = monitorInfo.rcMonitor.top;
            doBorderless = true;
        }
    }
    return doBorderless;
}


// 10012a80
// Function called in R_Init
int R_CreateWindow()
{
    // Load data from esi register using assembly
    struct GfxWindowParms* windowInfo;
    __asm__ ("movl %%esi, %0\n\t" : "=m"(windowInfo));

    int wsExStyle;
    int wsStyle;
    RECT rect;

    if (r_fullscreen_rendered->value.boolean) // Fullscreen
    {
        Com_Printf("Attempting %i x %i fullscreen with 32 bpp at %i hz\n", windowInfo->renderWidth, windowInfo->renderHeight, windowInfo->hz);
        wsExStyle = WS_EX_TOPMOST;
        wsStyle = WS_POPUP;
        windowInfo->fullscreen = 1; 
    }
    else
    {
        POINT borderlessPoint = {0, 0};
        bool doBorderless = window_doBorderless(windowInfo->renderWidth, windowInfo->renderHeight, &borderlessPoint.x, &borderlessPoint.y);

        if (doBorderless) {
            Com_Printf("Attempting %i x %i borderless window at (%i, %i)\n", windowInfo->renderWidth, windowInfo->renderHeight, borderlessPoint.x, borderlessPoint.y);               
            wsExStyle = 0;
            wsStyle = WS_POPUP; // hide the border
            windowInfo->x = borderlessPoint.x;
            windowInfo->y = borderlessPoint.y;
        } else {
            Com_Printf("Attempting %i x %i window at (%i, %i)\n", windowInfo->renderWidth, windowInfo->renderHeight, windowInfo->x, windowInfo->y);
            wsExStyle = 0;
            wsStyle = WINDOW_STYLE;
            // WS_CAPTION: Adds a title bar to the window.
            // WS_SYSMENU: Adds a window menu on the title bar. (Restore, Move, Size, Minimize, Maximize, Close)
            // WS_OVERLAPPEDWINDOW: Add resizing, minimizing, maximizing, and other standard features.
        }      
        windowInfo->fullscreen = 0;
    }

    minWidth = windowInfo->renderWidth;
    minHeight = windowInfo->renderHeight;

    // Calculates the required size of the window rectangle, based on the desired size of the client rectangle.
    rect.left = 0;
    rect.right = windowInfo->renderWidth;
    rect.top = 0;
    rect.bottom = windowInfo->renderHeight;
    AdjustWindowRectEx(&rect, wsStyle, 0, wsExStyle); // we provide required size, it returns the size of the full window rectangle including borders

    // Make sure the window is visible on some monitor
    // The saved position might be invalid (e.g. (-32000, -32000) saved from minimized window or a disconnected monitor)
    // Creating the window there results in window with wrong size and stretched image
    if (!windowInfo->fullscreen) {
        RECT windowRect = {windowInfo->x, windowInfo->y, windowInfo->x + (rect.right - rect.left), windowInfo->y + (rect.bottom - rect.top)};
        if (MonitorFromRect(&windowRect, MONITOR_DEFAULTTONULL) == NULL) {
            MONITORINFO monitorInfo;
            ZeroMemory(&monitorInfo, sizeof(MONITORINFO));
            monitorInfo.cbSize = sizeof(MONITORINFO);
            if (GetMonitorInfoA(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitorInfo)) {
                windowInfo->x = monitorInfo.rcWork.left;
                windowInfo->y = monitorInfo.rcWork.top;
            } else {
                windowInfo->x = 0;
                windowInfo->y = 0;
            }
            Com_Printf("Window position is outside of all monitors, moving to (%i, %i)\n", windowInfo->x, windowInfo->y);
        }
    }

    windowInfo->hwnd = CreateWindowExA(wsExStyle, "CoD2", "Call of Duty 2x Multiplayer", wsStyle, windowInfo->x, windowInfo->y,
                           rect.right - rect.left, rect.bottom - rect.top, 0, 0, GetModuleHandleA(nullptr), 0);

    if (!windowInfo->hwnd)
    {
        Com_Printf("Couldn't create a window.\n");
        return 0;
    }

    Com_Printf("Game window successfully created.\n");
    
    return 1;
}




/** Called every frame at the start of the frame. */
void window_frame() {

    // Player disconnected from the server
    if (clientState != window_clientStateLast && clientState == CLIENT_STATE_CONNECTED) {
        Dvar_SetBool(m_enable, true); // enable mouse movement
    }

    // First frame
    if (window_clientStateLast == -1) {
        window_clientStateLast = clientState; // set it now to avoid running this code again (Com_Error jumps to exception handler)
      
        // Check if sound is initialized properly
        if (dedicated->value.integer == 0 && *(int*)0xc94ed4 == 0) {
            Com_Error(ERR_DROP, "Sound system failed to initialize.\n\nThe game might crash at any time.\nPlease check your sound drivers.");
        }
    }

    window_clientStateLast = clientState;
}


/**
 * Hook for the call to R_UsedCachedStaticModelSurface at gfx_d3d_mp_x86_s.dll+0x0001f53f.
 *
 * The function performs a doubly-linked LRU move-to-front for a Static Model Cache.
 * 
 * arg1 (eax): pointer/offset somewhere within a cache array entry
 * data_108eab00: base address of the cache array (array of 0x188-byte entries)
 *
 * The function normalizes arg1 to the start of its cache entry:
 *   index = (arg1 - data_108eab00) / 0x188       (using magic multiply 0x5397829d)
 *   normalized_ptr = index * 0x188 + data_108eab00
 *
 * Cache entry structure (0x188 = 392 bytes total):
 *   +0x0  prev       (SMCNode* - LRU list previous)
 *   +0x4  next       (SMCNode* - LRU list next)
 *   +0x8  frameData  (int - frame counter from frontEndDataOut)
 *   +0xC  ...        (380 more bytes of cached surface data)
 *
 * Crash at 0x0002bd23 (since 1.4.3.2):
 *   mov ecx, [eax+4]   ; ecx = node->next
 *   mov [ecx], edx     ; ACCESS_VIOLATION because ecx (next) == NULL
 *
 * Root cause: R_CacheStaticModelSurface can return a cache entry whose next/prev
 * pointers are still zero (never linked into the LRU list), so unlink crashes.
 *
 * Fix: normalize arg1, check next/prev for NULL, skip if unlinked.
 */

struct SMCNode {
    SMCNode* prev;      // +0x0 LRU list previous pointer
    SMCNode* next;      // +0x4 LRU list next pointer
    int      frameData; // +0x8 Frame counter
    char cachedData[0x17c];
};

// VA 0x108eab00 - 0x10000000 (preferred base) = RVA 0x008eab00
#define SMC_CACHE_BASE      (gfx_module_addr + 0x008eab00u)
#define SMC_ENTRY_SIZE      0x188  // 392 bytes per cache entry

static void* hook_R_UsedCachedStaticModelSurface()
{
    uintptr_t arg1;  // Pointer passed in eax (may point anywhere within a cache entry)
    ASM(movr, arg1, "eax");

    // Normalize arg1 to the start of its 0x188-byte cache entry.
    // Original uses: index = (arg1 - base) / 0x188 via magic multiply 0x5397829d.
    // We use simple integer division (slower but correct, only runs on NULL check path).
    uintptr_t offset = arg1 - SMC_CACHE_BASE;
    uintptr_t index = offset / SMC_ENTRY_SIZE;
    SMCNode* node = (SMCNode*)(SMC_CACHE_BASE + index * SMC_ENTRY_SIZE);

    // If the cache entry isn't linked into the LRU list yet, skip to avoid crash.
    if (node->next == NULL || node->prev == NULL)
        return node;

    // Call the original function for the normal path (pass original arg1).
    void* ret;
    ASM_CALL(RETURN(ret), (gfx_module_addr + 0x0002bcf0u), 0, EAX(arg1));
    return ret;
}

#undef SMC_CACHE_BASE
#undef SMC_ENTRY_SIZE


// The Direct3D device is lost, set by the renderer (Present or TestCooperativeLevel failed) until the device is recovered
#define d3d_device_lost     (*((bool*)(gfx_module_addr + 0x001d492c)))

// 10013960 (gfx)    bool R_RecoverLostDevice()
static bool R_RecoverLostDevice()
{
    // CoD2x: IDirect3DDevice9::Reset returns D3DERR_INVALIDCALL when it is called from another thread than the one of the game window,
    // so a device lost in the middle of a frame on the render thread (r_smp_backend) could never be recovered ("DirectX encountered
    // an unrecoverable error"). The render thread skips the frame like when the device is still lost: d3d_device_lost stays set,
    // so R_EndFrame_Internal runs the next frame on the main thread, which resets the device.
    if (thread_isNotMain())
        return false;
    // CoD2x: End

    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), (gfx_module_addr + 0x00013960), 0);
    bool recovered = (ret & 0xff) != 0;

    // CoD2x: RB_ExecuteRenderCommands goes on and draws the frame, but its render commands were made before the recovery released
    // and created everything again: their static model surfaces point into the static model cache, which is empty now
    // (R_ShutdownStaticModelCache), and the index read from a free cache entry is a pointer of its list - a crash in Com_Memcpy
    // called by RB_TessStaticModelCached (gfx_d3d_mp_x86_s.dll+0x0005EF40). The frame is drawn without its commands like the
    // frames while the device is lost, the rest of the function runs as before. Only the main thread gets here: the frame is
    // frontEndDataOut (R_EndFrame_Internal, R_EndDebugFrame).
    if (recovered)
        ((GfxCmdHeader*)frontEndDataOut->commands.cmds)->id = 0;    // the end of the commands
    // CoD2x: End

    return recovered;
}


#if DEBUG
// debug_deviceLost - marks the Direct3D device as lost (debug builds): the renderer recovers it in this frame like after Alt+Tab
// in fullscreen (everything is released, IDirect3DDevice9::Reset, everything is created again). Works in a window, the test of
// the recovery (tests/test_devicelost.py) must not switch the user's desktop to fullscreen.
static void window_debugDeviceLost_cmd() {
    if (!gfx_module_addr) {
        Com_Printf("debug_deviceLost: no renderer\n");
        return;
    }
    d3d_device_lost = true;
    Com_Printf("debug_deviceLost: the device is marked as lost\n");
}

// No-focus mode of the debug game, "+set win_noFocus 1" on the command line (the automated tests, tests/testlib.py):
// a started game does not take the focus of the application the user works in and its windows (console, splash screen,
// game window) stay under the other windows. The game runs as one that lost the focus, until the player picks it
// (its button on the taskbar, Alt+Tab, a click into it).
static HWND window_noFocusForeground = NULL;    // the window of another application that had the focus last
static bool window_noFocusInMessages = false;   // the game reads its messages now

static bool window_isOwnWindow(HWND hwnd) {
    DWORD processId = 0;
    return hwnd && GetWindowThreadProcessId(hwnd, &processId) && processId == GetCurrentProcessId();
}

// PeekMessageA and GetMessageA of the game: an activation the player asks for comes while the game reads its messages,
// the ones the game asks for itself (ShowWindow, SetFocus, SetWindowPos, SetForegroundWindow) do not
static BOOL WINAPI window_noFocusPeekMessage(LPMSG msg, HWND hwnd, UINT min, UINT max, UINT remove) {
    HWND foreground = GetForegroundWindow();
    if (foreground && !window_isOwnWindow(foreground))
        window_noFocusForeground = foreground;

    window_noFocusInMessages = true;
    BOOL result = PeekMessageA(msg, hwnd, min, max, remove);
    window_noFocusInMessages = false;
    return result;
}

static BOOL WINAPI window_noFocusGetMessage(LPMSG msg, HWND hwnd, UINT min, UINT max) {
    window_noFocusInMessages = true;
    BOOL result = GetMessageA(msg, hwnd, min, max);
    window_noFocusInMessages = false;
    return result;
}

// Hook of the activations of the windows of the game (WH_CBT): the ones the game asks for itself are refused
static LRESULT CALLBACK window_noFocusHook(int code, WPARAM wParam, LPARAM lParam) {
    HWND foreground = GetForegroundWindow();

    // Asked by the player, or the player is in the game already
    if (code != HCBT_ACTIVATE || window_noFocusInMessages || window_isOwnWindow(foreground))
        return CallNextHookEx(NULL, code, wParam, lParam);

    // The window stays under the other windows
    SetWindowPos((HWND)wParam, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    // Windows already took the focus from the other application for the game: with the activation refused no
    // window would have it, so it is given back
    if (!foreground && IsWindow(window_noFocusForeground))
        SetForegroundWindow(window_noFocusForeground);
    return 1;
}

// Turns the mode on. The cvar is read from the command line: the first windows are created before the cvars of the
// command line are set.
static void window_noFocusPatch() {
    const char* cvar = strstr(GetCommandLineA(), " win_noFocus ");
    if (!cvar || !atoi(cvar + strlen(" win_noFocus ")))
        return;

    window_noFocusForeground = GetForegroundWindow();
    SetWindowsHookExA(WH_CBT, window_noFocusHook, NULL, GetCurrentThreadId());  // the windows are created by this thread
    patch_int32(0x0059330c, (unsigned int)&window_noFocusPeekMessage);          // PeekMessageA in the imports of the game
    patch_int32(0x00593278, (unsigned int)&window_noFocusGetMessage);           // GetMessageA
}
#endif

// Called when the game loaded the renderer DLL
void window_rendered() {

    // Patch the function that creates the window
    patch_call(gfx_module_addr + 0x00012d69, (unsigned int)R_CreateWindow);

    // The monitor of the windowed game is the one with the largest part of the window
    // 10012834  e897ffffff  call R_GetMonitorFromCvars   (in R_GetMonitor, the only call)
    patch_call(gfx_module_addr + 0x00012834, (unsigned int)R_GetMonitorFromCvars);

    // Fix crash in R_UsedCachedStaticModelSurface when node->next/prev is NULL
    // (ACCESS_VIOLATION at gfx+0x0002bd23, call site at gfx+0x0001f53f, since 1.4.3.2)
    patch_call(gfx_module_addr + 0x0001f53f, (unsigned int)hook_R_UsedCachedStaticModelSurface);

    // Recover a lost device only on the main thread, Reset fails on the render thread
    // 10034140  e81bf8fdff  call R_RecoverLostDevice   (in RB_ExecuteRenderCommands, the only call)
    patch_call(gfx_module_addr + 0x00034140, (unsigned int)R_RecoverLostDevice);

    // Change flags of r_fullscreen cvar - removed original DVAR_ROM flag - now user can change the value
    patch_int32(gfx_module_addr + 0x000ba43 + 1, (DVAR_ARCHIVE | DVAR_LATCH | DVAR_CHANGEABLE_RESET | DVAR_RENDERER));

}

/** Called before hot reload. */
void window_unload() {
    #if DEBUG
    Cmd_RemoveCommand("debug_deviceLost");
    #endif
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void window_init() {
    // We need to register cvars here to fix the issue caused by registering cvars in renderer that are also referenced in CoD2MP_s.exe
    // Cvars that get first registered in renderer DLL have strings allocated in renderer DLL, so when vid_restart is called, the renderer DLL is unloaded and the strings are freed.
    // So we need to register the cvars in this DLL where the strings will be allocated for the whole time of the game.
    vid_xpos = Dvar_RegisterInt("vid_xpos", 3, -100000, 100000, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    vid_ypos = Dvar_RegisterInt("vid_ypos", 22, -100000, 100000, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    r_fullscreen = Dvar_RegisterBool("r_fullscreen", true, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_LATCH | DVAR_CHANGEABLE_RESET));
    
    m_enable = Dvar_RegisterBool("m_enable", true, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    m_debug = Dvar_RegisterBool("m_debug", false, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    m_menuSensitivity = Dvar_RegisterFloat("m_menuSensitivity", 1.0f, 0.1f, 10.0f, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    m_useDesktopCursor = Dvar_RegisterBool("m_useDesktopCursor", false, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    ui_desktopCursor = Dvar_RegisterBool("ui_desktopCursor", false, (enum dvarFlags_e)0);

    #if DEBUG
    // Only the value of the command line is used (window_noFocusPatch), a change in the running game does nothing
    Dvar_RegisterBool("win_noFocus", false, (enum dvarFlags_e)0);
    Cmd_AddCommand("debug_deviceLost", window_debugDeviceLost_cmd);
    #endif
}

/** Called before the entry point is called. Used to patch the memory. */
void window_patch() {
    // Hook the game window procedure
    patch_int32(0x004663D1 + 4, (unsigned int)&CoD2WindowProc);

    // Hook calls of functions processing mouse movement
    patch_call(0x0040932e, (unsigned int)&Mouse_Loop);
    patch_call(0x0040f787, (unsigned int)&Mouse_Loop);
    patch_call(0x0043512e, (unsigned int)&Mouse_Loop);

    // UI_Refresh: the cursor of the menus at its place with the fractions
    patch_call(0x005325b3, (unsigned int)&window_drawMenuCursor);

    #if DEBUG
    window_noFocusPatch();
    #endif
}