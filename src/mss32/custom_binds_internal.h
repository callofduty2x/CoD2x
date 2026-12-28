#ifndef CUSTOM_BINDS_INTERNAL_H
#define CUSTOM_BINDS_INTERNAL_H

// Parts of the custom binds that use each other, only for custom_binds*.cpp:
//   custom_binds.cpp       the list and the popups of the menu, their keys and the command custom_binds
//   custom_binds_text.cpp  a bind as its type and texts: read from the command of a key, written back, what is wrong with it

#include <string>

// Bytes the edit fields of the popup can hold (their maxChars), FIELD_MAX_LEN is the limit
#define BINDS_TEXT_MAX          250
#define BINDS_CVAR_MAX          60
#define BINDS_VALUE_MAX         180

enum bindType_e {   // the numbers are in cod2x_options_binds.menu
    BIND_TYPE_CHAT,
    BIND_TYPE_TEAM_CHAT,
    BIND_TYPE_ECHO,
    BIND_TYPE_TOGGLE,
    BIND_TYPE_SET,
    BIND_TYPE_COMMAND,
    BIND_TYPE_COUNT
};

struct customBindType_t {
    const char* command;    // NULL: the text is the whole command
    const char* name;       // reference, or the name itself
    bool isReference;
    const char* hint;       // reference, how the type works, NULL for none
};
extern const customBindType_t custom_binds_types[BIND_TYPE_COUNT];

// A bind as it is in the popup
struct customBind_t {
    int type = BIND_TYPE_CHAT;
    std::string text;       // the message, the command, or the value of the cvar
    std::string cvar;       // Toggle, Set
};

std::string custom_binds_trim(const std::string& text);
bool custom_binds_isCvarType(int type);
bool custom_binds_isCvarName(const std::string& name);

customBind_t custom_binds_parse(const std::string& binding);
std::string custom_binds_make(const customBind_t& bind);
std::string custom_binds_getText(const customBind_t& bind);
const char* custom_binds_findError(const customBind_t& bind);

#endif
