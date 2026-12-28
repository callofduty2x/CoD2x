/*
 * Unit tests of src/shared/data_delta.cpp (what has changed between two versions of a text) and of the escaping it depends on
 * (src/shared/data_format.cpp). No game is needed: python tests/test_data_delta.py
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <random>
#include <string>
#include <vector>

#include "../../src/shared/data_delta.h"
#include "../../src/shared/data_format.h"

#define MAX_SIZE    40000       // SERVER_DATA_SIZE_MAX

static int checks = 0, failed = 0;

static void check(bool ok, const std::string& text)
{
    checks++;
    if (!ok) {
        failed++;
        printf("FAIL %s\n", text.c_str());
    }
}

/** Makes the delta, applies it and checks that the new text is the same and the delta is not longer than it. Returns the delta. */
static std::string checkRoundTrip(const std::string& name, const std::string& old, const std::string& text)
{
    std::string delta = data_delta_make(old, text), result = "not set";
    bool applied = data_delta_apply(old, delta, MAX_SIZE, &result);
    check(applied && result == text, name + ": the text is the same - got '" + result.substr(0, 200) + "', wanted '" + text.substr(0, 200)
        + "', delta '" + delta.substr(0, 200) + "'");
    check(delta.size() <= text.size(), name + ": the delta is not longer than the text");
    return delta;
}

/** Escaped text as the modules of the server make it. */
static std::string row(const std::string& name, const std::string& kills)
{
    return "0.0,2,3,," + data_format_escape(name) + ":" + kills + ":12";
}

// ------------------------------------------------------------------------------------------------------------------------------ tests

/** Exact deltas. The format is a part of the protocol, a client has to understand the deltas of a newer server. */
static void testFormat()
{
    const std::string old = "9,7|0.0,2,3,,Pepik:9:12|1.0,2,1,,Franta:28:15";
    const struct { const char* name; const char* text; const char* delta; } cases[] = {
        { "nothing changed", "9,7|0.0,2,3,,Pepik:9:12|1.0,2,1,,Franta:28:15", "$AtB" },
        { "the same length", "9,7|0.0,2,3,,Pepik:8:12|1.0,2,1,,Franta:28:15", "$AT8$AZ" },
        { "9 -> 10", "9,7|0.0,2,3,,Pepik:10:12|1.0,2,1,,Franta:28:15", "$AT10$BZ" },
        { "a longer name", "9,7|0.0,2,3,,PepikTheGreat:9:12|1.0,2,1,,Franta:28:15", "$ASTheGreat$Pb" },
        { "a shorter name", "9,7|0.0,2,3,,Pepik:9:12|1.0,2,1,,Fr:28:15", "$AjB$IG" },
        { "a new player", "9,7|0.0,2,3,,Pepik:9:12|1.0,2,1,,Franta:28:15|2.0,1,,,Karel:0:0", "$AtB|2.0,1,,,Karel:0:0" },
        { "a player left", "9,7|1.0,2,1,,Franta:28:15", "$AE$oBV" },
        { "another order", "9,7|1.0,2,1,,Franta:28:15|0.0,2,3,,Pepik:9:12", "$AE$oBV$zCU" },
        { "empty", "", "" },
    };
    for (const auto& test : cases) {
        std::string delta = checkRoundTrip(test.name, old, test.text);
        check(delta == test.delta, std::string(test.name) + ": the delta is " + test.delta + " - got " + delta);
    }
    check(checkRoundTrip("both empty", "", "") == "", "both empty: an empty delta");
    check(checkRoundTrip("no old text", "", "abc") == "abc", "no old text: the text itself");
}

