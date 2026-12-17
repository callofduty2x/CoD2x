#ifndef JSON_H
#define JSON_H

#include "mongoose/mongoose.h"
#include <stdbool.h>
#include <string.h>
#include <functional>
#include <string>
#include <vector>

// Get string field. Caller provides buffer.
// Returns true if found, false otherwise.
static inline bool json_get_str(const char *json, const char *path, char *out, size_t out_len) 
{
    struct mg_str j = mg_str(json);

    // 1) Try as string
    char *s = mg_json_get_str(j, path);
    if (s != NULL) {
        strncpy(out, s, out_len - 1);
        out[out_len - 1] = '\0';
        mg_free(s);
        return true;
    }

    // 2) Try as number, format with no decimals
    double num;
    if (mg_json_get_num(j, path, &num)) {
        if (out_len > 0) {
            snprintf(out, out_len, "%.0f", num);
            out[out_len - 1] = '\0';
        }
        return true;
    }

    // 3) Optional: support booleans as strings
    bool b;
    if (mg_json_get_bool(j, path, &b)) {
        const char *val = b ? "true" : "false";
        strncpy(out, val, out_len - 1);
        out[out_len - 1] = '\0';
        return true;
    }

    // Not found or unsupported type
    return false;
}

// Get string field of any length. Empty when it is missing, null or not a string.
static inline std::string json_get_string(const char *json, const char *path) {
    char *s = mg_json_get_str(mg_str(json), path);
    if (s == NULL)
        return std::string();
    std::string value = s;
    mg_free(s);
    return value;
}

// Appends the items of a string array to 'out', stops at the first item that is missing and after maxItems
static inline void json_get_str_array(const char *json, const char *path, std::vector<std::string> *out, int maxItems = 1000) {
    for (int i = 0; i < maxItems; i++) {
        std::string itemPath = std::string(path) + "[" + std::to_string(i) + "]";
        char *s = mg_json_get_str(mg_str(json), itemPath.c_str()); // of any length
        if (s == NULL)
            break;
        out->push_back(s);
        mg_free(s);
    }
}

// Get numeric field
static inline bool json_get_num(const char *json, const char *path, double *out) {
    struct mg_str j = mg_str(json);
    return mg_json_get_num(j, path, out);
}

// Get boolean field
static inline bool json_get_bool(const char *json, const char *path, bool *out) {
    struct mg_str j = mg_str(json);
    return mg_json_get_bool(j, path, out);
}

// Get long integer field
static inline bool json_get_long(const char *json, const char *path, long *out) {
    struct mg_str j = mg_str(json);
    // Use a sentinel value unlikely to appear in real data
    long sentinel = 0x7fffffffL;  // 2147483647
    long val = mg_json_get_long(j, path, sentinel);
    if (val == sentinel) return false;
    *out = val;
    return true;
}

/**
 * @brief Iterates over elements of a JSON array at the specified path and invokes a callback for each element.
 *
 * This function parses the given JSON string, locates the array at the provided JSON path,
 * and for each element in the array, calls the user-provided callback function.
 *
 * @param json The JSON string to parse.
 * @param path The JSON path to the target array (e.g., ".items").
 * @param cb       Callback invoked for each element: (index, value, length)
 *                 - @p index  = array index (0-based)
 *                 - @p value  = pointer to the raw JSON value (not nul-terminated)
 *                 - @p length = length of the value
 * @return false if callback returns false for any element, true otherwise.
 */
