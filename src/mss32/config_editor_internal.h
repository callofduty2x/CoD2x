#ifndef CONFIG_EDITOR_INTERNAL_H
#define CONFIG_EDITOR_INTERNAL_H

// Parts of the config editor that use each other, only for config_editor*.cpp:
//   config_editor.cpp        the list and the popups of the menu, their keys and the command config_editor
//   config_editor_file.cpp   the file config_mp.cfg: its lines, what they are, writing
//   config_editor_cvars.cpp  which cvars the game uses, also when they are not registered yet

#include <string.h>
#include <string>
#include <vector>

// Order of the names of cvars: they are the same in any letter case
struct configLess_t {
    bool operator()(const std::string& a, const std::string& b) const { return _stricmp(a.c_str(), b.c_str()) < 0; }
};

enum configLineType_e {
    CONFIG_LINE_GAME,       // set / seta of a cvar of the game
    CONFIG_LINE_MOD,        // set / seta of a cvar where a known mod keeps its data
    CONFIG_LINE_SCRIPT,     // set / seta of a cvar nobody registers, but a line that stays runs it by vstr
    CONFIG_LINE_UNKNOWN,    // set / seta of a cvar nobody uses, removed by Clean Config
    CONFIG_LINE_BIND,
    CONFIG_LINE_OTHER,      // a comment, unbindall, another command, an empty line
    CONFIG_LINE_MISSING     // not a line: a cvar the config does not have
};

struct configLine_t {
    int type;
    std::string raw;        // with the end of the line, written back as it is
    std::string text;       // as it is shown
    std::string command;    // set, seta
    std::string cvar;       // "" for other lines
    std::string value;
    std::string key;        // name of the key of a bind, "" for other lines
};

// config_editor_cvars.cpp
bool config_editor_isOriginalCvar(const char* name);
bool config_editor_isModCvar(const char* name);

// config_editor_file.cpp
std::string config_editor_getPath();
std::string config_editor_getShortPath();
void config_editor_openFolder();
std::string config_editor_readFile();
bool config_editor_canWrite();
bool config_editor_writeLines(const std::vector<configLine_t>& lines);
std::string config_editor_backup();
configLine_t config_editor_parseLine(const std::string& raw);
std::vector<configLine_t> config_editor_parse(const std::string& content);
configLine_t config_editor_makeLine(const std::string& command, const std::string& cvar, const std::string& value);
std::vector<configLine_t> config_editor_findMissing(const std::vector<configLine_t>& lines);

#endif
