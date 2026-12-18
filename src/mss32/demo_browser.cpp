/*
 * Menu Demos (ui_mp/cod2x_demos.menu of iw_CoD2x_02, opened from the main menu): list of the recorded demos with their
 * details; plays, renames and deletes them.
 *
 * List
 * The folders "demos" of main and of all the mods (in <fs_basepath> and <fs_homepath>) are searched with their subfolders
 * each time the menu is opened. The files are found (demo_files.cpp) and read (demo_info.cpp) by a thread
 * of this module, which knows nothing of the engine: the menu shows the names at once and the details as they are read, the
 * newest demos first. The details are remembered by the path, size and time of the file.
 * The rows are the list box with the feeder FEEDER_DEMOS: UI_FeederCount is hooked here, the texts of the columns in
 * server_browser.cpp. The game keeps the selected row in the menu item, it is read from there every frame.
 *
 * Commands
 * The buttons run "demo_browser <action>". A server can run commands on the client too, so they work only while the menu
 * is open, and a question only while its popup is open.
 *
 * Play
 * The demo is played in the web browser (web_demo.cpp), the game does not change. The command "demo" still plays in the game.
 *
 * Names of the files are in no console command and in no format string.
 */

#define _WIN32_WINNT 0x0600 // IFileOperation
#include "demo_browser.h"

#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

#include "shared.h"
#include "charset.h"
#include "chat.h"
#include "demo_files.h"
#include "drawing.h"
#include "language.h"
#include "ownerdraw.h"
#include "server_browser.h"
#include "text.h"
#include "web_demo.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_file.h"
#include "../shared/cod2_menu.h"

#define DEMO_MENU               "cod2x_demos"
#define DEMO_MENU_CONFIRM       "cod2x_demos_confirm"
#define DEMO_MENU_MESSAGE       "cod2x_demos_message"
#define DEMO_MENU_RENAME        "cod2x_demos_rename"

#define K_ENTER                 13
#define K_ESCAPE                27
#define K_UPARROW               154
#define K_DOWNARROW             155
#define K_F5                    171

enum demoColumn_e {
    DEMO_COLUMN_NAME,
    DEMO_COLUMN_MAP,
    DEMO_COLUMN_PLAYER,
    DEMO_COLUMN_SERVER,
    DEMO_COLUMN_DATE,
    DEMO_COLUMN_LENGTH,
    DEMO_COLUMN_COUNT
};

// A demo of the list: the file and its texts in the encoding of the texts of the game
struct demoEntry_t {
    demoFile_t file;
    std::string texts[DEMO_COLUMN_COUNT];
    std::wstring sortKeys[DEMO_COLUMN_COUNT];   // of the texts, in lower case
    std::string mapName;            // name of the map for the player
};

static dvar_t* ui_demoBrowserFilterText;
static dvar_t* ui_demoBrowserName;          // the new name in the popup Rename
static dvar_t* ui_demoBrowserSort;          // number of the sorted column, the menu highlights it
static dvar_t* ui_demoBrowserStatus;        // "Demos: 128"

static std::vector<demoEntry_t> demo_browser_entries;
static std::vector<int> demo_browser_rows;              // the entries of the list, filtered and sorted
static std::wstring demo_browser_selectedPath;
static bool demo_browser_sortDescending = true;
static bool demo_browser_rowsChanged = false;           // the rows have to be made again
static int demo_browser_rowsTime = 0;                   // when they were made
static bool demo_browser_isReading = false;

// Popups
static std::string demo_browser_popupText;
static std::string demo_browser_popupName;              // name of the demo under the text


// ======================================================================================================
// Thread - no engine functions here
// ======================================================================================================

// Shared with the thread, guarded by demo_browser_lock
struct demoShared_t {
    // Requests
    bool quit = false;
    bool scan = false;                              // search the folders
    std::vector<std::wstring> rootPaths;            // of the game: fs_basepath, fs_homepath
    std::wstring deletePath;
    // Results
    bool hasFiles = false;                          // files is a new list
    std::vector<demoFile_t> files;
    std::vector<std::pair<size_t, demoInfo_t>> infos; // details by the index in the last list
    bool isDone = false;                            // everything is read
    bool hasDeleteResult = false;
    HRESULT deleteResult = S_OK;
};
static demoShared_t demo_browser_shared;
static CRITICAL_SECTION demo_browser_lock;
static HANDLE demo_browser_thread = NULL;
static HANDLE demo_browser_event = NULL;            // a request was made

struct demoLock_t {
    demoLock_t() { EnterCriticalSection(&demo_browser_lock); }
    ~demoLock_t() { LeaveCriticalSection(&demo_browser_lock); }
};

static bool demo_browser_hasRequest()
{
    demoLock_t lock;
    return demo_browser_shared.quit || demo_browser_shared.scan || !demo_browser_shared.deletePath.empty();
}

// Details of the demos that were read before
struct demoCache_t {
    uint64_t size;
    FILETIME time;
    demoInfo_t info;
};

/** Finds the demos and reads their details, stops when there is another request. */
static void demo_browser_threadScan(std::unordered_map<std::wstring, demoCache_t>& cache)
{
    std::vector<std::wstring> rootPaths;
    {
        demoLock_t lock;
        rootPaths = demo_browser_shared.rootPaths;
        demo_browser_shared.scan = false;
        demo_browser_shared.isDone = false;
    }

    std::vector<demoFile_t> files = demo_files_find(rootPaths);
    for (demoFile_t& file : files) {
        auto it = cache.find(file.path);
        if (it != cache.end() && it->second.size == file.size && CompareFileTime(&it->second.time, &file.time) == 0) {
            file.info = it->second.info;
            file.isRead = true;
        }
    }
    {
        demoLock_t lock;
        demo_browser_shared.files = files;
        demo_browser_shared.infos.clear();
        demo_browser_shared.hasFiles = true;
    }

    for (size_t i = 0; i < files.size(); i++) {
        if (files[i].isRead)
            continue;
        if (demo_browser_hasRequest())
            return;
        demoInfo_t info;
        std::wstring path = files[i].path;
        demo_info_read(path.c_str(), &info);
        cache[path] = { files[i].size, files[i].time, info };

        demoLock_t lock;
        demo_browser_shared.infos.push_back({ i, info });
    }

    demoLock_t lock;
    demo_browser_shared.isDone = true;
}

