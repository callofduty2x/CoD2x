/*
 * Masks the values of passwords in the texts of crash, freeze and error reports:
 *   +set rcon_password x +connect 1.2.3.4    ->  +set rcon_password *** +connect 1.2.3.4   (command line)
 *   ]rcon login x                            ->  ]rcon login ***                           (console input)
 *   "g_password" is: "x" default: ""         ->  "g_password" ***                          (console output)
 *   \name\Foo\password\x\rate\25000          ->  \name\Foo\password\***\rate\25000         (userinfo)
 *   "cod2x://%2Bpassword%20x%20%2Brcon.../"  ->  "cod2x://%2Bpassword%20***%20%2Brcon.../" (link, url encoded)
 *
 * A password is the value of any name that ends with "password" (rcon_password, g_password, sv_privatePassword, password,
 * a cvar of a mod) and of "rcon login". "set" joins all its arguments, so a value without quotes may have spaces:
 * everything is masked to the end of the line, on a command line to the next "+command".
 *
 * Other secrets, only the secret itself is masked:
 *   match login x                            ->  match login ***                (also the cvar match_login)
 *   "uuid": "x", "name": "Foo"               ->  "uuid": "***", "name": "Foo"   (match data, the same hashes)
 *   match create "http://a.b/1" "X-Auth-Token: x|Header2: y"  ->  "X-Auth-Token: ***|Header2: y"
 *   http://user:x@a.b/1                      ->  http://user:***@a.b/1
 */

#include "password_mask.h"

#include <stddef.h>