/** One change at every place of the text, every length of it. The numbers of the delta have 1, 2, 3 and 4 characters. */
static void testLengths()
{
    std::mt19937 random(1);
    std::string old;
    for (int i = 0; i < 300; i++)
        old += (char)('a' + random() % 26);
    for (int at = 0; at <= (int)old.size(); at += 7) {
        for (int length : { 0, 1, 2, 3, 4, 5, 31, 32, 33, 64 }) {
            std::string name = "at " + std::to_string(at) + " length " + std::to_string(length);
            std::string text = old;
            checkRoundTrip("deleted " + name, old, text.erase(at, length));
            text = old;
            checkRoundTrip("inserted " + name, old, text.insert(at, std::string(length, 'X')));
            text = old;
            checkRoundTrip("replaced " + name, old, text.replace(at, length, "#1"));
        }
    }

    for (int size : { 31, 32, 33, 1023, 1024, 1025, 32767, 32768, 32769, MAX_SIZE }) {
        std::string big;
        for (int i = 0; i < size; i++)
            big += (char)('a' + random() % 26);
        std::string name = "size " + std::to_string(size);
        check(checkRoundTrip(name + " the same", big, big).size() <= 6, name + ": the same text is one copy");
        check(checkRoundTrip(name + " the first letter", big, "#" + big.substr(1)).size() <= 8, name + ": the first letter and one copy");
        checkRoundTrip(name + " the halves swapped", big, big.substr(size / 2) + big.substr(0, size / 2));
        checkRoundTrip(name + " no old text", "", big);
    }
}

/** A copy can run into the characters it is just writing. */
static void testRepeated()
{
    check(checkRoundTrip("one letter", "", std::string(1000, 'a')).size() <= 6, "one letter 1000 times: a letter and one copy");
    std::string text;
    for (int i = 0; i < 100; i++)
        text += "|c1,t,40,c,Heading";
    check(checkRoundTrip("repeated records", "", text).size() <= 30, "repeated records: one of them and one copy");

    // The search tries only the last of many equal places, the right one is the expected one
    std::string old = text + "|the end";
    std::string delta = checkRoundTrip("the first of equal records", old, "|c10" + old.substr(3));
    check(delta.size() <= 14, "the first of equal records: the rest is one copy - got " + delta);
}

/** The delta knows only escaped texts: nothing in them can be a copy or break the server command. */
static void testEscape()
{
    std::string all;
    for (int c = 1; c < 256; c++)
        all += (char)c;
    std::string escaped = data_format_escape(all);
    check(data_format_unescape(escaped) == all, "escape: all characters come back");
    bool safe = true;
    for (char c : escaped)
        safe = safe && c > 0x20 && c < 0x7f && !strchr("$\"%;\\/|,:", c);
    check(safe, "escape: no character of the delta, the format or the commands");

    check(data_format_escape("^1Ji\xc5\x99\xc3\xad") == "^1Ji~c5~99~c3~ad", "escape: UTF-8 letters and colors");
    const float color[3] = { 0.2f, 1.0f, 0.5f }, wrong[3] = { -1.0f, 7.0f, NAN };
    float parsed[3];
    check(data_format_makeColor(color) == "33ff80" && data_format_makeColor(wrong) == "00ff00", "color: rrggbb, wrong numbers are cut");
    check(data_format_parseColor("33ff80", parsed) && data_format_makeColor(parsed) == "33ff80", "color: comes back");
    check(!data_format_parseColor("33ff8", parsed) && !data_format_parseColor("33ff8z", parsed) && !data_format_parseColor("", parsed), "color: a wrong text");
    check(data_format_unescape("a~") == "a~" && data_format_unescape("~c") == "~c" && data_format_unescape("~zz") == "~zz", "escape: a wrong code stays");
}

static void testNames()
{
    const char* names[] = { "", "Pepik", "^1Pepik", "^2Pepik", "^2Pe^1pik", "Ji\xc5\x99\xc3\xad", "^1Ji\xc5\x99\xc3\xad", "^1Ji\xc5\x99\xc3\xadk",
        "\xc5\x99", "\xc5\xbe", "\xd0\x9a\xd0\xb8\xd1\x80\xd0\xb8\xd0\xbb\xd0\xbb", "^3\xd0\x9a\xd0\xb8\xd1\x80\xd0\xb8\xd0\xbb\xd0\xbb",
        "\xf0\x9f\x98\x80", "$AtB", "$", "$$$$$$$$$$", "100% ; \"quote\" // a|b,c:d~e+f\\n" };
    for (const char* before : names) {
        for (const char* after : names) {
            std::string name = std::string("name ") + before + " -> " + after;
            std::string old = row(before, "9"), delta = checkRoundTrip(name, old, row(after, "10")), text;
            data_delta_apply(old, delta, MAX_SIZE, &text);
            std::string received = data_format_getField(data_format_split(text.substr(strlen("0.0,2,3,,")), ':'), 0);
            check(received == after, name + ": the client has the name");
        }
    }
    check(checkRoundTrip("color", row("^1Pepik", "9"), row("^2Pepik", "9")).size() < 10, "another color of a name is a short delta");
}

