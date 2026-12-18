#ifndef WEB_DEMO_H
#define WEB_DEMO_H

#include <string>
#include <vector>

// Opens the demo in the web browser, in the player that is part of this DLL. rootPaths are the folders of the game
// (fs_basepath, fs_homepath), the player lists all the demos in them. gameWindow (HWND) is the window of the game, the
// player is opened on its monitor. Returns false if the process can not be started.
bool web_demo_open(const std::wstring& demoPath, const std::vector<std::wstring>& rootPaths, void* gameWindow);

// True if this process is not the game but the server of the demo player, started by web_demo_open
bool web_demo_isServerProcess();

// Runs the server until no page is open, ends the process. Called in place of the game, nothing of it is initialized.
void web_demo_runServer();

#endif
