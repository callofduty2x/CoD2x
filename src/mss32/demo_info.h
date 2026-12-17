#ifndef DEMO_INFO_H
#define DEMO_INFO_H

#include <string>

// What a demo file says about itself. The texts are as they were sent by the server: with text codes, in an unknown encoding.
struct demoInfo_t {
    bool valid = false;         // the file starts like a demo: a gamestate with the server info
    std::string map;            // "mp_toujane"
    std::string gameType;       // "sd"
    std::string hostName;
    std::string playerName;     // who recorded the demo, empty if not found
    std::string fsGame;         // mod folder of the server ("mods/test"), empty if none
    std::string iwdNames;       // IWD files of the server without ".iwd", separated by spaces
    int players = 0;            // players on the server at the start
    int maxClients = 0;
    int durationMs = -1;        // server time from the first to the last snapshot, -1 = not known
};

// Reads the information from the demo. Only the first messages and the end of the file are read, the engine is not used:
// it can be called on any thread while the game runs. Returns false if the file can not be read or is not a demo.
bool demo_info_read(const wchar_t* path, demoInfo_t* info);

#endif