static char password_mask_toLower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static bool password_mask_isWordChar(char c)
{
    c = password_mask_toLower(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

static bool password_mask_isSpace(char c)
{
    return c == ' ' || c == '\t';
}

static int password_mask_hexValue(char c)
{
    c = password_mask_toLower(c);
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool password_mask_equals(const char* text, const char* textEnd, const char* lowerCase)
{
    while (text < textEnd && *lowerCase && password_mask_toLower(*text) == *lowerCase) {
        text++;
        lowerCase++;
    }
    return text == textEnd && !*lowerCase;
}

/** Reads the character at p (p < end) and moves p after it. In a cod2x:// link it is url decoded. */
static char password_mask_read(const char** p, const char* end, bool isUrl)
{
    const char* s = *p;
    if (isUrl && *s == '%' && end - s >= 3) {
        int high = password_mask_hexValue(s[1]);
        int low = password_mask_hexValue(s[2]);
        if (high >= 0 && low >= 0) {
            *p = s + 3;
            return (char)(high * 16 + low);
        }
    }
    *p = s + 1;
    return (isUrl && *s == '+') ? ' ' : *s;
}

static char password_mask_peek(const char* p, const char* end, bool isUrl)
{
    return p < end ? password_mask_read(&p, end, isUrl) : '\0';
}

/**
 * Finds the value after a password name that ends at p. Returns its start and sets valueEnd, or returns NULL when there is
 * no value. nameStart is the character before the name.
 */
static const char* password_mask_findValue(const char* p, const char* end, bool isUrl, bool isCommandLine, char nameStart, const char** valueEnd)
{
    char c = password_mask_peek(p, end, isUrl);

    // Userinfo: \password\value\...
    if (nameStart == '\\' && c == '\\') {
        password_mask_read(&p, end, isUrl);
        const char* value = p;
        while (p < end && password_mask_peek(p, end, isUrl) != '\\')
            password_mask_read(&p, end, isUrl);
        *valueEnd = p;
        return p > value ? value : NULL;
    }

    if (!password_mask_isSpace(c) && c != '"' && c != '\'' && c != ':' && c != '=')
        return NULL;

    // The closing quote of the name, ':' or '=', then spaces and the opening quote of the value
    char prev = '\0';
    if (c == '"' || c == '\'') {
        prev = password_mask_read(&p, end, isUrl);
        c = password_mask_peek(p, end, isUrl);
    }
    if (c == ':' || c == '=') {
        prev = password_mask_read(&p, end, isUrl);
        c = password_mask_peek(p, end, isUrl);
    }
    while (password_mask_isSpace(c) || c == '"') {
        prev = password_mask_read(&p, end, isUrl);
        c = password_mask_peek(p, end, isUrl);
    }

    if (p >= end || (isCommandLine && c == '+' && password_mask_isSpace(prev)))
        return NULL;

    const char* value = p;
    bool inQuotes = prev == '"';
    while (p < end) {
        const char* start = p;
        c = password_mask_read(&p, end, isUrl);

        if (inQuotes && c == '\\' && password_mask_peek(p, end, isUrl) == '"') {
            password_mask_read(&p, end, isUrl); // escaped quote
            c = '\0';
        } else if (c == '"') {
            inQuotes = !inQuotes && password_mask_isSpace(prev);
        } else if (isCommandLine && !inQuotes && password_mask_isSpace(c) && password_mask_peek(p, end, isUrl) == '+') {
            *valueEnd = start;
            return value;
        }
        prev = c;
    }
    *valueEnd = end;
    return value;
}

/** Finds the hash after "match login" (isJson false) or after the key "uuid" in match data (isJson true): one word or quoted text. */
static const char* password_mask_findHash(const char* p, const char* end, bool isUrl, bool isCommandLine, bool isJson, const char** valueEnd)
{
    char c = password_mask_peek(p, end, isUrl);
    char prev = '\0';
    if (c == '"') { // closing quote of the name
        prev = password_mask_read(&p, end, isUrl);
        c = password_mask_peek(p, end, isUrl);
    }
    if (isJson) {
        if (prev != '"' || c != ':')
            return NULL;
        password_mask_read(&p, end, isUrl);
        c = password_mask_peek(p, end, isUrl);
    } else if (!password_mask_isSpace(c) && c != '"') {
        return NULL;
    }
    while (password_mask_isSpace(c)) {
        prev = password_mask_read(&p, end, isUrl);
        c = password_mask_peek(p, end, isUrl);
    }
    if (!isJson && isCommandLine && c == '+')
        return NULL;

    bool inQuotes = c == '"';
    if (inQuotes)
        password_mask_read(&p, end, isUrl);

    const char* value = p;
    while (p < end) {
        c = password_mask_peek(p, end, isUrl);
        if (c == '"' || (!inQuotes && (password_mask_isSpace(c) || (isJson && (c == ',' || c == '}')))))
            break;
        password_mask_read(&p, end, isUrl);
        if (c == '\\' && inQuotes && p < end)
            password_mask_read(&p, end, isUrl); // escaped character
    }
    *valueEnd = p;
    return p > value ? value : NULL;
}

/** Finds the value of a HTTP header after its name: X-Auth-Token: value|Header2: value2 */
static const char* password_mask_findHeaderValue(const char* p, const char* end, bool isUrl, bool isCommandLine, bool inQuotes, const char** valueEnd)
{
    if (password_mask_peek(p, end, isUrl) != ':')
        return NULL;
    password_mask_read(&p, end, isUrl);
    while (password_mask_isSpace(password_mask_peek(p, end, isUrl)))
        password_mask_read(&p, end, isUrl);

    const char* value = p;
    char prev = ' ';
    while (p < end) {
        const char* start = p;
        char c = password_mask_read(&p, end, isUrl);
        bool isNextCommand = isCommandLine && !inQuotes && password_mask_isSpace(c) && password_mask_peek(p, end, isUrl) == '+';
        if (c == '|' || (c == '"' && prev != '\\') || isNextCommand) {
            p = start;
            break;
        }
        prev = c;
    }
    *valueEnd = p;
    return p > value ? value : NULL;
}

/** Finds the password in an url, p is after "://". In user:password@host only the password, in token@host the token. */
static const char* password_mask_findUrlPassword(const char* p, const char* end, bool isUrl, const char** valueEnd)
{
    const char* value = p;
    bool afterColon = false;
    *valueEnd = NULL;
    while (p < end) {
        const char* start = p;
        char c = password_mask_read(&p, end, isUrl);
        if (c == '/' || c == '"' || password_mask_isSpace(c))
            break;
        if (c == '@')
            *valueEnd = start; // the last one, a password may contain @
        if (c == ':' && !afterColon && !*valueEnd) {
            afterColon = true;
            value = p;
        }
    }
    return *valueEnd > value ? value : NULL;
}

/** Masks one line, the result is written to out (out <= line). Returns the end of the written text. */
static char* password_mask_line(const char* line, const char* end, char* out)
{
    bool isUrl = false;
    for (const char* p = line; end - p >= 8 && !isUrl; p++)
        isUrl = password_mask_equals(p, p + 8, "cod2x://");

    bool isCommandLine = false; // a "+command" was found
    bool inQuotes = false;
    bool afterRcon = false;
    bool afterMatch = false;
    char prev = '\0', prev2 = '\0'; // the last two characters

    const char* p = line;
    while (p < end) {
        const char* start = p;
        char c = password_mask_read(&p, end, isUrl);
        const char* value = NULL;
        const char* valueEnd = NULL;

        if (!password_mask_isWordChar(c)) {
            if (c == '+')
                isCommandLine = true;
            if (c == '"' && prev != '\\' && (!isUrl || *start == '%')) // not the quotes around a cod2x:// link
                inQuotes = !inQuotes;
            if (!password_mask_isSpace(c) && c != '"')
                afterRcon = afterMatch = false;
            if (c == '/' && prev == '/' && prev2 == ':')
                value = password_mask_findUrlPassword(p, end, isUrl, &valueEnd);
            prev2 = prev;
            prev = c;
        } else {
            while (p < end && password_mask_isWordChar(password_mask_peek(p, end, isUrl)))
                password_mask_read(&p, end, isUrl);

            bool isLogin = password_mask_equals(start, p, "login");
            bool isLineValue = (p - start >= 8 && password_mask_equals(p - 8, p, "password")) || (isLogin && afterRcon)
                || password_mask_equals(start, p, "match_login");
            if (isLineValue) {
                value = password_mask_findValue(p, end, isUrl, isCommandLine, prev, &valueEnd);
            } else if (isLogin && afterMatch) {
                value = password_mask_findHash(p, end, isUrl, isCommandLine, false, &valueEnd);
            } else if (prev == '"' && password_mask_equals(start, p, "uuid")) {
                value = password_mask_findHash(p, end, isUrl, isCommandLine, true, &valueEnd);
            } else if (password_mask_equals(start, p, "authorization") || password_mask_equals(start, p, "cookie")
                || (prev == '-' && (password_mask_equals(start, p, "token") || password_mask_equals(start, p, "key")
                    || password_mask_equals(start, p, "secret") || password_mask_equals(start, p, "auth")))) {
                value = password_mask_findHeaderValue(p, end, isUrl, isCommandLine, inQuotes, &valueEnd);
            }
            for (const char* skipped = p; value && skipped < value; ) {
                if (password_mask_read(&skipped, end, isUrl) == '"')
                    inQuotes = !inQuotes; // quotes between the name and the value
            }
            if (value && isLineValue)
                inQuotes = false; // masked to the end of the command, with the closing quote
            afterRcon = password_mask_equals(start, p, "rcon");
            afterMatch = password_mask_equals(start, p, "match");
            prev = prev2 = 'a';
        }

        while (start < (value ? value : p))
            *out++ = *start++;
        if (value) {
            for (int i = 0; i < 3 && i < valueEnd - value; i++)
                *out++ = '*';
            p = valueEnd;
        }
    }
    return out;
}

void password_mask_text(char* text)
{
    const char* p = text;
    char* out = text;
    while (*p) {
        const char* end = p;
        while (*end && *end != '\n' && *end != '\r')
            end++;
        out = password_mask_line(p, end, out);
        p = end;
        while (*p == '\n' || *p == '\r')
            *out++ = *p++;
    }
    *out = '\0';
}
