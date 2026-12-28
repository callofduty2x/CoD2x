#ifndef CONTEXT_MENU_FORMAT_H
#define CONTEXT_MENU_FORMAT_H

// Context menus defined by the scripts (GSC contextMenuAddItem, ..., see gsc_context_menu.cpp): the data between the server and the client
// (mss32/context_menu.cpp). The texts are escaped, see data_format.cpp.
//
// The texts of the channels (server_data.h):
//
//   SERVER_DATA_CONTEXT_MENU_DEF       records separated by '|', their fields by ',', the first field is the type
//       1                              version of the format, always the first
//       m,<menu>                       the items behind it are of this menu
//       i,<path>,<text>,<icon>,<who>,<state>
//             path: "kick", "admin/kick" = item of the submenu of "admin", "-" and "admin/-" = separator
//             icon: name of the material, "^1name" in the color of the code
//             who:  a = all, else only when the row of the clicked player has this relation (scoreboard_format.h): t = mate, e = enemy,
//                   s = shown to spectators
//             state: e = enabled, d = disabled, h = hidden, i = info (only a text)
//
//   SERVER_DATA_CONTEXT_MENU_STATES    the states that are different for this player
//       <item>.<state>[.<target>],...          item = number of the record i in the definition, target = only for the clicked player
//
// A clicked item is the menu response  contextmenu:<menu>:<path>:<target>  of the player, e.g. "contextmenu:player:admin/kick:5". The client
// sends  <target>.<tag>  - the tag is the number of the player in the slot (it is in the rows of the scoreboard). The server cuts it off and
// drops the response when there is somebody else in the slot now.

#define CONTEXT_MENU_RESPONSE       "contextmenu:"

#define CONTEXT_MENU_ITEMS_MAX      96          // of all menus
#define CONTEXT_MENU_STATES_MAX     512         // of one player

#endif
