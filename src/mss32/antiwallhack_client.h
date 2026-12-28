#ifndef ANTIWALLHACK_CLIENT_H
#define ANTIWALLHACK_CLIENT_H

// Client side of the anti-wallhack (src/shared/antiwallhack.cpp): cg_antiWallhack_debug draws what this client got from
// the server about the other players - all a wallhack could show. For debugging and for showing how the protection works.

void antiwallhack_client_frame();
void antiwallhack_client_draw();
void antiwallhack_client_init();

#endif
