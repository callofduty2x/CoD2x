/*
 * A custom bind as its type and texts (customBind_t), the way the popup of the Options edits it (custom_binds.cpp):
 *   Chat         say "text"         also read from: say text
 *   Team chat    say_team "text"
 *   Echo         echo "text"        only this player sees it, $(cg_fov) is the value of the cvar (cgame.cpp)
 *   Toggle       toggle cvar values   the values are optional: "toggle cg_fov 80 95", "toggle cg_drawFPS"
 *   Set          set cvar value
 *   Command      the command as it is ("+scores ; r_gamma 1"), and everything the popup could not write the same way
 * A text can not have '"' (it becomes ', like in the chat field), a ';' is kept as CHAT_BIND_SEMICOLON (chat.cpp).
 */

#include "custom_binds_internal.h"

#include <string.h>
#include <algorithm>

#include "shared.h"
#include "chat.h"
#include "../shared/cod2_dvars.h"


// toggle, set and echo are named like in the console
const customBindType_t custom_binds_types[BIND_TYPE_COUNT] = {
    { "say", "MENU_CHAT", true, NULL },
    { "say_team", "MENU_TEAM_CHAT", true, NULL },
    { "echo", "Echo", false, "COD2X_BINDS_ECHO_HINT" },
    { "toggle", "Toggle", false, "COD2X_BINDS_TOGGLE_HINT" },
    { "set", "Set", false, NULL },
    { NULL, "COD2X_BINDS_COMMAND", true, NULL },
};


/** The text without the spaces at its start and end. */
std::string custom_binds_trim(const std::string& text)
{
    size_t start = text.find_first_not_of(' ');
    return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(' ') - start + 1);
}

/** True for the types with a cvar and its value, the others have a text. */
bool custom_binds_isCvarType(int type)
{
    return type == BIND_TYPE_TOGGLE || type == BIND_TYPE_SET;
}

/** True if the text can be the name of a cvar. */
bool custom_binds_isCvarName(const std::string& name)
{
    return !name.empty() && name.size() <= BINDS_CVAR_MAX && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

/** Splits the arguments of toggle and set into the cvar and the value, false if they are not only one simple command. */
static bool custom_binds_parseCvar(const std::string& arguments, customBind_t& bind)
{
    if (arguments.find(';') != std::string::npos)
        return false;
    size_t end = std::min(arguments.find(' '), arguments.size());
    std::string cvar = arguments.substr(0, end);
    std::string value = custom_binds_trim(arguments.substr(end));
    if (!custom_binds_isCvarName(cvar) || value.size() > BINDS_VALUE_MAX || (value.empty() && bind.type == BIND_TYPE_SET))
        return false;
    bind.cvar = cvar;
    bind.text = value;
    return true;
}

/** The text of say, say_team and echo, false if there are more commands or quotes the popup would not write the same. */
static bool custom_binds_parseText(const std::string& arguments, customBind_t& bind)
{
    std::string message = arguments;
    bool isQuoted = message.size() >= 2 && message.front() == '"' && message.back() == '"';
    if (isQuoted)
        message = message.substr(1, message.size() - 2);
    if (message.empty() || message.find('"') != std::string::npos || (!isQuoted && message.find(';') != std::string::npos))
        return false;
    bind.text = chat_restoreSemicolons(message);
    return true;
}

/** Splits the command of a key into its type and texts. */
customBind_t custom_binds_parse(const std::string& binding)
{
    customBind_t bind;
    for (bind.type = 0; bind.type < BIND_TYPE_COMMAND; bind.type++) {
        std::string command = std::string(custom_binds_types[bind.type].command) + " ";
        if (_strnicmp(binding.c_str(), command.c_str(), command.size()) != 0)
            continue;
        std::string arguments = custom_binds_trim(binding.substr(command.size()));
        if (custom_binds_isCvarType(bind.type) ? custom_binds_parseCvar(arguments, bind) : custom_binds_parseText(arguments, bind))
            return bind;
        break;
    }
    bind.type = BIND_TYPE_COMMAND;
    bind.text = binding;
    return bind;
}

/** The command of the bind, see custom_binds_parse. */
std::string custom_binds_make(const customBind_t& bind)
{
    if (bind.type == BIND_TYPE_COMMAND)
        return bind.text;
    std::string command = custom_binds_types[bind.type].command;
    if (custom_binds_isCvarType(bind.type))
        return command + " " + custom_binds_getText(bind);
    std::string message;
    for (char c : bind.text) {
        if (c == ';')
            message += CHAT_BIND_SEMICOLON;
        else
            message += c == '"' ? '\'' : c;
    }
    if (!message.empty() && message.back() == '\\') // \" would not end the text
        message += ' ';
    return command + " \"" + message + "\"";
}

/** The text of the bind in the list: without the command of the type. */
std::string custom_binds_getText(const customBind_t& bind)
{
    if (!custom_binds_isCvarType(bind.type))
        return bind.text;
    return bind.text.empty() ? bind.cvar : bind.cvar + " " + bind.text;
}

/** True if the command has a ';' in quotes: the line of the config would be split there (chat_restoreSemicolons). */
static bool custom_binds_hasQuotedSemicolon(const std::string& command)
{
    bool isQuoted = false;
    for (char c : command) {
        if (c == '"')
            isQuoted = !isQuoted;
        else if (c == ';' && isQuoted)
            return true;
    }
    return false;
}

/** True if toggle without values can switch the cvar: a number, an on / off or a list. An unknown one is not refused. */
static bool custom_binds_isSwitched(const std::string& cvar)
{
    const dvar_t* dvar = Dvar_GetDvarByName(cvar.c_str());
    return !dvar || dvar->type == DVAR_TYPE_BOOL || dvar->type == DVAR_TYPE_INT || dvar->type == DVAR_TYPE_FLOAT || dvar->type == DVAR_TYPE_ENUM;
}

/** What is wrong with the bind of the popup (a reference), NULL if it can be set. */
const char* custom_binds_findError(const customBind_t& bind)
{
    if (custom_binds_isCvarType(bind.type)) {
        if (!custom_binds_isCvarName(bind.cvar))
            return "COD2X_BINDS_ERROR_CVAR";
        if (bind.text.empty() && (bind.type == BIND_TYPE_SET || !custom_binds_isSwitched(bind.cvar)))
            return "COD2X_BINDS_ERROR_VALUE";
    } else {
        if (bind.text.empty())
            return "COD2X_BINDS_ERROR_TEXT";
        if (bind.type != BIND_TYPE_COMMAND) // the ';' of a message is kept as CHAT_BIND_SEMICOLON
            return NULL;
    }
    return custom_binds_hasQuotedSemicolon(bind.text) ? "COD2X_BINDS_ERROR_QUOTES" : NULL;
}