// Lets the deleted file go only into the recycle bin: Windows deletes a file that does not fit there for good
class demoRecycleSink_t : public IFileOperationProgressSink {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
        if (!IsEqualIID(riid, __uuidof(IUnknown)) && !IsEqualIID(riid, __uuidof(IFileOperationProgressSink))) {
            *object = NULL;
            return E_NOINTERFACE;
        }
        *object = this;
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }    // on the stack
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP StartOperations() override { return S_OK; }
    STDMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
    STDMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override { return flags & TSF_DELETE_RECYCLE_IF_POSSIBLE ? S_OK : E_ABORT; }
    STDMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT result, IShellItem*) override { m_result = result; return S_OK; }
    STDMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
    STDMETHODIMP ResetTimer() override { return S_OK; }
    STDMETHODIMP PauseTimer() override { return S_OK; }
    STDMETHODIMP ResumeTimer() override { return S_OK; }

    HRESULT m_result = E_ABORT;
};

/** Moves the file into the recycle bin, it is never deleted for good. */
static HRESULT demo_browser_recycle(const std::wstring& path)
{
    // A demo that is recorded, played or uploaded is open without the right to delete it
    HANDLE file = CreateFileW(path.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());
    CloseHandle(file);

    // Not imported, the DLL would not load on Windows XP
    typedef HRESULT (WINAPI *SHCreateItemFromParsingName_t)(PCWSTR path, IBindCtx* context, REFIID riid, void** object);
    auto createItem = (SHCreateItemFromParsingName_t)(void*)GetProcAddress(GetModuleHandleA("shell32.dll"), "SHCreateItemFromParsingName");
    if (!createItem)
        return E_NOTIMPL;

    IFileOperation* operation = NULL;
    IShellItem* item = NULL;
    demoRecycleSink_t sink;
    HRESULT result = CoCreateInstance(__uuidof(FileOperation), NULL, CLSCTX_ALL, __uuidof(IFileOperation), (void**)&operation);
    if (SUCCEEDED(result))
        result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOFX_EARLYFAILURE);
    if (SUCCEEDED(result))
        result = createItem(path.c_str(), NULL, __uuidof(IShellItem), (void**)&item);
    if (SUCCEEDED(result))
        result = operation->DeleteItem(item, &sink);
    if (SUCCEEDED(result))
        result = operation->PerformOperations();
    if (SUCCEEDED(result))
        result = sink.m_result;
    if (item)
        item->Release();
    if (operation)
        operation->Release();
    if (SUCCEEDED(result) && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        result = E_FAIL;
    if (SUCCEEDED(result))
        DeleteFileW((path + L".upload").c_str()); // the demo was waiting for its upload (demo.cpp)
    return result;
}

static DWORD WINAPI demo_browser_threadMain(void*)
{
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    std::unordered_map<std::wstring, demoCache_t> cache;
    while (true) {
        WaitForSingleObject(demo_browser_event, INFINITE);
        while (demo_browser_hasRequest()) {
            std::wstring deletePath;
            {
                demoLock_t lock;
                if (demo_browser_shared.quit) {
                    CoUninitialize();
                    return 0;
                }
                deletePath.swap(demo_browser_shared.deletePath);
            }
            if (!deletePath.empty()) {
                HRESULT result = demo_browser_recycle(deletePath);
                demoLock_t lock;
                demo_browser_shared.deleteResult = result;
                demo_browser_shared.hasDeleteResult = true;
                demo_browser_shared.scan = true; // also goes on with the reading the request stopped
            }
            demo_browser_threadScan(cache);
        }
    }
}


// ======================================================================================================
// Texts
// ======================================================================================================

static std::wstring demo_browser_toWide(UINT codePage, const char* text)
{
    int length = MultiByteToWideChar(codePage, 0, text, -1, NULL, 0);
    if (length <= 1)
        return L"";
    std::wstring wide(length, L'\0');
    MultiByteToWideChar(codePage, 0, text, -1, &wide[0], length);
    wide.resize(length - 1);
    return wide;
}

/** The text in the encoding of the texts of the game. */
static std::string demo_browser_toText(const std::wstring& wide)
{
    int length = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, NULL, 0, NULL, NULL);
    if (length <= 1)
        return "";
    std::string text(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &text[0], length, NULL, NULL);
    text.resize(length - 1);
    if (charset_isUtf8())
        return text;
    std::vector<char> converted(text.size() * 2 + 1);
    return chat_utf8ToCodePage(text.c_str(), converted.data(), (int)converted.size(), false) ? converted.data() : text;
}

static std::wstring demo_browser_toLower(std::wstring text)
{
    if (!text.empty())
        CharLowerBuffW(&text[0], (DWORD)text.size());
    return text;
}

/** Text of cod2x.str in the language of the game. */
static std::string demo_browser_translate(const char* reference)
{
    return UI_SafeTranslateString(reference);
}

/** The name of the file without the extension. */
static std::wstring demo_browser_getBaseName(const demoFile_t& file)
{
    return file.name.substr(0, file.name.size() - wcslen(DEMO_EXTENSION));
}

static std::string demo_browser_getDateText(const FILETIME& time)
{
    SYSTEMTIME utc, local;
    if (!FileTimeToSystemTime(&time, &utc) || !SystemTimeToTzSpecificLocalTime(NULL, &utc, &local))
        return "";
    char text[32];
    snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d", local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute);
    return text;
}

