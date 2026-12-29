/*
 * The file of the config editor (config_editor.cpp): main\players\<profile>\config_mp.cfg, the same one the game writes
 * (Com_WriteConfigToFile), whatever mod is loaded.
 */

#include "config_editor_internal.h"

#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#include <set>

#include "shared.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_file.h"

#define CONFIG_NAME         "config_mp.cfg"


/** Path of the folder of the profile in the folder of the game, with a backslash at the end. "" without a profile. */
static std::string config_editor_getShortFolder()
{
    if (!com_playerProfile || !com_playerProfile->value.string[0])
        return "";
    return std::string("main\\players\\") + com_playerProfile->value.string + "\\";
}

/** Full path of the folder of the profile with a backslash at the end, "" without a profile. */
static std::string config_editor_getFolder()
{
    std::string folder = config_editor_getShortFolder();
    return folder.empty() ? "" : std::string(fs_homePath->value.string) + "\\" + folder;
}

/** Path of the config in the folder of the game, as it is shown. "" without a profile. */
std::string config_editor_getShortPath()
{
    std::string folder = config_editor_getShortFolder();
    return folder.empty() ? "" : folder + CONFIG_NAME;
}

/** Path of the config, "" without a profile: no file can be opened then. */
std::string config_editor_getPath()
{
    std::string folder = config_editor_getFolder();
    return folder.empty() ? "" : folder + CONFIG_NAME;
}

/** Shows the config in the Explorer, selected in its folder. Without the file only the folder is opened. */
void config_editor_openFolder()
{
    // The Explorer needs a full path with backslashes, fs_homepath can be set to any
    char path[MAX_PATH];
    DWORD length = GetFullPathNameA(config_editor_getPath().c_str(), sizeof(path), path, NULL);
    if (length == 0 || length >= sizeof(path)) // also without a profile
        return;
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
        ShellExecuteA(NULL, "open", "explorer.exe", (std::string("/select,\"") + path + "\"").c_str(), NULL, SW_SHOWNORMAL);
        return;
    }
    *(strrchr(path, '\\') + 1) = '\0';
    ShellExecuteA(NULL, "open", path, NULL, NULL, SW_SHOWNORMAL);
}

/** Reads the whole config, "" if there is none. */
std::string config_editor_readFile()
{
    std::string content;
    FILE* file = fopen(config_editor_getPath().c_str(), "rb");
    if (!file)
        return content;
    char buffer[4096];
    size_t size;
    while ((size = fread(buffer, 1, sizeof(buffer), file)) > 0)
        content.append(buffer, size);
    fclose(file);
    return content;
}

/** False for a config that can not be written, a read-only file. Nothing is changed. */
bool config_editor_canWrite()
{
    FILE* file = fopen(config_editor_getPath().c_str(), "r+b");
    if (file)
        fclose(file);
    return file != NULL;
}

/** Writes the lines as the config, false if it can not be written (a read-only file). */
bool config_editor_writeLines(const std::vector<configLine_t>& lines)
{
    std::string content;
    for (const configLine_t& line : lines)
        content += line.raw;

    FILE* file = fopen(config_editor_getPath().c_str(), "wb");
    if (!file)
        return false;
    bool isWritten = fwrite(content.data(), 1, content.size(), file) == content.size();
    return fclose(file) == 0 && isWritten;
}

