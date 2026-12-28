#ifndef ANTIWALLHACK_H
#define ANTIWALLHACK_H

// Anti-wallhack - the server decides for every pair of players if the viewer can see the target (line of sight through the
// map, with a margin for the movement of both until the snapshot is shown). With sv_antiWallhack 1 a player a client
// can not see is sent to him only as a frozen copy of the moment of his last sound, so a wallhack has nothing to draw
// and his sounds are still played.
// sv_antiWallhack_debug: the overlay of the test on a listen server and the commands antiwallhack_status / antiwallhack_perf.

// antiwallhack.cpp - the visibility test
bool antiwallhack_isEnabled();
void antiwallhack_serverFrame();
void antiwallhack_init();

// antiwallhack_snapshot.cpp - what a client gets of a hidden player
void antiwallhack_snapshotBegin(int clientNum);
void antiwallhack_filterSnapshot(int viewerNum, int* eNums);
void antiwallhack_snapshotEnd();

// antiwallhack_debug.cpp - sv_antiWallhack_debug
void antiwallhack_gameFrameTime(double milliseconds);
void antiwallhack_debugDraw();
void antiwallhack_frame();
const char* antiwallhack_hudLine(int line);

#endif
