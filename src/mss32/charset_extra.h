#ifndef CHARSET_EXTRA_H
#define CHARSET_EXTRA_H

#include <stdint.h>

// Characters above U+07FF (3 and 4 byte UTF-8) the unified fonts draw (charset.cpp). The font letter is
// 16 bit: a 2 byte UTF-8 character is the letter of its bytes (0xC280 - 0xDFBF), these get the free letters
// CHARSET_EXTRA_LETTER + their index. Other characters above U+07FF are drawn as their letter without the accent
// (ὶ -> ι), their cp1252 punctuation or '?'.
//
// The font tool (CoD2x-language-tools/fonts/unicode_fonts.py) reads this file - one entry per line, sorted by the
// code point (binary search), the index is the letter: append new characters at their place and rebuild the fonts.
//   CHARSET_EXTRA_EMPTY   nothing is drawn (joiners, variation selectors, skin tones of the emoji before them)
//   CHARSET_EXTRA_SYMBOL  Arial, else Segoe UI Symbol; white like the letters (drawn in the color of the text)
//   CHARSET_EXTRA_EMOJI   Segoe UI Emoji, in color
// The name is the shortcode typed in the chat (":fire:" is sent as the emoji), NULL = none.

#define CHARSET_EXTRA_LETTER 0xE000

enum charset_extraKind_e {
    CHARSET_EXTRA_EMPTY,
    CHARSET_EXTRA_SYMBOL,
    CHARSET_EXTRA_EMOJI,
};

struct charset_extra_t {
    uint32_t codePoint;
    enum charset_extraKind_e kind;
    const char* name;
};

