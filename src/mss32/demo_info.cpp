/*
 * Reads the basic information (map, server, player, length) from a demo file .dm_1 without playing it.
 *
 * A demo comes from other people and can be damaged or made to harm. The functions of the engine can not be used: they
 * write into the state of the running client, end in Com_Error and do not check all the sizes. This reader has its own
 * state, every read is checked and nothing is written outside of its buffers. It uses no engine function at all, so it
 * runs on a background thread.
 *
 * The file (cmd_Record 0040c140, CL_WriteDemoMessage 0040c060, CL_ReadDemoMessage 0040c5b0)
 *   int32 sequence, int32 size, size bytes of a server message; a stopped recording ends with the sequence and size -1.
 *   The first message is the gamestate made when the recording started: the config strings, the baselines of the entities
 *   and the number of the player who records. The next ones are the messages of the server, the first snapshot is whole
 *   (not a delta of an older one).
 *
 * A message (CL_ParseServerMessage 004143e0)
 *   int32 of the acknowledged reliable command, the rest is compressed byte by byte with a fixed Huffman code. Then the
 *   commands svc_*. Bits and bytes are mixed like in Quake 3: single bits fill their own byte, whole bytes are read
 *   from the next byte that is not used yet.
 *
 * The name of the player is in no config string, only in the client states of the snapshots. They are behind the player
 * state and the entities of the snapshot, so these have to be read over field by field.
 *
 * The length is the server time of the last snapshot minus the first one. To not read the whole file, the messages are
 * looked for in the last part of it: a place is the start of a message when a chain of headers with rising sequence
 * numbers leads from it to the end of the file.
 */

#include "demo_info.h"

#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#define DEMO_MAX_MSGLEN         0x20000     // of a message, also when it is unpacked
#define DEMO_HEADER_SIZE        8           // sequence and size
#define DEMO_START_MESSAGES     200         // the first snapshot has to be in the first messages

#define SVC_NOP                 0
#define SVC_GAMESTATE           1
#define SVC_CONFIGSTRING        2
#define SVC_BASELINE            3
#define SVC_SERVERCOMMAND       4
#define SVC_SNAPSHOT            6
#define SVC_EOF                 7

#define CONFIGSTRING_SERVERINFO 0
#define CONFIGSTRING_SYSTEMINFO 1
#define CONFIGSTRING_COUNT      0x800
#define ENTITY_NUM_BITS         10
#define ENTITY_NUM_NONE         0x3ff       // ends the entities of a snapshot
#define CLIENT_NUM_BITS         6