/** Random edits of texts with few different letters: there are many places a copy can be from. */
static void testRandom()
{
    std::mt19937 random(2);
    auto number = [&](int max) { return (int)(random() % max); };
    auto letters = [&](int count, int different) {
        std::string text;
        for (int i = 0; i < count; i++)
            text += (char)('a' + number(different));
        return text;
    };
    for (int i = 0; i < 20000 && failed < 20; i++) {
        int different = 1 + number(8);
        std::string old = letters(number(400), different), text = old;
        for (int edits = number(8); edits > 0; edits--) {
            size_t at = number((int)text.size() + 1);
            if (number(2))
                text.erase(at, number(30));
            else
                text.insert(at, letters(number(30), different));
        }
        checkRoundTrip("random " + std::to_string(i), old, text);
    }
}

/** An update of a table is a small part of it. */
static void testSize()
{
    std::mt19937 random(3);
    for (int players : { 10, 48 }) {
        std::vector<int> kills(players), pings(players, 50);
        auto table = [&]() {
            std::string text = "9,7";
            for (int i = 0; i < players; i++)
                text += "|" + std::to_string(i) + ".0,2,,,Player" + std::to_string(i) + ":" + std::to_string(kills[i]) + ":" + std::to_string(pings[i]);
            return text;
        };
        size_t deltas = 0, texts = 0;
        for (int i = 0; i < 200; i++) {
            std::string old = table();
            kills[random() % players]++;
            for (int j = 0; j < players / 5; j++)
                pings[random() % players] = 20 + random() % 100;
            std::string text = table();
            deltas += checkRoundTrip("table", old, text).size();
            texts += text.size();
        }
        check(deltas < texts / 5, std::to_string(players) + " players: an update is less than a fifth of the table - got " + std::to_string(deltas / 200)
            + " of " + std::to_string(texts / 200));
    }
}

/** A wrong delta is refused, it never reads or writes outside (the test is built with the checks of the library). */
static void testWrong()
{
    const std::string old = "0123456789";
    std::string text = "kept";
    for (const char* delta : { "$", "$A", "$Ag", "$gggggggA", "$Agggggggg", "$ A", "$A ", "$BE", "$UB", "$\x80\x80", "abc$", "$AK$BZ$zzzzzA" })
        check(!data_delta_apply(old, delta, 100, &text), std::string("wrong: ") + delta);
    check(!data_delta_apply("", "$AB", 100, &text), "wrong: a copy from an empty text");
    check(text == "kept", "wrong: the text is not touched");

    check(data_delta_apply(old, "$AKab", 12, &text) && text == "0123456789ab", "limit: exactly the maximum");
    check(!data_delta_apply(old, "$AKab", 11, &text), "limit: one letter more");
    check(!data_delta_apply(old, "$AK", 9, &text), "limit: a copy longer than the maximum");
    check(!data_delta_apply(old, "$A------A", 9, &text), "limit: a very long copy");

    // Shortened and random ones
    std::mt19937 random(4);
    std::string good = data_delta_make(old + "|" + old, old + "x|" + old + "yy|0123");
    for (size_t i = 0; i < good.size(); i++)
        data_delta_apply(old + "|" + old, good.substr(0, i), 100, &text);
    for (int i = 0; i < 50000; i++) {
        std::string delta;
        for (int length = random() % 30; length > 0; length--)
            delta += "$$$ABCgz09-_ab~|\x80\xff"[random() % 18];
        text.clear();
        if (data_delta_apply(random() % 2 ? old : "", delta, 100, &text))
            check(text.size() <= 100, "random delta: the text is not over the maximum");
        else
            check(text.empty(), "random delta: a refused one does not set the text");
    }
}

int main()
{
    const struct { const char* name; void (*run)(); } tests[] = {
        { "format", testFormat }, { "lengths", testLengths }, { "repeated", testRepeated }, { "escape", testEscape }, { "names", testNames },
        { "random", testRandom }, { "size", testSize }, { "wrong", testWrong },
    };
    for (const auto& test : tests) {
        int before = failed;
        test.run();
        printf("%s %s\n", failed == before ? "PASS" : "FAIL", test.name);
    }
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
