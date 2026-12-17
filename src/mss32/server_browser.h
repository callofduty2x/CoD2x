#ifndef SERVER_BROWSER_H
#define SERVER_BROWSER_H

struct netaddr_s;

// A server answered "getinfo" with the info string: its whole hostname, asks it for the players if there are some
void server_browser_infoResponse(const netaddr_s& adr, const char* info);

void server_browser_frame();
void server_browser_init();
void server_browser_patch();

#endif
