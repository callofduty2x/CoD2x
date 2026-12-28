/*
 * Values in the texts between the server and the client (server_data.cpp).
 *
 * They are escaped (data_format_escape): a text is a token of a server command, so there can not be a space, a quote, a percent sign ("%s" of the
 * engine) or a comment. "$" has a meaning in the deltas (data_delta.cpp), the others separate the values. A text the client translates starts
 * with a marker (localization.h): LOCALIZATION_MARKER_LOCALIZED is before the key of &"KEY", LOCALIZATION_MARKER_OPEN is the first character of a
 * localizedMessage().
 */

#include "data_format.h"

#include <string.h>

#include <algorithm>


static void data_format_appendHex(std::string* out, unsigned char byte)
{
    static const char hex[] = "0123456789abcdef";
    *out += hex[byte >> 4];
    *out += hex[byte & 15];
}

/** The text without the characters that have a meaning in the format or for the engine: space -> '+', others -> ~XX (hex). */
std::string data_format_escape(const std::string& text)
{
    std::string out;
    for (char letter : text) {
        unsigned char c = (unsigned char)letter;
        if (c == ' ') {
            out += '+';
        } else if (c < 0x20 || c >= 0x7f || strchr("\"%;|,:~+\\/$", c)) {
            out += '~';
            data_format_appendHex(&out, c);
        } else {
            out += letter;
        }
    }
    return out;
}

static int data_format_hexDigit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string data_format_unescape(const std::string& text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '+') {
            out += ' ';
        } else if (text[i] == '~' && i + 2 < text.size() && data_format_hexDigit(text[i + 1]) >= 0 && data_format_hexDigit(text[i + 2]) >= 0) {
            out += (char)(data_format_hexDigit(text[i + 1]) * 16 + data_format_hexDigit(text[i + 2]));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

/** The parts of the text between the separators, "" has one empty part. */
std::vector<std::string> data_format_split(const std::string& text, char separator)
{
    std::vector<std::string> parts;
    size_t start = 0;
    while (true) {
        size_t end = text.find(separator, start);
        if (end == std::string::npos) {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}

/** The unescaped text, at most DATA_FORMAT_FIELD_MAX bytes: a name or a text on one line is never longer, measuring a huge one is slow. */
std::string data_format_getShort(const std::string& text)
{
    return data_format_unescape(text).substr(0, DATA_FORMAT_FIELD_MAX);
}

/** Text of the field, "" when the record does not have it. */
std::string data_format_getField(const std::vector<std::string>& fields, size_t index)
{
    return index < fields.size() ? data_format_getShort(fields[index]) : "";
}

/** Color 0 .. 1 as "rrggbb", other numbers are cut to it (nan = 0). */
std::string data_format_makeColor(const float* rgb)
{
    std::string out;
    for (int i = 0; i < 3; i++)
        data_format_appendHex(&out, (unsigned char)(std::min(std::max(0.0f, rgb[i]), 1.0f) * 255.0f + 0.5f));
    return out;
}

/** Color "rrggbb" into 0 .. 1, false when the text is not a color. */
bool data_format_parseColor(const std::string& text, float* rgb)
{
    if (text.size() != 6)
        return false;
    for (int i = 0; i < 3; i++) {
        int high = data_format_hexDigit(text[i * 2]), low = data_format_hexDigit(text[i * 2 + 1]);
        if (high < 0 || low < 0)
            return false;
        rgb[i] = (float)(high * 16 + low) / 255.0f;
    }
    return true;
}