/** Copies the config to config_mp_<date>_<time>.cfg next to it. Returns the name of the copy, "" if it failed. */
std::string config_editor_backup()
{
    SYSTEMTIME time;
    GetLocalTime(&time);
    char name[64];
    snprintf(name, sizeof(name), "config_mp_%04d-%02d-%02d_%02d-%02d-%02d.cfg", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    if (!CopyFileA(config_editor_getPath().c_str(), (config_editor_getFolder() + name).c_str(), FALSE))
        return "";
    return name;
}


/** The next argument of a line, without its quotes; pos is moved behind it. */
static std::string config_editor_readArgument(const std::string& text, size_t& pos)
{
    pos = text.find_first_not_of(" \t", pos);
    if (pos == std::string::npos) {
        pos = text.size();
        return "";
    }
    bool isQuoted = text[pos] == '"';
    size_t start = isQuoted ? pos + 1 : pos;
    size_t end = isQuoted ? text.find('"', start) : text.find_first_of(" \t", start);
    end = end == std::string::npos ? text.size() : end;
    pos = isQuoted && end < text.size() ? end + 1 : end;
    return text.substr(start, end - start);
}

/** What the cvar of a set / seta line is. */
static int config_editor_getCvarType(const char* name)
{
    // A cvar of a config is created as a text (DVAR_EXTERNAL) until the game registers it
    const dvar_t* dvar = Dvar_GetDvarByName(name);
    if ((dvar && !(dvar->flags & DVAR_EXTERNAL)) || config_editor_isOriginalCvar(name))
        return CONFIG_LINE_GAME;
    return config_editor_isModCvar(name) ? CONFIG_LINE_MOD : CONFIG_LINE_UNKNOWN;
}

/** The line from its text, raw is with the end of the line. */
configLine_t config_editor_parseLine(const std::string& raw)
{
    configLine_t line;
    line.type = CONFIG_LINE_OTHER;
    line.raw = raw;
    line.text = raw.substr(0, raw.find_last_not_of("\r\n") + 1);

    size_t pos = 0;
    std::string command = config_editor_readArgument(line.text, pos);
    if (_stricmp(command.c_str(), "bind") == 0) {
        line.type = CONFIG_LINE_BIND;
        line.key = config_editor_readArgument(line.text, pos);
    }
    if (_stricmp(command.c_str(), "set") != 0 && _stricmp(command.c_str(), "seta") != 0)
        return line;

    std::string cvar = config_editor_readArgument(line.text, pos);
    if (cvar.empty())
        return line;
    line.type = config_editor_getCvarType(cvar.c_str());
    line.command = command;
    line.cvar = cvar;

    // The value: in quotes, or the rest of the line
    size_t start = line.text.find_first_not_of(" \t", pos);
    if (start != std::string::npos) {
        bool isQuoted = line.text[start] == '"';
        line.value = isQuoted ? config_editor_readArgument(line.text, start) : line.text.substr(start);
    }
    return line;
}

/** The names of the cvars the text runs by vstr: bind F9 "vstr fps1", seta fps1 "com_maxfps 125; bind F9 vstr fps2". */
static std::vector<std::string> config_editor_findVstr(const std::string& text)
{
    static const char separators[] = " \t;\"";
    std::vector<std::string> names;
    for (size_t pos = 0; pos + 4 < text.size(); pos++) {
        if (_strnicmp(text.c_str() + pos, "vstr", 4) != 0 || (pos > 0 && !strchr(separators, text[pos - 1])) || (text[pos + 4] != ' ' && text[pos + 4] != '\t'))
            continue;
        size_t start = text.find_first_not_of(" \t", pos + 4);
        if (start == std::string::npos)
            break;
        size_t end = text.find_first_of(separators, start);
        end = end == std::string::npos ? text.size() : end;
        if (end > start)
            names.push_back(text.substr(start, end - start));
        pos = end - 1;
    }
    return names;
}

/**
 * The scripts of the player: a cvar that nobody registers is not unknown when a line that stays runs it by vstr - a key,
 * a cvar of the game, a command, or another such cvar (a switch of two cvars runs each other).
 */
static void config_editor_findScripts(std::vector<configLine_t>& lines)
{
    std::vector<size_t> found;      // lines that stay, the cvars of their vstr are not looked up yet
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i].type != CONFIG_LINE_UNKNOWN)
            found.push_back(i);
    }
    while (!found.empty()) {
        std::vector<std::string> names = config_editor_findVstr(lines[found.back()].text);
        found.pop_back();
        for (const std::string& name : names) {
            for (size_t i = 0; i < lines.size(); i++) {
                if (lines[i].type == CONFIG_LINE_UNKNOWN && _stricmp(lines[i].cvar.c_str(), name.c_str()) == 0) {
                    lines[i].type = CONFIG_LINE_SCRIPT;
                    found.push_back(i);
                }
            }
        }
    }
}

std::vector<configLine_t> config_editor_parse(const std::string& content)
{
    std::vector<configLine_t> lines;
    for (size_t pos = 0; pos < content.size(); ) {
        size_t end = content.find('\n', pos);
        end = end == std::string::npos ? content.size() : end + 1;
        lines.push_back(config_editor_parseLine(content.substr(pos, end - pos)));
        pos = end;
    }
    config_editor_findScripts(lines);
    return lines;
}

/** A line as the game writes it. */
configLine_t config_editor_makeLine(const std::string& command, const std::string& cvar, const std::string& value)
{
    return config_editor_parseLine(command + " " + cvar + " \"" + value + "\"\n");
}

/**
 * The saved cvars of the game that have no line, with their values, in alphabetical order. Only the registered ones: in the
 * main menu the cvars of a map are not known to be saved.
 */
std::vector<configLine_t> config_editor_findMissing(const std::vector<configLine_t>& lines)
{
    std::set<std::string, configLess_t> used;
    for (const configLine_t& line : lines)
        used.insert(line.cvar);

    std::vector<configLine_t> missing;
    for (dvar_t* dvar = sortedDvars; dvar; dvar = dvar->next) {
        if (!(dvar->flags & DVAR_ARCHIVE) || (dvar->flags & DVAR_EXTERNAL) || used.count(dvar->name))
            continue;
        if (_stricmp(dvar->name, "cl_cdkey") == 0) // the game keeps it out of the config
            continue;
        configLine_t line;
        line.type = CONFIG_LINE_MISSING;
        line.command = "seta";
        line.cvar = dvar->name;
        line.value = Dvar_ValueToString(dvar, dvar->latchedValue);
        line.text = line.cvar + " \"" + line.value + "\"";
        missing.push_back(line);
    }
    return missing;
}
