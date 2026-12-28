/*
 * The difference of two versions of a text, as short as possible. The other side has the old version and makes the new one from it.
 *
 * The delta are characters of the new text, and between them copies of what is already known: the old text and the written part of the new one.
 *
 *   $<place><length>     copy <length> characters from <place>
 *
 * The place is counted from the one behind the last copy (and as many characters further as were written since then), so it is 0 when only
 * some characters were replaced by others. Example:
 *
 *   old    9,7|0.0,2,3,,Pepik:31:12|1.0,2,1,,Franta:28:15
 *   new    9,7|0.0,2,3,,Pepik:32:12|1.0,2,1,,Franta:28:15
 *   delta  $AU2$AZ                 A = 0, U = 20, Z = 25
 *
 * Repeated parts are copied also when there is no old text, so the first version is shorter too. The delta is never longer than the text. It has
 * only characters that are in the text, "$", letters, digits, "-" and "_"; the text itself must not have "$" (data_format_escape).
 *
 * Unit tests: python tests/test_data_delta.py
 */

#include "data_delta.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#define DATA_DELTA_COPY             '$'
#define DATA_DELTA_KEY              4           // characters a copy is searched by
#define DATA_DELTA_HASH_SIZE        4096
#define DATA_DELTA_PLACES_MAX       32          // the last places with the same characters that are tried
#define DATA_DELTA_NEAR             2           // places around the expected one that are tried: "9" -> "10" moves the rest by one
#define DATA_DELTA_LONG             64          // characters that are enough to not look for a longer copy

// Digits of the numbers: 5 bits in one, the second half of them = another one follows
static const char data_delta_digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";


static void data_delta_writeNumber(std::string* out, unsigned int number)
{
    do {
        unsigned int digit = number & 31;
        number >>= 5;
        *out += data_delta_digits[digit | (number ? 32 : 0)];
    } while (number);
}

static bool data_delta_readNumber(const std::string& text, size_t* at, unsigned int* number)
{
    *number = 0;
    for (int shift = 0; shift < 30 && *at < text.size(); shift += 5) {
        const char* digit = (const char*)memchr(data_delta_digits, text[(*at)++], 64);
        if (!digit)
            return false;
        unsigned int value = (unsigned int)(digit - data_delta_digits);
        *number |= (value & 31) << shift;
        if (value < 32)
            return true;
    }
    return false;
}

static int data_delta_getNumberLength(unsigned int number)
{
    int length = 1;
    while (number >>= 5)
        length++;
    return length;
}

/** Signed number as an unsigned one, a small one stays small: 0, -1, 1, -2 -> 0, 1, 2, 3. */
static unsigned int data_delta_fromSigned(int number)
{
    return number < 0 ? (unsigned int)(-(number + 1)) * 2 + 1 : (unsigned int)number * 2;
}

static int data_delta_toSigned(unsigned int number)
{
    return number & 1 ? -(int)(number >> 1) - 1 : (int)(number >> 1);
}

static unsigned int data_delta_hash(const char* text)
{
    unsigned int key;
    memcpy(&key, text, DATA_DELTA_KEY);
    return (key * 2654435761u) >> 20;       // 12 bits = DATA_DELTA_HASH_SIZE
}

/** The new text as a delta to the old one. */
std::string data_delta_make(const std::string& old, const std::string& text)
{
    const std::string known = old + text;
    const int size = (int)known.size();
    std::vector<int> last(DATA_DELTA_HASH_SIZE, -1);        // the last place with the hash
    std::vector<int> previous(size, -1);                    // the place with the same hash before it
    int indexed = 0;                                        // the places before it can be found

    std::string delta;
    int expected = 0;
    for (int at = (int)old.size(); at < size; ) {
        for (; indexed < at && indexed + DATA_DELTA_KEY <= size; indexed++) {
            int& place = last[data_delta_hash(&known[indexed])];
            previous[indexed] = place;
            place = indexed;
        }

        int bestFrom = 0, bestLength = 0, bestGain = 0;
        auto tryPlace = [&](int from) {
            if (from < 0 || from >= at)
                return;
            int length = 0;
            while (at + length < size && known[from + length] == known[at + length])
                length++;
            int gain = length - 1 - data_delta_getNumberLength(data_delta_fromSigned(from - expected)) - data_delta_getNumberLength(length);
            if (gain > bestGain) {
                bestGain = gain;
                bestFrom = from;
                bestLength = length;
            }
        };
        for (int i = -DATA_DELTA_NEAR; i <= DATA_DELTA_NEAR; i++)
            tryPlace(expected + i);
        if (bestLength < DATA_DELTA_LONG && at + DATA_DELTA_KEY <= size) {
            int place = last[data_delta_hash(&known[at])];
            for (int i = 0; i < DATA_DELTA_PLACES_MAX && place >= 0; i++, place = previous[place])
                tryPlace(place);
        }

        if (bestGain > 0) {
            delta += DATA_DELTA_COPY;
            data_delta_writeNumber(&delta, data_delta_fromSigned(bestFrom - expected));
            data_delta_writeNumber(&delta, bestLength);
            expected = bestFrom + bestLength;
            at += bestLength;
        } else {
            delta += known[at++];
            expected++;
        }
    }
    return delta;
}

/** Makes the new text from the old one, false = the delta is wrong or the text would be longer than maxSize. */
bool data_delta_apply(const std::string& old, const std::string& delta, size_t maxSize, std::string* text)
{
    std::string known = old;
    maxSize += old.size();
    int expected = 0;
    for (size_t at = 0; at < delta.size(); ) {
        if (delta[at] != DATA_DELTA_COPY) {
            if (known.size() >= maxSize)
                return false;
            known += delta[at++];
            expected++;
            continue;
        }
        at++;
        unsigned int place, length;
        if (!data_delta_readNumber(delta, &at, &place) || !data_delta_readNumber(delta, &at, &length))
            return false;
        int from = expected + data_delta_toSigned(place);
        if (from < 0 || from >= (int)known.size() || length > maxSize - known.size())
            return false;
        for (unsigned int i = 0; i < length; i++) {         // it can run into what it writes
            char letter = known[from + i];
            known += letter;
        }
        expected = from + (int)length;
    }
    *text = known.substr(old.size());
    return true;
}