// Codes of the bytes in the Huffman tree MSG_InitHuffman (00447670) builds from its table (0059cb58). The first bit of a
// code is its lowest one.
#define HUFFMAN_MAX_BITS        11
struct huffmanCode_t {
    uint16_t code;
    uint8_t bits;
};
static const huffmanCode_t demo_info_huffmanCodes[256] = {
    {0x0002, 2}, {0x001b, 5}, {0x0048, 7}, {0x006c, 7}, {0x00a1, 8}, {0x0011, 8}, {0x0010, 7}, {0x003f, 6},
    {0x0015, 5}, {0x0034, 7}, {0x0069, 7}, {0x000b, 7}, {0x0013, 7}, {0x002d, 6}, {0x0039, 8}, {0x00ac, 9},
    {0x0025, 7}, {0x0058, 9}, {0x01f0, 9}, {0x01f8, 9}, {0x01dd, 10}, {0x03f3, 10}, {0x022b, 10}, {0x0323, 10},
    {0x00f4, 9}, {0x018d, 10}, {0x00ab, 10}, {0x0363, 10}, {0x01eb, 10}, {0x0043, 8}, {0x004f, 9}, {0x00d4, 8},
    {0x0037, 6}, {0x00d3, 10}, {0x0044, 9}, {0x02cd, 10}, {0x03c5, 10}, {0x03f9, 10}, {0x030d, 10}, {0x03cd, 10},
    {0x0094, 9}, {0x01ac, 10}, {0x0033, 10}, {0x0014, 10}, {0x0271, 10}, {0x02f0, 10}, {0x01f4, 9}, {0x0078, 8},
    {0x0027, 7}, {0x00c3, 8}, {0x00ef, 8}, {0x0197, 9}, {0x0053, 8}, {0x00b1, 8}, {0x000d, 9}, {0x0161, 9},
    {0x0007, 9}, {0x00f1, 9}, {0x0199, 9}, {0x0191, 10}, {0x0123, 10}, {0x00bc, 9}, {0x0144, 9}, {0x01f3, 10},
    {0x00cf, 8}, {0x0050, 7}, {0x007c, 7}, {0x0004, 7}, {0x0021, 8}, {0x0051, 8}, {0x0080, 9}, {0x0070, 9},
    {0x013d, 9}, {0x0063, 10}, {0x02d7, 10}, {0x0371, 10}, {0x019d, 9}, {0x02ab, 10}, {0x01c7, 10}, {0x0333, 10},
    {0x012c, 9}, {0x009d, 10}, {0x016b, 10}, {0x036b, 10}, {0x01d3, 10}, {0x0171, 10}, {0x01e3, 10}, {0x0233, 10},
    {0x00d7, 10}, {0x02cb, 10}, {0x0170, 9}, {0x00a8, 9}, {0x00c7, 9}, {0x0105, 9}, {0x00eb, 9}, {0x00d8, 8},
    {0x00f3, 9}, {0x003c, 8}, {0x01ab, 9}, {0x018f, 9}, {0x0097, 9}, {0x0030, 7}, {0x0041, 8}, {0x014f, 9},
    {0x001c, 6}, {0x0028, 8}, {0x00bd, 9}, {0x00c4, 9}, {0x0098, 8}, {0x008f, 9}, {0x000c, 8}, {0x00b3, 8},
    {0x0085, 8}, {0x008c, 8}, {0x0047, 8}, {0x0079, 8}, {0x0059, 7}, {0x0040, 7}, {0x0017, 8}, {0x0019, 8},
    {0x004b, 8}, {0x00e1, 8}, {0x00a3, 8}, {0x0073, 8}, {0x006f, 8}, {0x0068, 7}, {0x0008, 7}, {0x0065, 7},
    {0x001f, 6}, {0x0029, 7}, {0x004c, 7}, {0x007d, 7}, {0x000f, 8}, {0x0083, 8}, {0x0001, 8}, {0x0087, 8},
    {0x0067, 8}, {0x00e7, 8}, {0x0057, 8}, {0x0074, 8}, {0x01cb, 9}, {0x01c4, 9}, {0x0081, 9}, {0x004d, 9},
    {0x0131, 9}, {0x0163, 10}, {0x0180, 9}, {0x03d7, 10}, {0x002b, 10}, {0x0145, 10}, {0x006b, 10}, {0x003d, 10},
    {0x032b, 10}, {0x00f9, 10}, {0x00e3, 10}, {0x0245, 10}, {0x012b, 10}, {0x0031, 10}, {0x03eb, 10}, {0x01b9, 10},
    {0x0114, 9}, {0x01f9, 10}, {0x0133, 10}, {0x002c, 10}, {0x02dd, 10}, {0x01c1, 10}, {0x031d, 10}, {0x01d1, 10},
    {0x0138, 9}, {0x0061, 10}, {0x02e3, 10}, {0x0345, 10}, {0x026b, 10}, {0x00cd, 10}, {0x00cb, 10}, {0x014d, 10},
    {0x0038, 9}, {0x03c1, 10}, {0x023d, 10}, {0x03bc, 10}, {0x00c5, 10}, {0x03ac, 10}, {0x03e3, 10}, {0x0299, 10},
    {0x03d3, 10}, {0x0214, 10}, {0x0203, 10}, {0x01bc, 10}, {0x029d, 10}, {0x0381, 10}, {0x0263, 10}, {0x008d, 10},
    {0x0054, 8}, {0x0103, 9}, {0x005d, 8}, {0x0020, 6}, {0x0009, 7}, {0x03c7, 10}, {0x0307, 10}, {0x00b8, 8},
    {0x01f1, 9}, {0x022c, 10}, {0x0045, 10}, {0x0003, 10}, {0x011d, 10}, {0x01c5, 10}, {0x034d, 10}, {0x001d, 10},
    {0x0000, 9}, {0x03b9, 10}, {0x00dd, 10}, {0x0181, 10}, {0x010d, 10}, {0x00b9, 10}, {0x01cd, 10}, {0x0394, 10},
    {0x01bd, 10}, {0x0194, 10}, {0x038d, 10}, {0x0158, 10}, {0x03bd, 10}, {0x00c1, 10}, {0x03dd, 10}, {0x00f8, 10},
    {0x00d1, 9}, {0x0091, 9}, {0x0099, 10}, {0x02f8, 10}, {0x0023, 10}, {0x0071, 10}, {0x02d3, 10}, {0x0391, 10},
    {0x0049, 7}, {0x0231, 10}, {0x0107, 10}, {0x0261, 10}, {0x0223, 10}, {0x0018, 8}, {0x0205, 10}, {0x02c1, 10},
    {0x01d7, 10}, {0x00f0, 10}, {0x02c5, 10}, {0x0300, 10}, {0x03d1, 10}, {0x03a8, 10}, {0x021d, 10}, {0x0500, 11},
    {0x0005, 10}, {0x0358, 10}, {0x02f9, 10}, {0x01a8, 10}, {0x02b9, 10}, {0x028d, 10}, {0x002f, 7}, {0x0024, 6},
};

