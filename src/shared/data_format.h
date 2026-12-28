#ifndef DATA_FORMAT_H
#define DATA_FORMAT_H

// Values in the texts between the server and the client (server_data.h): scoreboard_format.h, context_menu_format.h, teams_format.h

#include <string>
#include <vector>

#define DATA_FORMAT_FIELD_MAX   1023        // bytes of a field, a longer one is cut (a translated text is not longer)

std::string data_format_escape(const std::string& text);
std::string data_format_unescape(const std::string& text);
std::string data_format_getShort(const std::string& text);
std::vector<std::string> data_format_split(const std::string& text, char separator);
std::string data_format_getField(const std::vector<std::string>& fields, size_t index);
std::string data_format_makeColor(const float* rgb);
bool data_format_parseColor(const std::string& text, float* rgb);

#endif