static std::string demo_browser_getLengthText(const demoInfo_t& info)
{
    if (info.durationMs < 0)
        return "";
    int seconds = info.durationMs / 1000;
    char text[32];
    if (seconds >= 3600)
        snprintf(text, sizeof(text), "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
        snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    return text;
}

/** Makes the texts of the demo after its file or details changed. */
static void demo_browser_updateEntry(demoEntry_t& entry)
{
    const demoFile_t& file = entry.file;
    entry.mapName = UI_GetMapDisplayName(file.info.map.c_str());
    entry.texts[DEMO_COLUMN_NAME] = demo_browser_toText(demo_browser_getBaseName(file));
    entry.texts[DEMO_COLUMN_MAP] = entry.mapName;
    entry.texts[DEMO_COLUMN_PLAYER] = server_browser_convertName(file.info.playerName);
    entry.texts[DEMO_COLUMN_SERVER] = server_browser_convertName(file.info.hostName);
    entry.texts[DEMO_COLUMN_DATE] = demo_browser_getDateText(file.time);
    entry.texts[DEMO_COLUMN_LENGTH] = demo_browser_getLengthText(file.info);
    if (file.isRead && !file.info.valid)
        entry.texts[DEMO_COLUMN_MAP] = demo_browser_translate("COD2X_DEMOS_DAMAGED");

    entry.sortKeys[DEMO_COLUMN_NAME] = demo_browser_toLower(demo_browser_getBaseName(file));
    for (int column : { DEMO_COLUMN_MAP, DEMO_COLUMN_PLAYER, DEMO_COLUMN_SERVER }) {
        wchar_t key[SERVER_BROWSER_TEXT_MAX];
        server_browser_normalize(entry.texts[column].c_str(), key, SERVER_BROWSER_TEXT_MAX);
        entry.sortKeys[column] = key;
    }
}


// ======================================================================================================
// Menu
// ======================================================================================================

/** The open menu with the name, NULL if it is not open. */
static menuDef_t* demo_browser_getOpenMenu(const char* name)
{
    displayContextDef_t* dc = ui_displayContext;
    if (!dc)
        return NULL;
    for (int i = 0; i < dc->openMenuCount && i < 16; i++) {
        menuDef_t* menu = dc->menuStack[i];
        if (menu && menu->window.name && _stricmp(menu->window.name, name) == 0)
            return menu;
    }
    return NULL;
}

/** The list of the open menu, NULL if it is not open. */
static itemDef_t* demo_browser_getList()
{
    menuDef_t* menu = demo_browser_getOpenMenu(DEMO_MENU);
    for (int i = 0; menu && i < menu->itemCount; i++) {
        if (menu->items[i]->special == FEEDER_DEMOS && menu->items[i]->listBoxData)
            return menu->items[i];
    }
    return NULL;
}

/** Runs the script commands ("open ...") in the open menu. */
static void demo_browser_runScript(const char* menuName, const char* script)
{
    menuDef_t* menu = demo_browser_getOpenMenu(menuName);
    if (menu && menu->itemCount > 0)
        Item_RunScript(ui_displayContext, menu->items[0], script);
}

/** The selected demo, NULL if there is none. */
static demoEntry_t* demo_browser_getSelected()
{
    for (int row : demo_browser_rows) {
        if (demo_browser_entries[row].file.path == demo_browser_selectedPath)
            return &demo_browser_entries[row];
    }
    return NULL;
}

/** Selects the row in the list; the list is scrolled to it. */
static void demo_browser_selectRow(int row)
{
    row = std::min(std::max(row, 0), std::max((int)demo_browser_rows.size() - 1, 0));
    demo_browser_selectedPath = row < (int)demo_browser_rows.size() ? demo_browser_entries[demo_browser_rows[row]].file.path : L"";

    itemDef_t* item = demo_browser_getList();
    if (!item)
        return;
    listBoxDef_t* listBox = (listBoxDef_t*)item->listBoxData;
    int visible = listBox->elementHeight > 0.0f ? (int)(item->window.rect.h / listBox->elementHeight) : 1;
    item->cursorPos = row;
    listBox->cursorPos = row;
    if (row < listBox->startPos)
        listBox->startPos = row;
    else if (row >= listBox->startPos + visible)
        listBox->startPos = row - visible + 1;
    listBox->startPos = std::max(std::min(listBox->startPos, (int)demo_browser_rows.size() - visible), 0);
}

static int demo_browser_getSelectedRow()
{
    for (size_t i = 0; i < demo_browser_rows.size(); i++) {
        if (demo_browser_entries[demo_browser_rows[i]].file.path == demo_browser_selectedPath)
            return (int)i;
    }
    return -1;
}

/** True if a < b in the order of the column. */
static bool demo_browser_isBefore(const demoEntry_t& a, const demoEntry_t& b, int column)
{
    int diff = 0;
    if (column == DEMO_COLUMN_LENGTH)
        diff = a.file.info.durationMs < b.file.info.durationMs ? -1 : a.file.info.durationMs > b.file.info.durationMs;
    else if (column != DEMO_COLUMN_DATE)
        diff = a.sortKeys[column].compare(b.sortKeys[column]);
    if (demo_browser_sortDescending)
        diff = -diff;
    if (diff != 0)
        return diff < 0;
    // The same value: the newest first
    diff = CompareFileTime(&b.file.time, &a.file.time);
    return (column == DEMO_COLUMN_DATE && !demo_browser_sortDescending ? -diff : diff) < 0;
}

/** Makes the rows of the list: the demos with the search text, sorted. The selected demo stays selected. */
static void demo_browser_updateRows()
{
    int oldRow = demo_browser_getSelectedRow();
    demo_browser_rowsChanged = false;
    demo_browser_rowsTime = com_frameTime;

    const char* filterText = ui_demoBrowserFilterText->value.string;
    wchar_t filter[SERVER_BROWSER_TEXT_MAX];
    server_browser_normalize(filterText, filter, SERVER_BROWSER_TEXT_MAX);
    // A file name has no text codes, "^1" in it are its letters
    std::wstring nameFilter = demo_browser_toLower(demo_browser_toWide(charset_isUtf8() ? CP_UTF8 : language_getTextCodePage(), filterText));

    demo_browser_rows.clear();
    for (size_t i = 0; i < demo_browser_entries.size(); i++) {
        const demoEntry_t& entry = demo_browser_entries[i];
        bool found = nameFilter.empty() || entry.sortKeys[DEMO_COLUMN_NAME].find(nameFilter) != std::wstring::npos;
        if (!found && filter[0] != L'\0') {
            for (int column : { DEMO_COLUMN_MAP, DEMO_COLUMN_PLAYER, DEMO_COLUMN_SERVER })
                found |= entry.sortKeys[column].find(filter) != std::wstring::npos;
            found |= server_browser_contains(entry.file.info.map.c_str(), filter);
        }
        if (found)
            demo_browser_rows.push_back((int)i);
    }
    int column = ui_demoBrowserSort->value.integer;
    std::stable_sort(demo_browser_rows.begin(), demo_browser_rows.end(), [column](int a, int b) {
        return demo_browser_isBefore(demo_browser_entries[a], demo_browser_entries[b], column);
    });

    std::string status = demo_browser_translate("COD2X_DEMOS") + ": ";
    if (demo_browser_rows.size() != demo_browser_entries.size())
        status += std::to_string(demo_browser_rows.size()) + " / ";
    status += std::to_string(demo_browser_entries.size());
    if (demo_browser_isReading)
        status += " ...";
    Dvar_SetString(ui_demoBrowserStatus, status.c_str());

    // A demo that is not in the list anymore: the one in its row
    int row = demo_browser_getSelectedRow();
    demo_browser_selectRow(row >= 0 ? row : oldRow);
}

/** The folders of the game: fs_basepath, fs_homepath if it is another one. Without a backslash at the end. */
static std::vector<std::wstring> demo_browser_getRootPaths()
{
    std::vector<std::wstring> rootPaths;
    for (const char* name : { "fs_basepath", "fs_homepath" }) {
        wchar_t path[MAX_PATH];
        DWORD length = GetFullPathNameW(demo_browser_toWide(CP_ACP, Dvar_GetString(name)).c_str(), MAX_PATH, path, NULL);
        if (length == 0 || length >= MAX_PATH)
            continue;
        while (length > 0 && path[length - 1] == L'\\')
            path[--length] = L'\0';
        bool isKnown = false;
        for (const std::wstring& rootPath : rootPaths)
            isKnown |= _wcsicmp(rootPath.c_str(), path) == 0;
        if (!isKnown)
            rootPaths.push_back(path);
    }
    return rootPaths;
}

/** Searches the folders again. */
static void demo_browser_refresh()
{
    if (!demo_browser_thread) {
        demo_browser_event = CreateEventA(NULL, FALSE, FALSE, NULL);
        demo_browser_thread = CreateThread(NULL, 0, demo_browser_threadMain, NULL, 0, NULL);
    }

    std::vector<std::wstring> rootPaths = demo_browser_getRootPaths();
    demoLock_t lock;
    demo_browser_shared.rootPaths = rootPaths;
    demo_browser_shared.scan = true;
    demo_browser_isReading = true;
    SetEvent(demo_browser_event);
}

static void demo_browser_showMessage(const char* reference, const std::string& name)
{
    demo_browser_popupText = demo_browser_translate(reference);
    demo_browser_popupName = name;
    demo_browser_runScript(DEMO_MENU, "open " DEMO_MENU_MESSAGE);
}

static void demo_browser_showConfirm(const char* reference, const std::string& name)
{
    demo_browser_popupText = demo_browser_translate(reference);
    demo_browser_popupName = name;
    demo_browser_runScript(DEMO_MENU, "open " DEMO_MENU_CONFIRM);
}


// ======================================================================================================
// Drawing
// ======================================================================================================

/** Draws the text from x, y (its baseline), cut to the width. isLiteral: a file name, "^1" in it are its letters. */
static void demo_browser_drawText(const ownerDraw_t& draw, const std::string& text, float x, float y, float width, const float* color, bool isLiteral, bool centered)
{
    fontHandle_t* font = UI_GetFontHandle(draw.item->textFont, draw.scale);
    std::string fitted = text;
    text_setLiteral(isLiteral);
    server_browser_fitText(fitted, width, font, draw.scale);
    if (centered)
        x += (width - (float)UI_TextWidth(fitted.c_str(), INT_MAX, font, draw.scale)) / 2.0f;
    vec4_t textColor = { color[0], color[1], color[2], color[3] };
    UI_DrawText(fitted.c_str(), INT_MAX, font, x, y, (horizontalAlign_e)draw.horzAlign, (verticalAlign_e)draw.vertAlign, draw.scale, textColor,
        (textStyle_e)draw.textStyle);
    text_setLiteral(false);
}

// Text of a column of the list, called by UI_FeederItemText
const char* demo_browser_itemText(const itemDef_t* item, int column, int index)
{
    static std::string text; // drawn after the return
    text_setLiteral(false);
    const listBoxDef_t* listBox = item ? (const listBoxDef_t*)item->listBoxData : NULL;
    if (!listBox || column < 0 || column >= DEMO_COLUMN_COUNT || column >= listBox->numColumns || index < 0 || index >= (int)demo_browser_rows.size())
        return NULL;

    // A file name has no text codes, until the next text or the end of the list (Item_ListBox_Paint in server_browser.cpp)
    text_setLiteral(column == DEMO_COLUMN_NAME);
    text = demo_browser_entries[demo_browser_rows[index]].texts[column];
    server_browser_fitText(text, (float)listBox->columnInfo[column].width - 5.0f, UI_GetFontHandle(item->textFont, item->textScale), item->textScale);
    return text.c_str();
}

/** Picture of the loading screen of the map, NULL if the game does not have it. */
static materialHandle_t* demo_browser_getMapPicture(const std::string& map)
{
    static std::string lastMap;
    static std::string material;
    if (map != lastMap) {
        lastMap = map;
        material.clear();
        // The name comes from the demo
        bool isValid = !map.empty() && strspn(map.c_str(), "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == map.size();
        // A changed version of a map ("mp_toujane_fix_v2") has the picture of the original one
        for (std::string name = isValid ? map : ""; name.size() > 3; name.resize(name.rfind('_'))) {
            if (FS_FOpenFileRead(("materials/loadscreen_" + name).c_str(), NULL, 0, 0) > 0) {
                material = "loadscreen_" + name;
                break;
            }
            if (name.rfind('_') == std::string::npos)
                break;
        }
    }
    return material.empty() ? NULL : CG_RegisterMaterialNoMip(material.c_str(), MATERIAL_TYPE_UI2);
}

static std::string demo_browser_getGameTypeText(const std::string& gameType)
{
    static const struct { const char* name; const char* reference; } gameTypes[] = {
        { "dm", "MPUI_DEATHMATCH" }, { "tdm", "MPUI_TEAM_DEATHMATCH" }, { "ctf", "MPUI_CAPTURE_THE_FLAG" },
        { "hq", "MPUI_HEADQUARTERS" }, { "sd", "MPUI_SEARCH_AND_DESTROY" },
    };
    for (const auto& known : gameTypes) {
        if (_stricmp(known.name, gameType.c_str()) == 0)
            return demo_browser_translate(known.reference);
    }
    return gameType;
}

/** The IWD files of the server that are not from the game. */
static std::string demo_browser_getIwdText(const std::string& iwdNames)
{
    std::string text;
    size_t pos = 0;
    while (pos < iwdNames.size()) {
        size_t end = std::min(iwdNames.find(' ', pos), iwdNames.size());
        std::string name = iwdNames.substr(pos, end - pos);
        if (!name.empty() && _strnicmp(name.c_str(), "iw_", 3) != 0 && _strnicmp(name.c_str(), "localized_", 10) != 0)
            text += (text.empty() ? "" : " ") + name;
        pos = end + 1;
    }
    return text;
}

// ownerdraw 409: details of the selected demo, or why the list is empty
void demo_browser_drawDetails(const ownerDraw_t& draw)
{
    const demoEntry_t* entry = demo_browser_getSelected();
    if (!entry) {
        const char* reference = !demo_browser_entries.empty() ? "COD2X_DEMOS_NOT_FOUND" : demo_browser_isReading ? "COD2X_DEMOS_READING" : "COD2X_DEMOS_NONE";
        demo_browser_drawText(draw, demo_browser_translate(reference), draw.x, draw.y + draw.h / 2.0f, draw.w, draw.color, false, true);
        return;
    }
    const demoFile_t& file = entry->file;
    const demoInfo_t& info = file.info;

    float pictureHeight = draw.h - 2.0f * draw.paddingY;
    float pictureWidth = pictureHeight * 4.0f / 3.0f;
    materialHandle_t* picture = demo_browser_getMapPicture(info.map);
    vec4_t pictureColor = { 1.0f, 1.0f, 1.0f, draw.color[3] };
    vec4_t emptyColor = { 0.0f, 0.0f, 0.0f, 0.4f };
    UI_DrawHandlePic(draw.x + draw.paddingX, draw.y + draw.paddingY, pictureWidth, pictureHeight, draw.horzAlign, draw.vertAlign,
        picture ? pictureColor : emptyColor, picture ? picture : shaderWhite);

    std::string map = entry->mapName;
    if (!info.map.empty() && map != info.map)
        map += " (" + info.map + ")";
    std::string players;
    if (info.valid)
        players = std::to_string(info.players) + " / " + std::to_string(info.maxClients);
    char size[32];
    if (file.size < 1024 * 1024)
        snprintf(size, sizeof(size), "%.0f KB", file.size / 1024.0);
    else
        snprintf(size, sizeof(size), "%.1f MB", file.size / (1024.0 * 1024.0));
    std::wstring folder = file.game + L"/demos";
    if (file.name.find(L'/') != std::wstring::npos)
        folder += L"/" + file.name.substr(0, file.name.rfind(L'/'));

    struct { int column; const char* reference; std::string value; bool isLiteral; } rows[] = {
        { 0, "COD2X_DEMOS_FILE", entry->texts[DEMO_COLUMN_NAME] + ".dm_1", true },
        { 0, "COD2X_DEMOS_SERVER", entry->texts[DEMO_COLUMN_SERVER], false },
        { 0, "COD2X_DEMOS_PLAYER", entry->texts[DEMO_COLUMN_PLAYER], false },
        { 0, "COD2X_DEMOS_MAP", map, false },
        { 0, "COD2X_DEMOS_GAME_TYPE", demo_browser_getGameTypeText(info.gameType), false },
        { 0, "COD2X_DEMOS_IWDS", demo_browser_getIwdText(info.iwdNames), true },
        { 0, "COD2X_DEMOS_FOLDER", demo_browser_toText(folder), true },
        { 1, "MENU_DATE", entry->texts[DEMO_COLUMN_DATE], false },
        { 1, "COD2X_DEMOS_LENGTH", entry->texts[DEMO_COLUMN_LENGTH], false },
        { 1, "COD2X_DEMOS_SIZE", size, false },
        { 1, "MENU_PLAYERS", players, false },
        { 1, "COD2X_DEMOS_MOD", info.fsGame, true },
    };

    float left = draw.x + draw.paddingX + pictureWidth + 10.0f;
    float width = draw.x + draw.w - draw.paddingX - left;
    float rightWidth = 150.0f;
    float lineHeight = pictureHeight / 7.0f;
    vec4_t labelColor = { draw.color[0] * 0.7f, draw.color[1] * 0.7f, draw.color[2] * 0.7f, draw.color[3] };
    fontHandle_t* font = UI_GetFontHandle(draw.item->textFont, draw.scale);

    float labelWidths[2] = { 0.0f, 0.0f };
    for (const auto& row : rows)
        labelWidths[row.column] = std::max(labelWidths[row.column], (float)UI_TextWidth(UI_SafeTranslateString(row.reference), INT_MAX, font, draw.scale));
    labelWidths[0] = std::min(labelWidths[0], 100.0f) + 8.0f;
    labelWidths[1] = std::min(labelWidths[1], 60.0f) + 8.0f;

    int lines[2] = { 0, 0 };
    for (const auto& row : rows) {
        float x = row.column == 0 ? left : left + width - rightWidth;
        float y = draw.y + draw.paddingY + lineHeight * (float)++lines[row.column] - 3.0f;
        float rowWidth = row.column == 0 ? width - rightWidth - 8.0f : rightWidth;
        // The long texts have the whole width under the right column
        if (row.column == 0 && lines[0] > 5)
            rowWidth = width;
        demo_browser_drawText(draw, demo_browser_translate(row.reference), x, y, labelWidths[row.column] - 4.0f, labelColor, false, false);
        demo_browser_drawText(draw, row.value.empty() ? "-" : row.value, x + labelWidths[row.column], y, rowWidth - labelWidths[row.column], draw.color,
            row.isLiteral, false);
    }
}

// ownerdraw 410: text of a popup, broken into lines, with the name of the demo under it
void demo_browser_drawPopup(const ownerDraw_t& draw)
{
    fontHandle_t* font = UI_GetFontHandle(draw.item->textFont, draw.scale);
    float lineHeight = (float)UI_TextHeight(font, draw.scale) + 4.0f;
    float y = draw.y + lineHeight;

    std::string line;
    for (size_t pos = 0; pos < demo_browser_popupText.size(); ) {
        size_t end = std::min(demo_browser_popupText.find(' ', pos), demo_browser_popupText.size());
        std::string word = demo_browser_popupText.substr(pos, end - pos);
        if (!line.empty() && UI_TextWidth((line + " " + word).c_str(), INT_MAX, font, draw.scale) > draw.w) {
            demo_browser_drawText(draw, line, draw.x, y, draw.w, draw.color, false, true);
            y += lineHeight;
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
        pos = end + 1;
    }
    demo_browser_drawText(draw, line, draw.x, y, draw.w, draw.color, false, true);

    static const float nameColor[4] = { 0.98f, 0.827f, 0.58f, 1.0f }; // GLOBAL_FOCUSED_COLOR
    demo_browser_drawText(draw, demo_browser_popupName, draw.x, y + lineHeight * 1.3f, draw.w, nameColor, true, true);
}


// ======================================================================================================
// Play
// ======================================================================================================

static int FS_FOpenFileRead_demo(char* qpath, int32_t* file, int32_t uniqueFILE, int32_t thread)
{
    // Call the original function
    int size = FS_FOpenFileRead(qpath, file, uniqueFILE, thread);

    // CoD2x: the error of a missing demo uses the name as a format string
    if (!*file)
        std::replace(qpath, qpath + strlen(qpath), '%', '_');
    // CoD2x: End

    return size;
}

static int FS_FOpenFileRead_demo_Win32(char* qpath, int32_t uniqueFILE, int32_t thread)
{
    int32_t* file;
    ASM( movr, file, "ebx" );

    return FS_FOpenFileRead_demo(qpath, file, uniqueFILE, thread);
}

static void demo_browser_play()
{
    const demoEntry_t* entry = demo_browser_getSelected();
    if (!entry)
        return;
    const std::string& name = entry->texts[DEMO_COLUMN_NAME];
    std::wstring path = entry->file.path;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        demo_browser_showMessage("COD2X_DEMOS_ERROR_MISSING", name);
        demo_browser_refresh();
        return;
    }
    demoInfo_t info = entry->file.info;
    if (!entry->file.isRead)
        demo_info_read(path.c_str(), &info);
    if (!info.valid) {
        demo_browser_showMessage("COD2X_DEMOS_ERROR_DAMAGED", name);
        return;
    }
    if (!web_demo_open(path, demo_browser_getRootPaths(), win_hwnd))
        demo_browser_showMessage("COD2X_DEMOS_ERROR_PLAYER", name);
}


// ======================================================================================================
// Rename, delete, open folder
// ======================================================================================================

/** True if Windows allows the name for a file (without the folder and extension). */
static bool demo_browser_isValidName(const std::wstring& name)
{
    if (name.empty() || name.back() == L' ' || name.front() == L' ' || name.find(L"..") != std::wstring::npos)
        return false;
    for (wchar_t c : name) {
        if (c < L' ' || wcschr(L"<>:\"/\\|?*", c))
            return false;
    }
    // Names of devices, also with an extension
    std::wstring device = demo_browser_toLower(name.substr(0, name.find(L'.')));
    while (!device.empty() && device.back() == L' ')
        device.pop_back();
    for (const wchar_t* reserved : { L"con", L"prn", L"aux", L"nul", L"conin$", L"conout$" }) {
        if (device == reserved)
            return false;
    }
    return !(device.size() == 4 && (device.compare(0, 3, L"com") == 0 || device.compare(0, 3, L"lpt") == 0));
}

/** Opens the popup with the name of the demo in the edit field. */
static void demo_browser_openRename()
{
    const demoEntry_t* entry = demo_browser_getSelected();
    if (!entry)
        return;
    std::wstring name = demo_browser_getBaseName(entry->file);
    size_t slash = name.rfind(L'/');
    Dvar_SetString(ui_demoBrowserName, demo_browser_toText(slash == std::wstring::npos ? name : name.substr(slash + 1)).c_str());
    demo_browser_runScript(DEMO_MENU, "open " DEMO_MENU_RENAME);

    // The name is edited at once
    menuDef_t* menu = demo_browser_getOpenMenu(DEMO_MENU_RENAME);
    for (int i = 0; menu && i < menu->itemCount; i++) {
        if (menu->items[i]->type == ITEM_TYPE_EDITFIELD) {
            g_editItem = menu->items[i];
            g_editItem->cursorPos = (int)strlen(ui_demoBrowserName->value.string); // a key before the first drawing
            g_editingField = 1;
        }
    }
}

static void demo_browser_rename()
{
    demoEntry_t* entry = demo_browser_getSelected();
    g_editingField = 0;
    g_editItem = NULL;
    demo_browser_runScript(DEMO_MENU_RENAME, "close " DEMO_MENU_RENAME);
    if (!entry)
        return;

    std::string text = ui_demoBrowserName->value.string;
    std::wstring name = demo_browser_toWide(charset_isUtf8() ? CP_UTF8 : language_getTextCodePage(), text.c_str());
    while (!name.empty() && name.back() == L' ')
        name.pop_back();
    while (!name.empty() && name.front() == L' ')
        name.erase(0, 1);
    if (demo_files_hasExtension(name))
        name.resize(name.size() - wcslen(DEMO_EXTENSION));

    demoFile_t& file = entry->file;
    size_t slash = file.name.rfind(L'/');
    std::wstring newName = (slash == std::wstring::npos ? L"" : file.name.substr(0, slash + 1)) + name + DEMO_EXTENSION;
    std::wstring oldPath = file.path;
    std::wstring newPath = file.demosPath + L"\\" + newName;
    if (newPath == oldPath)
        return;
    if (!demo_browser_isValidName(name) || newPath.size() + 8 >= MAX_PATH) {
        demo_browser_showMessage("COD2X_DEMOS_ERROR_INVALID", text);
        return;
    }
    // Never over another file. A demo that is recorded, played or uploaded is open, it can not be renamed
    if (!MoveFileExW(oldPath.c_str(), newPath.c_str(), 0)) {
        DWORD error = GetLastError();
        demo_browser_showMessage(
            error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ? "COD2X_DEMOS_ERROR_EXISTS" :
            error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION ? "COD2X_DEMOS_ERROR_IN_USE" :
            error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? "COD2X_DEMOS_ERROR_MISSING" : "COD2X_DEMOS_ERROR_RENAME", text);
        demo_browser_refresh();
        return;
    }
    MoveFileExW((oldPath + L".upload").c_str(), (newPath + L".upload").c_str(), 0); // it waits for its upload (demo.cpp)

    file.setName(newName);
    demo_browser_updateEntry(*entry);
    demo_browser_selectedPath = newPath;
    demo_browser_updateRows();
    demo_browser_refresh();
}

static void demo_browser_delete()
{
    const demoEntry_t* entry = demo_browser_getSelected();
    if (!entry)
        return;
    demoLock_t lock;
    demo_browser_shared.deletePath = entry->file.path;
    SetEvent(demo_browser_event);
}

static void demo_browser_openFolder()
{
    const demoEntry_t* entry = demo_browser_getSelected();
    if (entry) {
        ShellExecuteW(NULL, L"open", L"explorer.exe", (L"/select,\"" + entry->file.path + L"\"").c_str(), NULL, SW_SHOWNORMAL);
        return;
    }
    // No demo: where they are recorded
    std::wstring path = demo_browser_toWide(CP_ACP, fs_homePath->value.string) + L"\\main";
    if (GetFileAttributesW((path + L"\\demos").c_str()) != INVALID_FILE_ATTRIBUTES)
        path += L"\\demos";
    ShellExecuteW(NULL, L"open", path.c_str(), NULL, NULL, SW_SHOWNORMAL);
}


// ======================================================================================================
// Module
// ======================================================================================================

/** demo_browser <action>: the buttons of the menu. */
static void demo_browser_command()
{
    std::string action = Cmd_Argv(1);

    if (!demo_browser_getOpenMenu(DEMO_MENU)) {
        Com_Printf("demo_browser: used by the menu Demos\n");
        return;
    }
    if (action == "sort") {
        int column = std::min(std::max(atoi(Cmd_Argv(2)), 0), DEMO_COLUMN_COUNT - 1);
        // A click on the sorted column turns the order; the newest and the longest first
        demo_browser_sortDescending = column == ui_demoBrowserSort->value.integer ? !demo_browser_sortDescending : column >= DEMO_COLUMN_DATE;
        Dvar_SetInt(ui_demoBrowserSort, column);
        demo_browser_updateRows();
        demo_browser_selectRow(0);
    } else if (action == "refresh") {
        demo_browser_refresh();
    } else if (action == "play") {
        demo_browser_play();
    } else if (action == "folder") {
        demo_browser_openFolder();
    } else if (action == "rename") {
        demo_browser_openRename();
    } else if (action == "rename_ok") {
        if (demo_browser_getOpenMenu(DEMO_MENU_RENAME))
            demo_browser_rename();
    } else if (action == "delete") {
        if (const demoEntry_t* entry = demo_browser_getSelected())
            demo_browser_showConfirm("COD2X_DEMOS_CONFIRM_DELETE", entry->texts[DEMO_COLUMN_NAME]);
    } else if (action == "yes") {
        if (!demo_browser_getOpenMenu(DEMO_MENU_CONFIRM))
            return;
        demo_browser_runScript(DEMO_MENU_CONFIRM, "close " DEMO_MENU_CONFIRM);
        demo_browser_delete();
    }
}

/** A button under the cursor: Enter runs its action. */
static bool demo_browser_isButtonFocused(const menuDef_t* menu)
{
    for (int i = 0; i < menu->itemCount; i++) {
        const itemDef_t* item = menu->items[i];
        if (item->type == ITEM_TYPE_BUTTON && (item->window.flags & (WINDOW_HASFOCUS | WINDOW_VISIBLE)) == (WINDOW_HASFOCUS | WINDOW_VISIBLE))
            return true;
    }
    return false;
}

// Key of the open menu: the list gets the keys wherever the cursor is
bool demo_browser_handleKey(menuDef_t* menu, int key, int down)
{
    if (!down || !menu || !menu->window.name)
        return false;
    bool isEnter = key == K_ENTER || key == K_KP_ENTER;
    if (_stricmp(menu->window.name, DEMO_MENU_RENAME) == 0) {
        if (key == K_ESCAPE) // the game would only end the editing
            g_editingField = 0;
        if (!isEnter || (!g_editingField && demo_browser_isButtonFocused(menu)))
            return false;
        demo_browser_rename();
        return true;
    }
    if (_stricmp(menu->window.name, DEMO_MENU_CONFIRM) == 0 || _stricmp(menu->window.name, DEMO_MENU_MESSAGE) == 0) {
        if (!isEnter || demo_browser_isButtonFocused(menu))
            return false;
        if (_stricmp(menu->window.name, DEMO_MENU_CONFIRM) == 0)
            Cbuf_AddText("demo_browser yes\n");
        else
            demo_browser_runScript(DEMO_MENU_MESSAGE, "close " DEMO_MENU_MESSAGE);
        return true;
    }
    if (_stricmp(menu->window.name, DEMO_MENU) != 0 || g_editingField)
        return false;

    itemDef_t* item = demo_browser_getList();
    if (!item)
        return false;
    switch (key) {
        case K_UPARROW:
        case K_DOWNARROW:
        case K_PGUP:
        case K_PGDN:
        case K_HOME:
        case K_END:
        case K_MWHEELUP:
        case K_MWHEELDOWN:
            if (!demo_browser_rows.empty())
                Item_ListBox_HandleKey(item, ui_displayContext, key, 1);
            return true;
        case K_DEL:
            Cbuf_AddText("demo_browser delete\n");
            return true;
        case K_F5:
            demo_browser_refresh();
            return true;
        case K_ENTER:
        case K_KP_ENTER:
            if (demo_browser_isButtonFocused(menu))
                return false;
            Cbuf_AddText("demo_browser play\n");
            return true;
    }
    return false;
}

// 00537470    int32_t UI_FeederCount(float feederID)
static int UI_FeederCount(float feederID)
{
    // CoD2x: the list of demos
    if (feederID == FEEDER_DEMOS)
        return (int)demo_browser_rows.size();
    // CoD2x: End

    // Call the original function
    int count;
    ASM_CALL(RETURN(count), 0x00537470, 1, PUSH(feederID));
    return count;
}

/** Takes the results of the thread. */
static void demo_browser_takeResults()
{
    if (!demo_browser_thread)
        return;
    bool hasFiles = false, hasDeleteResult = false, isDone;
    HRESULT deleteResult = S_OK;
    std::vector<demoFile_t> files;
    std::vector<std::pair<size_t, demoInfo_t>> infos;
    {
        demoLock_t lock;
        demoShared_t& shared = demo_browser_shared;
        isDone = shared.isDone && !shared.scan;
        std::swap(hasFiles, shared.hasFiles);
        if (hasFiles)
            files.swap(shared.files);
        infos.swap(shared.infos);
        std::swap(hasDeleteResult, shared.hasDeleteResult);
        deleteResult = shared.deleteResult;
    }

    if (hasFiles) {
        int row = demo_browser_getSelectedRow();
        demo_browser_entries.clear();
        demo_browser_rows.clear();
        for (demoFile_t& file : files) {
            demo_browser_entries.emplace_back();
            demo_browser_entries.back().file = std::move(file);
            demo_browser_updateEntry(demo_browser_entries.back());
        }
        demo_browser_isReading = !isDone;
        demo_browser_updateRows();
        if (!demo_browser_rows.empty() && row > 0 && demo_browser_getSelectedRow() == 0)
            demo_browser_selectRow(row);
    }
    for (auto& [index, info] : infos) {
        if (index >= demo_browser_entries.size())
            continue;
        demo_browser_entries[index].file.info = std::move(info);
        demo_browser_entries[index].file.isRead = true;
        demo_browser_updateEntry(demo_browser_entries[index]);
        demo_browser_rowsChanged = true;
    }
    if (demo_browser_isReading && isDone) {
        demo_browser_isReading = false;
        demo_browser_updateRows();
    }
    if (hasDeleteResult && FAILED(deleteResult)) {
        demo_browser_showMessage(
            deleteResult == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) || deleteResult == HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION) ? "COD2X_DEMOS_ERROR_IN_USE" :
            deleteResult == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? "COD2X_DEMOS_ERROR_MISSING" : "COD2X_DEMOS_ERROR_DELETE", "");
    }
}