// How the fields of the states are written, in the order of the tables of the engine: a number of bits (negative = signed,
// for the reader the same) or one of the kinds of numbers below
#define FIELD_FLOAT             0
#define FIELD_HUD_FLOAT         (-99)       // position of a hud element
#define FIELD_ANGLE             (-100)

static const int8_t demo_info_entityFields[59] = { // entityStateFields 0059bda0
    32, 0, 0, 0, 0, 0, -100, 0, 0, -100, 8, 10, 8, 24, 10, 8, 8, 8, 8, 10, 10, 8, 8, 8, 0, 8, -100, 8, 0, 0, 32, 24, 0, 8, 4,
    0, 0, 7, 10, 0, 8, 8, 8, 8, 4, 32, 2, 32, 0, 10, 32, 8, 0, 0, 0, 0, 32, 32, 32,
};
static const int8_t demo_info_clientFields[22] = { // clientStateFields 0059c398
    2, 32, 32, 8, 8, 8, 32, 32, 32, 32, 32, 32, 5, 5, 5, 5, 5, 5, 8, 8, 8, 8,
};
// Part of the name (4 bytes each) in the fields of the client state, -1 = another field
static const int8_t demo_info_clientNameParts[22] = {
    -1, 0, 1, -1, -1, -1, 2, 3, 4, 5, 6, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
};
static const int8_t demo_info_playerFields[105] = { // playerStateFields 0059c4a0
    32, 0, 0, 8, -100, 0, 0, 0, -100, -8, 0, 8, 10, 0, -16, 27, 8, 8, 8, 8, 10, 0, 16, 10, 24, 0, 0, 5, -8, -16, 16, -8, 10,
    -16, 8, 8, 8, 8, 7, 32, 1, 32, 16, 16, -8, 7, 8, 16, 8, 32, 16, 0, 0, 0, 0, 0, 16, 16, 8, 4, 16, 0, 32, 0, 0, 16, 32,
    -100, 32, 32, 8, 16, 8, 0, 0, 0, 4, 0, 8, 0, 8, 8, 32, 0, 32, -16, 0, 0, 0, 0, 32, 0, 7, -16, 32, 32, 4, 16, 0, 16, 0,
    0, 0, 32, 32,
};
static const int8_t demo_info_objectiveFields[6] = { 0, 0, 0, 12, 10, 4 }; // 0059c990
static const int8_t demo_info_hudElemFields[32] = { // 0059c9d8
    -99, 4, 32, -99, 6, 0, 8, 10, 10, 32, 32, 16, 0, 32, -99, 4, 0, 8, 4, 32, 16, 10, 8, 10, 32, 16, -99, -99, 6, 4, 32, 1,
};


// ======================================================================================================
// Message
// ======================================================================================================

// An unpacked message being read (msg_t of the engine)
struct demoMsg_t {
    std::vector<uint8_t> data;
    size_t pos = 0;             // the next whole byte
    uint8_t bitByte = 0;        // the byte the single bits are read from
    int bitsLeft = 0;           // of bitByte
    bool overflowed = false;    // read behind the end, every read gives 0
};

