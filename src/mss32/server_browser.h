#ifndef SERVER_BROWSER_H
#define SERVER_BROWSER_H

#include <string>

#include "drawing.h"

struct itemDef_t;
struct netaddr_s;

// A server answered "getinfo" with the info string: its whole hostname, asks it for the players if there are some
void server_browser_infoResponse(const netaddr_s& adr, const char* info);

// The list of the servers (menu_feeder.cpp): before and after it is drawn, text of a column (drawn after the return)
void server_browser_listPaintBegin();
void server_browser_listPaintEnd(itemDef_t* list);
const char* server_browser_itemText(const itemDef_t* list, int column, int index, const char* text);

// Texts of the lists, also for the list of demos (demo_browser.cpp)
#define SERVER_BROWSER_TEXT_MAX     512
std::string server_browser_convertName(const std::string& name);
void server_browser_normalize(const char* text, wchar_t* out, int size);
bool server_browser_contains(const char* text, const wchar_t* filter);

void server_browser_frame();
void server_browser_init();
void server_browser_patch();

#endif