/** Called every frame on frame start. */
void demo_browser_frame()
{
    // Opened (also after the menus were loaded again): the files can be different than the last time
    static itemDef_t* lastList = NULL;
    itemDef_t* item = demo_browser_getList();
    if (item && item != lastList) {
        demo_browser_updateRows();
        demo_browser_refresh();
    }
    lastList = item;
    if (!item)
        return;

    // Another row was selected by the mouse or a key
    if (item->cursorPos >= 0 && item->cursorPos < (int)demo_browser_rows.size())
        demo_browser_selectedPath = demo_browser_entries[demo_browser_rows[item->cursorPos]].file.path;

    demo_browser_takeResults();
    if (ui_demoBrowserFilterText->modified) {
        ui_demoBrowserFilterText->modified = false;
        demo_browser_updateRows();
    }
    if (demo_browser_rowsChanged && com_frameTime - demo_browser_rowsTime > 250)
        demo_browser_updateRows();
}

/** Stops the thread, its code goes away with the DLL. */
void demo_browser_unload()
{
    if (!demo_browser_thread)
        return;
    {
        demoLock_t lock;
        demo_browser_shared.quit = true;
    }
    SetEvent(demo_browser_event);
    WaitForSingleObject(demo_browser_thread, INFINITE);
    CloseHandle(demo_browser_thread);
    CloseHandle(demo_browser_event);
    demo_browser_thread = NULL;
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void demo_browser_init()
{
    InitializeCriticalSection(&demo_browser_lock);
    ui_demoBrowserFilterText = Dvar_RegisterString("ui_demoBrowserFilterText", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_demoBrowserName = Dvar_RegisterString("ui_demoBrowserName", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_demoBrowserStatus = Dvar_RegisterString("ui_demoBrowserStatus", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_demoBrowserSort = Dvar_RegisterInt("ui_demoBrowserSort", DEMO_COLUMN_DATE, 0, DEMO_COLUMN_COUNT - 1, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    Cmd_AddCommand("demo_browser", demo_browser_command);
}

/** Called before the entry point is called. Used to patch the memory. */
void demo_browser_patch()
{
    patch_call(0x0040c80d, (unsigned int)FS_FOpenFileRead_demo_Win32); // cmd_demo
    // List box: drawing, scrolling, keys
    patch_call(0x0053c089, (unsigned int)UI_FeederCount);
    patch_call(0x0053c36a, (unsigned int)UI_FeederCount);
    patch_call(0x0053c9e3, (unsigned int)UI_FeederCount);
    patch_call(0x0053ce40, (unsigned int)UI_FeederCount);
    patch_call(0x00540d71, (unsigned int)UI_FeederCount);
}