static uint32_t demo_info_getUint32(const uint8_t* p)
{
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

/** Reads a number of 1 - 4 whole bytes. */
static uint32_t demo_info_readBytes(demoMsg_t& msg, size_t count)
{
    if (msg.overflowed || msg.data.size() - msg.pos < count) {
        msg.overflowed = true;
        return 0;
    }
    uint32_t value = 0;
    memcpy(&value, &msg.data[msg.pos], count);
    msg.pos += count;
    return value;
}

// 00443f40    int32_t MSG_ReadBits(struct msg* msg @ edx, int32_t bits)
static uint32_t demo_info_readBits(demoMsg_t& msg, int bits)
{
    uint32_t value = 0;
    for (int i = 0; i < bits; i++) {
        if (msg.bitsLeft == 0) {
            msg.bitByte = (uint8_t)demo_info_readBytes(msg, 1);
            msg.bitsLeft = 8;
        }
        value |= (uint32_t)(msg.bitByte & 1) << i;
        msg.bitByte >>= 1;
        msg.bitsLeft--;
    }
    return msg.overflowed ? 0 : value;
}

/** Reads a text with its terminating zero into text (NULL = read over it). */
static void demo_info_readString(demoMsg_t& msg, std::string* text)
{
    const uint8_t* start = msg.data.data() + msg.pos;
    const uint8_t* end = msg.overflowed ? NULL : (const uint8_t*)memchr(start, 0, msg.data.size() - msg.pos);
    if (!end) {
        msg.overflowed = true;
        return;
    }
    if (text)
        text->assign((const char*)start, end - start);
    msg.pos += end - start + 1;
}

/** Unpacks the message (with the acknowledge number in front of it). Returns false if it is damaged. */
static bool demo_info_unpackMessage(const uint8_t* from, size_t size, demoMsg_t* msg)
{
    // The byte of the next HUFFMAN_MAX_BITS bits: the number of the bits in the high byte, 0 = no such code (the engine
    // does not write the one code that is not used)
    static const std::vector<uint16_t> table = [] {
        std::vector<uint16_t> codes(1 << HUFFMAN_MAX_BITS, 0);
        for (int i = 0; i < 256; i++) {
            const huffmanCode_t& code = demo_info_huffmanCodes[i];
            for (size_t next = code.code; next < codes.size(); next += (size_t)1 << code.bits)
                codes[next] = (uint16_t)(code.bits << 8 | i);
        }
        return codes;
    }();

    *msg = demoMsg_t();
    if (size < 4 || size > DEMO_MAX_MSGLEN)
        return false;
    from += 4;
    size -= 4;
    msg->data.reserve(size * 2);

    uint32_t bits = 0;
    int count = 0;
    size_t pos = 0;
    while (pos < size || count > 0) {
        while (count < HUFFMAN_MAX_BITS && pos < size) {
            bits |= (uint32_t)from[pos++] << count;
            count += 8;
        }
        uint16_t entry = table[bits & ((1 << HUFFMAN_MAX_BITS) - 1)];
        int length = entry >> 8;
        // The rest of the last byte can look like the start of a code
        if (length == 0 || length > count)
            return pos >= size && count < 8;
        if (msg->data.size() >= DEMO_MAX_MSGLEN)
            return false;
        msg->data.push_back((uint8_t)entry);
        bits >>= length;
        count -= length;
    }
    return true;
}


// ======================================================================================================
// States
// ======================================================================================================

/** Reads the value of a changed field that is written as a number of bits: the bits that do not fill a byte, then the bytes. */
static uint32_t demo_info_readNumber(demoMsg_t& msg, int bits)
{
    bits = abs(bits);
    uint32_t value = demo_info_readBits(msg, bits & 7);
    for (int i = bits & 7; i < bits; i += 8)
        value |= demo_info_readBytes(msg, 1) << i;
    return value;
}

/** Reads over a float: whole or a small number without a fraction. */
static void demo_info_skipFloat(demoMsg_t& msg, int smallBits)
{
    if (demo_info_readBits(msg, 1)) {
        demo_info_readBytes(msg, 4);
    } else {
        demo_info_readBits(msg, smallBits);
        demo_info_readBytes(msg, 1);
    }
}

// 00445700    char* MSG_ReadDeltaField(struct msg* msg @ edx, void* from, void* to, struct netField* field, int32_t print)
// Returns the value of a number, 0 for the other kinds of fields.
static uint32_t demo_info_readDeltaField(demoMsg_t& msg, int field)
{
    if (!demo_info_readBits(msg, 1)) // not changed
        return 0;
    if (!demo_info_readBits(msg, 1)) // zero
        return 0;
    switch (field) {
        case FIELD_FLOAT:       demo_info_skipFloat(msg, 5); return 0;
        case FIELD_HUD_FLOAT:   demo_info_skipFloat(msg, 2); return 0;
        case FIELD_ANGLE:       demo_info_readBytes(msg, 2); return 0;
        default:                return demo_info_readNumber(msg, field);
    }
}

// 00445a40    int32_t MSG_ReadDeltaStruct(void* to @ eax, void* from, int32_t number, int32_t numFields, struct netField* fields, struct msg* msg @ ebx)
// The values of the number fields are written into values (NULL = not needed). Returns false if the entity is removed.
static bool demo_info_readDeltaStruct(demoMsg_t& msg, const int8_t* fields, size_t fieldCount, uint32_t* values)
{
    if (demo_info_readBits(msg, 1))
        return false;
    if (!demo_info_readBits(msg, 1)) // nothing changed
        return true;
    size_t count = demo_info_readBytes(msg, 1);
    if (count > fieldCount) {
        msg.overflowed = true;
        return true;
    }
    for (size_t i = 0; i < count && !msg.overflowed; i++) {
        uint32_t value = demo_info_readDeltaField(msg, fields[i]);
        if (values)
            values[i] = value;
    }
    return true;
}

/** Reads over the hud elements of a player state (00445db0). */
static void demo_info_skipHudElems(demoMsg_t& msg)
{
    uint32_t count = demo_info_readBits(msg, 5);
    for (uint32_t i = 0; i < count && !msg.overflowed; i++) {
        uint32_t fieldCount = demo_info_readBits(msg, 5) + 1;
        for (uint32_t j = 0; j < fieldCount && !msg.overflowed; j++)
            demo_info_readDeltaField(msg, demo_info_hudElemFields[j]);
    }
}

/** Reads over 16 ammo counts: a mask and the counts that are not zero. */
static void demo_info_skipAmmo(demoMsg_t& msg)
{
    if (!demo_info_readBits(msg, 1))
        return;
    uint32_t mask = demo_info_readBytes(msg, 2);
    for (int i = 0; i < 16; i++) {
        if (mask & 1 << i)
            demo_info_readBytes(msg, 2);
    }
}

// 00446ca0    int32_t MSG_ReadDeltaPlayerstate(struct msg* msg, struct playerState_s* from, struct playerState_s* to)
static void demo_info_skipPlayerState(demoMsg_t& msg)
{
    size_t count = demo_info_readBytes(msg, 1);
    if (count > sizeof(demo_info_playerFields))
        msg.overflowed = true;
    for (size_t i = 0; i < count && !msg.overflowed; i++) {
        if (!demo_info_readBits(msg, 1)) // not changed
            continue;
        // Unlike in the other states, there is no bit for zero
        int field = demo_info_playerFields[i];
        if (field == FIELD_FLOAT) {
            demo_info_skipFloat(msg, 5);
        } else if (field == FIELD_ANGLE) {
            if (demo_info_readBits(msg, 1))
                demo_info_readBytes(msg, 2);
        } else {
            demo_info_readNumber(msg, field);
        }
    }

    // Stats
    if (demo_info_readBits(msg, 1)) {
        uint32_t mask = demo_info_readBits(msg, 6);
        if (mask & 0x01) demo_info_readBytes(msg, 2);
        if (mask & 0x02) demo_info_readBytes(msg, 2);
        if (mask & 0x04) demo_info_readBytes(msg, 2);
        if (mask & 0x08) demo_info_readBits(msg, 6);
        if (mask & 0x10) demo_info_readBytes(msg, 2);
        if (mask & 0x20) demo_info_readBytes(msg, 1);
    }

    // Ammo and ammo in the clips
    if (demo_info_readBits(msg, 1)) {
        for (int i = 0; i < 4; i++)
            demo_info_skipAmmo(msg);
    }
    for (int i = 0; i < 4; i++)
        demo_info_skipAmmo(msg);

    // Objectives
    if (demo_info_readBits(msg, 1)) {
        for (int i = 0; i < 16 && !msg.overflowed; i++) {
            demo_info_readBits(msg, 3);
            if (demo_info_readBits(msg, 1)) {
                for (int8_t field : demo_info_objectiveFields)
                    demo_info_readDeltaField(msg, field);
            }
        }
    }

    // Hud elements, two lists
    if (demo_info_readBits(msg, 1)) {
        demo_info_skipHudElems(msg);
        demo_info_skipHudElems(msg);
    }
}


// ======================================================================================================
// Commands of the messages
// ======================================================================================================

// What the messages at the start of the demo say
struct demoStart_t {
    std::string serverInfo;
    std::string systemInfo;
    int clientNum = -1;         // who recorded the demo
    std::string playerName;
    int players = 0;
};

/** Value of the key in an info string "\key\value\key\value", empty if the key is not there. */
static std::string demo_info_getValue(const std::string& info, const char* key)
{
    size_t keyLength = strlen(key);
    size_t pos = !info.empty() && info[0] == '\\' ? 1 : 0;
    while (pos < info.size()) {
        size_t valuePos = info.find('\\', pos);
        if (valuePos == std::string::npos)
            break;
        valuePos++;
        size_t end = info.find('\\', valuePos);
        if (end == std::string::npos)
            end = info.size();
        if (valuePos - 1 - pos == keyLength && _strnicmp(&info[pos], key, keyLength) == 0)
            return info.substr(valuePos, end - valuePos);
        pos = end + 1;
    }
    return "";
}

/** A text of the demo for the screen: not longer than maxLength, on one line. */
static std::string demo_info_cleanText(std::string text, size_t maxLength)
{
    if (text.size() > maxLength)
        text.resize(maxLength);
    for (char& c : text) {
        if ((uint8_t)c < ' ')
            c = ' ';
    }
    return text;
}

// 00413bd0    void CL_ParseGamestate(struct msg* msg @ eax)
static bool demo_info_readGamestate(demoMsg_t& msg, demoStart_t* start)
{
    demo_info_readBytes(msg, 4); // sequence of the server commands
    while (!msg.overflowed) {
        switch (demo_info_readBytes(msg, 1)) {
            case SVC_CONFIGSTRING: {
                uint32_t index = demo_info_readBytes(msg, 2);
                if (index >= CONFIGSTRING_COUNT)
                    return false;
                std::string* text = !start ? NULL :
                    index == CONFIGSTRING_SERVERINFO ? &start->serverInfo :
                    index == CONFIGSTRING_SYSTEMINFO ? &start->systemInfo : NULL;
                demo_info_readString(msg, text);
                break;
            }
            case SVC_BASELINE:
                demo_info_readBits(msg, ENTITY_NUM_BITS);
                demo_info_readDeltaStruct(msg, demo_info_entityFields, sizeof(demo_info_entityFields), NULL);
                break;
            case SVC_EOF: {
                int clientNum = (int)demo_info_readBytes(msg, 4);
                demo_info_readBytes(msg, 4); // checksum feed
                if (start)
                    start->clientNum = clientNum;
                return !msg.overflowed;
            }
            default:
                return false;
        }
    }
    return false;
}

/** Reads the clients of a whole snapshot (the header is read): counts them and takes the name of the one who records. */
static bool demo_info_readSnapshotClients(demoMsg_t& msg, demoStart_t* start)
{
    demo_info_skipPlayerState(msg);

    // 00412fb0    int32_t CL_ParsePacketEntities(struct msg* msg, struct clSnapshot_t* from, struct clSnapshot_t* to)
    while (!msg.overflowed && demo_info_readBits(msg, ENTITY_NUM_BITS) != ENTITY_NUM_NONE)
        demo_info_readDeltaStruct(msg, demo_info_entityFields, sizeof(demo_info_entityFields), NULL);

    // 00413310    int32_t CL_ParsePacketClients(struct msg* msg, struct clSnapshot_t* from, struct clSnapshot_t* to)
    while (!msg.overflowed && demo_info_readBits(msg, 1)) {
        int number = (int)demo_info_readBits(msg, CLIENT_NUM_BITS);
        uint32_t values[sizeof(demo_info_clientFields)] = {};
        if (!demo_info_readDeltaStruct(msg, demo_info_clientFields, sizeof(demo_info_clientFields), values) || msg.overflowed)
            continue;

        start->players++;
        if (number == start->clientNum) {
            char name[8 * 4 + 1] = {};
            for (size_t i = 0; i < sizeof(demo_info_clientNameParts); i++) {
                if (demo_info_clientNameParts[i] >= 0)
                    memcpy(name + demo_info_clientNameParts[i] * 4, &values[i], 4);
            }
            start->playerName = name;
        }
    }
    return !msg.overflowed;
}

/**
 * Reads the commands of the message up to the snapshot. Returns true if there is one, with its server time. start is
 * filled from the gamestate and from a whole snapshot (NULL = only the time is needed).
 */
static bool demo_info_readMessage(demoMsg_t& msg, demoStart_t* start, int* serverTime)
{
    while (!msg.overflowed) {
        switch (demo_info_readBytes(msg, 1)) {
            case SVC_NOP:
                break;
            case SVC_GAMESTATE:
                if (!demo_info_readGamestate(msg, start))
                    return false;
                break;
            case SVC_SERVERCOMMAND:
                demo_info_readBytes(msg, 4);
                demo_info_readString(msg, NULL);
                break;
            case SVC_SNAPSHOT: {
                *serverTime = (int)demo_info_readBytes(msg, 4);
                uint32_t deltaNum = demo_info_readBytes(msg, 1);
                demo_info_readBytes(msg, 1); // flags
                if (msg.overflowed)
                    return false;
                if (start && deltaNum == 0) {
                    demoStart_t clients = *start;
                    if (demo_info_readSnapshotClients(msg, &clients)) {
                        start->playerName = clients.playerName;
                        start->players = clients.players;
                    }
                }
                return true;
            }
            default:    // the end of the message, a download or a damaged message
                return false;
        }
    }
    return false;
}


// ======================================================================================================
// File
// ======================================================================================================

/** Reads up to size bytes from the place in the file, returns how many were read. */
static size_t demo_info_readFile(HANDLE file, int64_t offset, uint8_t* buffer, size_t size)
{
    LARGE_INTEGER position;
    position.QuadPart = offset;
    DWORD read = 0;
    if (!SetFilePointerEx(file, position, NULL, FILE_BEGIN) || !ReadFile(file, buffer, (DWORD)size, &read, NULL))
        return 0;
    return read;
}

/** Reads the size of the message at the offset, 0 if there is no whole message. sequence = its number. */
static size_t demo_info_readHeader(HANDLE file, int64_t offset, int64_t fileSize, int* sequence)
{
    uint8_t header[DEMO_HEADER_SIZE];
    if (fileSize - offset < DEMO_HEADER_SIZE || demo_info_readFile(file, offset, header, sizeof(header)) != sizeof(header))
        return 0;
    *sequence = (int)demo_info_getUint32(header);
    uint32_t size = demo_info_getUint32(header + 4);
    if (size < 4 || size > DEMO_MAX_MSGLEN || size > (uint64_t)(fileSize - offset - DEMO_HEADER_SIZE))
        return 0;
    return size;
}

/**
 * True if messages start at pos of the end of the file: a chain of headers with rising sequence numbers up to the end. The message written by
 * CoD2x (demo_writeCommands) has the same number as the next one.
 * offsets = the places of the whole messages. steps = how many more headers can be read, against files made to be slow.
 */
static bool demo_info_isMessageChain(const std::vector<uint8_t>& data, size_t pos, int sequence, std::vector<size_t>* offsets, int* steps)
{
    offsets->clear();
    while (data.size() - pos >= DEMO_HEADER_SIZE) {
        if (--*steps < 0)
            return false;
        int next = (int)demo_info_getUint32(&data[pos]);
        uint32_t size = demo_info_getUint32(&data[pos + 4]);
        size_t left = data.size() - pos - DEMO_HEADER_SIZE;
        if (next == -1 && size == 0xffffffff)
            return left == 0 && !offsets->empty();
        if (size < 4 || size > DEMO_MAX_MSGLEN || next < sequence)
            return false;
        // Not stopped right: the last message is not whole. A longer chain is needed, it did not lead to a known end
        if (size > left)
            break;
        // Some messages are lost on the way to the client, not many
        if (!offsets->empty() && next - sequence > 10000)
            return false;
        offsets->push_back(pos);
        sequence = next;
        pos += DEMO_HEADER_SIZE + size;
    }
    return offsets->size() >= 4;
}

/** Server time of the last snapshot in the demo. firstSequence = number of the first message. */
static bool demo_info_readLastTime(HANDLE file, int64_t fileSize, int firstSequence, int* serverTime)
{
    // A message has mostly less than 1 KB, a snapshot of a full server a few KB
    static const size_t tailSizes[] = { 64 * 1024, 1024 * 1024 };
    for (size_t tailSize : tailSizes) {
        std::vector<uint8_t> data((size_t)(fileSize < (int64_t)tailSize ? fileSize : (int64_t)tailSize));
        if (demo_info_readFile(file, fileSize - (int64_t)data.size(), data.data(), data.size()) != data.size())
            return false;

        std::vector<size_t> offsets;
        int steps = 10 * 1000 * 1000;
        int chains = 0; // the first one can be a place that only looks like a header
        for (size_t pos = 0; pos + DEMO_HEADER_SIZE < data.size() && chains < 3 && steps > 0; pos++) {
            if (!demo_info_isMessageChain(data, pos, firstSequence, &offsets, &steps))
                continue;
            chains++;
            for (size_t i = offsets.size(), tries = 0; i-- > 0 && tries < 100; tries++) {
                demoMsg_t msg;
                const uint8_t* message = &data[offsets[i]];
                if (demo_info_unpackMessage(message + DEMO_HEADER_SIZE, demo_info_getUint32(message + 4), &msg) &&
                    demo_info_readMessage(msg, NULL, serverTime))
                    return true;
            }
        }
        if (data.size() < tailSize)
            break; // it was the whole file
    }
    return false;
}

/** Reads the information from the opened file. */
static bool demo_info_readOpened(HANDLE file, demoInfo_t* info)
{
    LARGE_INTEGER fileSize;
    if (!GetFileSizeEx(file, &fileSize))
        return false;

    // The gamestate and the messages up to the first snapshot
    demoStart_t start;
    int firstSequence = 0;
    int firstTime = 0;
    bool hasTime = false;
    int64_t offset = 0;
    std::vector<uint8_t> packed;
    for (int i = 0; i < DEMO_START_MESSAGES && !hasTime; i++) {
        int sequence;
        size_t size = demo_info_readHeader(file, offset, fileSize.QuadPart, &sequence);
        if (size == 0)
            break;
        packed.resize(size);
        if (demo_info_readFile(file, offset + DEMO_HEADER_SIZE, packed.data(), size) != size)
            break;
        offset += DEMO_HEADER_SIZE + size;

        demoMsg_t msg;
        if (demo_info_unpackMessage(packed.data(), size, &msg))
            hasTime = demo_info_readMessage(msg, &start, &firstTime);
        if (i == 0) {
            firstSequence = sequence;
            if (start.clientNum < 0 || start.serverInfo.empty())
                return false; // no gamestate
        }
    }
    if (start.clientNum < 0 || start.serverInfo.empty())
        return false;

    info->map = demo_info_cleanText(demo_info_getValue(start.serverInfo, "mapname"), 63);
    info->gameType = demo_info_cleanText(demo_info_getValue(start.serverInfo, "g_gametype"), 31);
    info->hostName = demo_info_cleanText(demo_info_getValue(start.serverInfo, "sv_hostname"), 255);
    info->maxClients = atoi(demo_info_getValue(start.serverInfo, "sv_maxclients").c_str());
    info->fsGame = demo_info_cleanText(demo_info_getValue(start.systemInfo, "fs_game"), 63);
    info->iwdNames = demo_info_cleanText(demo_info_getValue(start.systemInfo, "sv_iwdNames"), 1023);
    info->playerName = demo_info_cleanText(start.playerName, 31);
    info->players = start.players;

    int lastTime;
    if (hasTime && demo_info_readLastTime(file, fileSize.QuadPart, firstSequence, &lastTime) && lastTime >= firstTime)
        info->durationMs = (int)((uint32_t)lastTime - (uint32_t)firstTime);
    if (info->durationMs < 0 || info->durationMs > 24 * 60 * 60 * 1000)
        info->durationMs = -1;
    info->valid = true;
    return true;
}

bool demo_info_read(const wchar_t* path, demoInfo_t* info)
{
    *info = demoInfo_t();

    // The demo can be recorded, played, renamed or deleted at the same time
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    bool valid = demo_info_readOpened(file, info);
    CloseHandle(file);
    return valid;
}