static inline bool json_iter_array(const char *json, const char *path, const std::function<bool(int,const char*,int)> &cb) {
    struct mg_str j = mg_str(json);
    struct mg_str arr = mg_json_get_tok(j, path); // get array token
    if (arr.buf == NULL) return true;

    size_t ofs = 0;
    struct mg_str key, val;
    int index = 0;
    while ((ofs = mg_json_next(arr, ofs, &key, &val)) > 0) {
        if (!cb(index++, val.buf, (int) val.len)) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Iterates over properties of a JSON object at the specified path and invokes a callback for each property.
 *
 * This function parses the given JSON string, locates the object at the provided JSON path,
 * and for each property in the object, calls the user-provided callback function.
 * Values are automatically converted to strings (numbers become "123", booleans become "true"/"false").
 *
 * @param json The JSON string to parse.
 * @param path The JSON path to the target object (e.g., ".user" or "" for root object).
 * @param cb       Callback invoked for each property: (key, value)
 *                 - @p key   = property key as null-terminated string
 *                 - @p value = property value as null-terminated string (converted from any JSON type)
 * @return false if callback returns false for any property, true otherwise.
 */
static inline bool json_iter_object(const char *json, const char *path, const std::function<bool(const std::string&, const std::string&)> &cb) {
    struct mg_str j = mg_str(json);
    struct mg_str obj = mg_json_get_tok(j, path); // get object token
    if (obj.buf == NULL) return true;

    size_t ofs = 0;
    struct mg_str key, val;
    while ((ofs = mg_json_next(obj, ofs, &key, &val)) > 0) {
        // Convert key to string (remove quotes if present)
        std::string keyStr;
        if (key.len > 2 && key.buf[0] == '"' && key.buf[key.len-1] == '"') {
            keyStr = std::string(key.buf + 1, key.len - 2);
        } else {
            keyStr = std::string(key.buf, key.len);
        }
        
        // Build path for this property and use json_get_str to convert value
        std::string propPath = std::string(path) + "." + keyStr;
        char valueBuffer[512];
        std::string valueStr;
        
        if (json_get_str(json, propPath.c_str(), valueBuffer, sizeof(valueBuffer))) {
            valueStr = std::string(valueBuffer);
        } else {
            // Fallback: use raw value
            valueStr = std::string(val.buf, val.len);
        }
        
        if (!cb(keyStr, valueStr)) {
            return false;
        }
    }
    return true;
}

/**
 * Returns the length (2-4) of a valid UTF-8 multi-byte sequence starting at in[i],
 * or 0 if the bytes at that position are not valid UTF-8.
 */
static inline size_t json_utf8_sequence_length(const std::string &in, size_t i) {
    unsigned char c = (unsigned char) in[i];
    size_t len;
    unsigned int cp;
    if (c >= 0xC2 && c <= 0xDF)      { len = 2; cp = c & 0x1F; }
    else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0F; }
    else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
    else return 0;
    if (i + len > in.size()) return 0;
    for (size_t k = 1; k < len; k++) {
        unsigned char cc = (unsigned char) in[i + k];
        if ((cc & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (cc & 0x3F);
    }
    // Reject overlong encodings, UTF-16 surrogates and code points above U+10FFFF
    if ((len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000)) return 0;
    if (cp >= 0xD800 && cp <= 0xDFFF) return 0;
    if (cp > 0x10FFFF) return 0;
    return len;
}

/**
 * Escape a string for JSON output.
 * Example: json_escape_string("Hello \"world\"", escaped, sizeof(escaped)); => "Hello \"world\""
 */
static inline std::string json_escape_string(const std::string &in) {
    std::string out;
    out.reserve(in.size() * 2 + 16); // Worst case: every char escapes to two chars, plus a few \uXXXX. Reserve some headroom.

    for (size_t i = 0; i < in.size(); i++) {
        unsigned char c = (unsigned char) in[i];
        switch (c) {
            case '"':  out.push_back('\\'); out.push_back('"'); break;
            case '\\': out.push_back('\\'); out.push_back('\\'); break;
            case '\b': out.push_back('\\'); out.push_back('b');  break;
            case '\f': out.push_back('\\'); out.push_back('f');  break;
            case '\n': out.push_back('\\'); out.push_back('n');  break;
            case '\r': out.push_back('\\'); out.push_back('r');  break;
            case '\t': out.push_back('\\'); out.push_back('t');  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", (unsigned) c);
                    buf[sizeof(buf) - 1] = '\0';
                    out.append(buf);
                } else if (c < 0x80) {
                    out.push_back(static_cast<char>(c));
                } else {
                    // Keep valid UTF-8 sequences as they are. Any other byte (e.g. CP1252 text from
                    // the game console or player names) would make the JSON invalid UTF-8,
                    // so it is escaped as a Latin-1 code point instead.
                    size_t seqLen = json_utf8_sequence_length(in, i);
                    if (seqLen > 0) {
                        out.append(in, i, seqLen);
                        i += seqLen - 1;
                    } else {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", (unsigned) c);
                        buf[sizeof(buf) - 1] = '\0';
                        out.append(buf);
                    }
                }
        }
    }
    return out;
}

// Appends a "fieldName":[ "line", ... ] array, splitting text on newlines (empty lines skipped)
static inline void json_appendLines(std::string& out, const char* fieldName, const char* text) {
    out += "\"";
    out += fieldName;
    out += "\":[";

    const char* p = text ? text : "";
    bool first = true;
    while (*p) {
        const char* lineStart = p;
        while (*p && *p != '\n' && *p != '\r') ++p;
        size_t lineLen = (size_t)(p - lineStart);
        if (lineLen > 0) {
            if (!first) out += ",";
            first = false;
            out += "\"";
            out += json_escape_string(std::string(lineStart, lineLen));
            out += "\"";
        }
        while (*p == '\n' || *p == '\r') ++p;
    }
    out += "]";
}

#endif