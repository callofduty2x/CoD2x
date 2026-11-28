#ifndef MARKDOWN_H
#define MARKDOWN_H

#include <string>
#include <vector>

#include "drawing.h"
#include "picture.h"

// Style of a word (bit flags)
enum markdownFlags_e {
    MARKDOWN_BOLD      = 1 << 0,    // **text**
    MARKDOWN_UNDERLINE = 1 << 1,    // __text__
    MARKDOWN_STRIKE    = 1 << 2,    // ~~text~~
    MARKDOWN_ITALIC    = 1 << 3,    // *text*    (no italic font, drawn in the emphasis color)
    MARKDOWN_CODE      = 1 << 4,    // `text`    (console font)
    MARKDOWN_LINK      = 1 << 5,    // [text](url)  (link color + underline, clickable)
};

struct markdownWord_t {
    std::string text;
    std::string link;           // url of the link the word is part of (MARKDOWN_LINK)
    int flags = 0;              // markdownFlags_e
    bool spaceBefore = false;   // there is a space between this word and the previous one
    bool breakBefore = false;   // the word starts a new line (hard line break)
};

enum markdownBlockType_e {
    MARKDOWN_BLOCK_PARAGRAPH,
    MARKDOWN_BLOCK_HEADING,     // level = 1 .. 6
    MARKDOWN_BLOCK_LIST_ITEM,   // level = 0 for a bullet, else the number of an ordered item
    MARKDOWN_BLOCK_QUOTE,
    MARKDOWN_BLOCK_CODE,        // one line of a fenced code block, words[0] is the whole line
    MARKDOWN_BLOCK_RULE,
    MARKDOWN_BLOCK_IMAGE,       // url, imageWidth, imageHeight; words = alternative text
    MARKDOWN_BLOCK_SPACE,       // empty line
};

struct markdownBlock_t {
    markdownBlockType_e type = MARKDOWN_BLOCK_PARAGRAPH;
    int level = 0;
    int indent = 0;             // indentation level (2 leading spaces or 1 tab = 1 level)
    std::vector<markdownWord_t> words;
    std::string url;
    std::string link;           // url opened by a click on the picture: [![alt](picture)](link)
    int imageWidth = 0;        // size from "![alt](url =WxH)" in units of the 640x480 screen, 0 = not set
    int imageHeight = 0;
    int imageSide = 0;          // "![alt](url =WxH left)": 1 = at the left, 2 = at the right, the next blocks are next to it

    // Height the block was drawn with the last time (markdown_draw): a block outside of the drawn rectangle is
    // skipped by it, without measuring its text again. For the width and the text scale of that draw, -1 = not known.
    mutable float layoutWidth = -1.0f;
    mutable float layoutScale = 0.0f;
    mutable float layoutHeight = 0.0f;
};

struct markdownDoc_t {
    std::vector<markdownBlock_t> blocks;
};

// Returns the picture of the url, or NULL when it is not loaded (yet)
typedef picture_t* (*markdown_getImage_t)(const std::string& url);

// Drawn link
struct markdownLinkRect_t {
    screenRect_t rect;
    const std::string* url;     // points into the drawn document
};

// Mouse of a drawn document: the cursor goes in (the link under it is highlighted), the rectangles of
// the drawn links come out (to find the link that was clicked)
struct markdownInput_t {
    bool hasCursor = false;     // false = no link is highlighted (the menu of the document does not get the mouse)
    float cursorX = 0.0f;       // real screen pixels
    float cursorY = 0.0f;
    float focusColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f }; // color of the link under the cursor
    std::vector<markdownLinkRect_t> links;
    int hovered = -1;           // index of the link under the cursor in links, -1 = none
};

void markdown_parse(const char* text, markdownDoc_t* doc);
float markdown_draw(const markdownDoc_t* doc, float x, float y, float w, float h, float scroll, int horzAlign, int vertAlign,
    float scale, const float* color, int textStyle, markdown_getImage_t getImage, markdownInput_t* input, float offsetX = 0.0f);
int markdown_linkAt(const markdownInput_t* input, float x, float y);
float markdown_lineHeight(float scale);

// Helpers to write markdown from values
std::string markdown_oneLine(const std::string& text);
std::string markdown_url(const std::string& url);

#endif