static const struct charset_extra_t charset_extra[] = {
    { 0x200D,  CHARSET_EXTRA_EMPTY,  NULL },                // zero width joiner
    { 0x20B4,  CHARSET_EXTRA_SYMBOL, NULL },                // ₴
    { 0x20BD,  CHARSET_EXTRA_SYMBOL, NULL },                // ₽
    { 0x2116,  CHARSET_EXTRA_SYMBOL, NULL },                // №
    { 0x2190,  CHARSET_EXTRA_SYMBOL, NULL },                // ←
    { 0x2191,  CHARSET_EXTRA_SYMBOL, NULL },                // ↑
    { 0x2192,  CHARSET_EXTRA_SYMBOL, NULL },                // →
    { 0x2193,  CHARSET_EXTRA_SYMBOL, NULL },                // ↓
    { 0x221E,  CHARSET_EXTRA_SYMBOL, NULL },                // ∞
    { 0x2248,  CHARSET_EXTRA_SYMBOL, NULL },                // ≈
    { 0x2260,  CHARSET_EXTRA_SYMBOL, NULL },                // ≠
    { 0x2264,  CHARSET_EXTRA_SYMBOL, NULL },                // ≤
    { 0x2265,  CHARSET_EXTRA_SYMBOL, NULL },                // ≥
    { 0x2600,  CHARSET_EXTRA_EMOJI,  "sunny" },             // ☀
    { 0x2605,  CHARSET_EXTRA_SYMBOL, "star" },              // ★
    { 0x2606,  CHARSET_EXTRA_SYMBOL, NULL },                // ☆
    { 0x2620,  CHARSET_EXTRA_EMOJI,  "skull_crossbones" },  // ☠
    { 0x2639,  CHARSET_EXTRA_EMOJI,  "frowning" },          // ☹
    { 0x263A,  CHARSET_EXTRA_EMOJI,  "relaxed" },           // ☺
    { 0x2660,  CHARSET_EXTRA_SYMBOL, NULL },                // ♠
    { 0x2663,  CHARSET_EXTRA_SYMBOL, NULL },                // ♣
    { 0x2665,  CHARSET_EXTRA_SYMBOL, NULL },                // ♥
    { 0x2666,  CHARSET_EXTRA_SYMBOL, NULL },                // ♦
    { 0x266A,  CHARSET_EXTRA_SYMBOL, NULL },                // ♪
    { 0x266B,  CHARSET_EXTRA_SYMBOL, NULL },                // ♫
    { 0x2694,  CHARSET_EXTRA_EMOJI,  "crossed_swords" },    // ⚔
    { 0x26A1,  CHARSET_EXTRA_EMOJI,  "zap" },               // ⚡
    { 0x2705,  CHARSET_EXTRA_EMOJI,  "white_check_mark" },  // ✅
    { 0x270C,  CHARSET_EXTRA_EMOJI,  "v" },                 // ✌
    { 0x2713,  CHARSET_EXTRA_SYMBOL, "check" },             // ✓
    { 0x2717,  CHARSET_EXTRA_SYMBOL, NULL },                // ✗
    { 0x2744,  CHARSET_EXTRA_EMOJI,  "snowflake" },         // ❄
    { 0x274C,  CHARSET_EXTRA_EMOJI,  "x" },                 // ❌
    { 0x2764,  CHARSET_EXTRA_EMOJI,  "heart" },             // ❤
    { 0xFE0E,  CHARSET_EXTRA_EMPTY,  NULL },                // variation selector: text style
    { 0xFE0F,  CHARSET_EXTRA_EMPTY,  NULL },                // variation selector: emoji style
    { 0x1F37A, CHARSET_EXTRA_EMOJI,  "beer" },              // 🍺
    { 0x1F37B, CHARSET_EXTRA_EMOJI,  "beers" },             // 🍻
    { 0x1F389, CHARSET_EXTRA_EMOJI,  "tada" },              // 🎉
    { 0x1F3AF, CHARSET_EXTRA_EMOJI,  "dart" },              // 🎯
    { 0x1F3C6, CHARSET_EXTRA_EMOJI,  "trophy" },            // 🏆
    { 0x1F3FB, CHARSET_EXTRA_EMPTY,  NULL },                // skin tones
    { 0x1F3FC, CHARSET_EXTRA_EMPTY,  NULL },
    { 0x1F3FD, CHARSET_EXTRA_EMPTY,  NULL },
    { 0x1F3FE, CHARSET_EXTRA_EMPTY,  NULL },
    { 0x1F3FF, CHARSET_EXTRA_EMPTY,  NULL },
    { 0x1F440, CHARSET_EXTRA_EMOJI,  "eyes" },              // 👀
    { 0x1F44B, CHARSET_EXTRA_EMOJI,  "wave" },              // 👋
    { 0x1F44C, CHARSET_EXTRA_EMOJI,  "ok_hand" },           // 👌
    { 0x1F44D, CHARSET_EXTRA_EMOJI,  "thumbsup" },          // 👍
    { 0x1F44E, CHARSET_EXTRA_EMOJI,  "thumbsdown" },        // 👎
    { 0x1F44F, CHARSET_EXTRA_EMOJI,  "clap" },              // 👏
    { 0x1F480, CHARSET_EXTRA_EMOJI,  "skull" },             // 💀
    { 0x1F4A3, CHARSET_EXTRA_EMOJI,  "bomb" },              // 💣
    { 0x1F4A4, CHARSET_EXTRA_EMOJI,  "zzz" },               // 💤
    { 0x1F4A5, CHARSET_EXTRA_EMOJI,  "boom" },              // 💥
    { 0x1F4A9, CHARSET_EXTRA_EMOJI,  "poop" },              // 💩
    { 0x1F4AA, CHARSET_EXTRA_EMOJI,  "muscle" },            // 💪
    { 0x1F4AF, CHARSET_EXTRA_EMOJI,  "100" },               // 💯
    { 0x1F525, CHARSET_EXTRA_EMOJI,  "fire" },              // 🔥
    { 0x1F52B, CHARSET_EXTRA_EMOJI,  "gun" },               // 🔫
    { 0x1F600, CHARSET_EXTRA_EMOJI,  "grinning" },          // 😀
    { 0x1F601, CHARSET_EXTRA_EMOJI,  "grin" },              // 😁
    { 0x1F602, CHARSET_EXTRA_EMOJI,  "joy" },               // 😂
    { 0x1F603, CHARSET_EXTRA_EMOJI,  "smiley" },            // 😃
    { 0x1F604, CHARSET_EXTRA_EMOJI,  "smile" },             // 😄
    { 0x1F605, CHARSET_EXTRA_EMOJI,  "sweat_smile" },       // 😅
    { 0x1F606, CHARSET_EXTRA_EMOJI,  "laughing" },          // 😆
    { 0x1F609, CHARSET_EXTRA_EMOJI,  "wink" },              // 😉
    { 0x1F60A, CHARSET_EXTRA_EMOJI,  "blush" },             // 😊
    { 0x1F60B, CHARSET_EXTRA_EMOJI,  "yum" },               // 😋
    { 0x1F60D, CHARSET_EXTRA_EMOJI,  "heart_eyes" },        // 😍
    { 0x1F60E, CHARSET_EXTRA_EMOJI,  "sunglasses" },        // 😎
    { 0x1F610, CHARSET_EXTRA_EMOJI,  "neutral_face" },      // 😐
    { 0x1F612, CHARSET_EXTRA_EMOJI,  "unamused" },          // 😒
    { 0x1F614, CHARSET_EXTRA_EMOJI,  "pensive" },           // 😔
    { 0x1F618, CHARSET_EXTRA_EMOJI,  "kissing_heart" },     // 😘
    { 0x1F61B, CHARSET_EXTRA_EMOJI,  "tongue" },            // 😛
    { 0x1F61C, CHARSET_EXTRA_EMOJI,  "tongue_wink" },       // 😜
    { 0x1F620, CHARSET_EXTRA_EMOJI,  "angry" },             // 😠
    { 0x1F621, CHARSET_EXTRA_EMOJI,  "rage" },              // 😡
    { 0x1F622, CHARSET_EXTRA_EMOJI,  "cry" },               // 😢
    { 0x1F624, CHARSET_EXTRA_EMOJI,  "triumph" },           // 😤
    { 0x1F62D, CHARSET_EXTRA_EMOJI,  "sob" },               // 😭
    { 0x1F62E, CHARSET_EXTRA_EMOJI,  "open_mouth" },        // 😮
    { 0x1F631, CHARSET_EXTRA_EMOJI,  "scream" },            // 😱
    { 0x1F634, CHARSET_EXTRA_EMOJI,  "sleeping" },          // 😴
    { 0x1F635, CHARSET_EXTRA_EMOJI,  "dizzy_face" },        // 😵
    { 0x1F642, CHARSET_EXTRA_EMOJI,  "slight_smile" },      // 🙂
    { 0x1F643, CHARSET_EXTRA_EMOJI,  "upside_down" },       // 🙃
    { 0x1F644, CHARSET_EXTRA_EMOJI,  "roll_eyes" },         // 🙄
    { 0x1F64F, CHARSET_EXTRA_EMOJI,  "pray" },              // 🙏
    { 0x1F914, CHARSET_EXTRA_EMOJI,  "thinking" },          // 🤔
    { 0x1F91D, CHARSET_EXTRA_EMOJI,  "handshake" },         // 🤝
    { 0x1F921, CHARSET_EXTRA_EMOJI,  "clown" },             // 🤡
    { 0x1F923, CHARSET_EXTRA_EMOJI,  "rofl" },              // 🤣
    { 0x1F92C, CHARSET_EXTRA_EMOJI,  "cursing" },           // 🤬
};

#endif
