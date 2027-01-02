#ifndef MENU_FEEDER_H
#define MENU_FEEDER_H

// "feeder" of a list box in a .menu file: which list it shows. The game uses 0 .. 24 (ui/menudef.h), the lists of CoD2x are
// from 50 up. The .menu files have the numbers in them, keep them the same.
#define FEEDER_SERVERS          2       // the servers, a list of the game changed by CoD2x (server_browser.cpp)
#define FEEDER_DEMOS            50      // the recorded demos (demo_browser.cpp)
#define FEEDER_CUSTOM_BINDS     51      // the custom binds (custom_binds.cpp)
#define FEEDER_CONFIG           52      // the lines of the config (config_editor.cpp)
#define FEEDER_VERSIONS         53      // the versions of CoD2x (version_select.cpp)
#define FEEDER_FILMTWEAK_MAPS   54      // the maps with own film tweaks (filmtweak_maps.cpp)

void menu_feeder_patch();

#endif
