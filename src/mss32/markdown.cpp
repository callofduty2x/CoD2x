/*
 * Minimal Markdown for menus - parsed into blocks and drawn with the UI text and picture functions.
 *
 * Blocks (one per line, a blank line ends a paragraph):
 *   # .. ######        heading, bold, the font gets smaller with each level
 *   - text, * text     bullet list item          1. text      ordered list item
 *   > text             quote (bar on the left)
 *   --- *** ___        horizontal line
 *   ```                start / end of a code block (console font, lines are not wrapped)
 *   ![alt](url)        picture; "![alt](url =120x60)" sets the size in units of the 640x480 screen
 *   [![alt](url)](link)  picture that is a link
 *   ![alt](url =72x40 left)   picture at the left (or "right") side with the next blocks next to it, up to the next
 *                      such picture or horizontal line. The size is a box the picture is fitted into, it is needed.
 *   2 leading spaces or 1 tab indent a block by one level (also nested lists)
 *   Lines following a paragraph, list item or quote continue it. 2 spaces or '\' at the end of a line,
 *   or <br>, break the line.
 *
 * Inline:
 *   **bold**   __underline__   ~~strike~~   *emphasis* (color, there is no italic font)   `code`
 *   [text](url) link (colored and underlined)   \* escaped character
 *   The rectangles of the drawn links are returned to the caller, which handles the clicks.
 *   The CoD2x text codes (^1, $5, ...) work too, see text.cpp. They are on up to the end of the block, also in its next
 *   lines; links, emphasis and `code` keep their own color, codes inside them end with them.
 *
 * The text is in UTF-8 and stays UTF-8 for the unified fonts; for the fonts of the asian languages and thai it is converted
 * to their code page, or already is in it (the localized strings, texts of mods), see markdown_toGameText.
 *
 * The pictures are given by the caller (markdown_getImage_t) and drawn with picture_draw, see picture.cpp.
 *
 * A document higher than its rectangle can be scrolled: markdown_draw takes the scroll position and returns the
 * height of the whole document. The drawing is cut by the rectangle (renderer_setClip).
 */

#include "markdown.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "shared.h"
#include "../shared/cod2_math.h"
#include "charset.h"
#include "drawing.h"
#include "language.h"
#include "renderer.h"
#include "text.h"


#define MARKDOWN_MAX_BLOCKS         512
#define MARKDOWN_MAX_INDENT         8
#define MARKDOWN_MAX_WORD           1024    // drawn bytes of a word, a much longer one would be measured too many times
#define MARKDOWN_LINE_HEIGHT       1.25f   // line height in text heights

static const float markdown_headingScales[6] = { 2.0f, 1.6f, 1.3f, 1.15f, 1.0f, 1.0f };
static const float markdown_linkColor[3]     = { 0.45f, 0.70f, 1.00f };
static const float markdown_emphasisColor[3] = { 1.00f, 0.88f, 0.55f };
static const float markdown_codeColor[3]     = { 0.80f, 0.90f, 0.80f };



// ======================================================================================================
// Parser
// ======================================================================================================

// The text as the game draws it. With the unified fonts (charset_isUtf8) it stays UTF-8 - they have the letters of every
// language, the drawing replaces the ones they do not have. The fonts of the asian languages and thai have only their
// code page: UTF-8 is converted to it, characters it does not have are replaced ('?', or a similar character).
static std::string markdown_toGameText(const char* text)
{
    std::string out;
    const unsigned char* p = (const unsigned char*)text;

    if (charset_isUtf8()) {
        if (p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf)
            p += 3; // byte order mark
        for (; *p; p++) {
            if (*p != '\r')
                out += (char)*p;
        }
        return out;
    }

    // A text with bytes that are not UTF-8 already is in the code page. All of it: some of its characters look like UTF-8.
    bool utf8 = shared_isUtf8(text);
    while (*p) {
        uint32_t code;
        int length = (utf8 && *p >= 0x80) ? shared_readUtf8(p, &code) : 0;
        if (!length) {
            if (*p != '\r')
                out += (char)*p;
            p++;
            continue;
        }
        p += length;

        if (code == 0xfeff)
            continue; // byte order mark
        if (code == 0xa0) {
            out += ' '; // no-break space, the fonts do not have it
            continue;
        }
        char bytes[8];
        int count = charset_fromUnicode(code, language_getTextCodePage(), bytes, sizeof(bytes));
        if (count > 0)
            out.append(bytes, count);
    }
    return out;
}

// Position of the "](" that ends the text of a link or picture, npos = none. Whole characters are read: the second byte
// of a double-byte character can be ']' or '\'. With escapes a "\]" is text.
static size_t markdown_findTextEnd(const std::string& s, size_t from, bool escapes)
{
    bool escaped = false;
    for (size_t i = from; i < s.size(); i += charset_getCharLength(s.c_str() + i)) {
        if (s[i] == ']' && !escaped && s.compare(i, 2, "](") == 0)
            return i;
        escaped = escapes && s[i] == '\\';
    }
    return std::string::npos;
}

// True if the last character of the line is a backslash, not the second byte of a double-byte character
static bool markdown_endsWithBackslash(const std::string& s)
{
    if (s.empty() || s.back() != '\\')
        return false;
    size_t i = 0;
    while (i < s.size() - 1)
        i += charset_getCharLength(s.c_str() + i);
    return i == s.size() - 1;
}

// Splits the text of a block into words with their style. The words are added to the ones the block
// already has (a line that continues a paragraph).
static void markdown_parseInline(const std::string& s, std::vector<markdownWord_t>* words, bool breakBefore)
{
    int flags = 0;
    std::string word;
    bool space = !words->empty();
    size_t linkEnd = std::string::npos;     // position of the "](" of the link the text is in
    size_t linkResume = 0;                  // position after the ")" of the link
    std::string link;                       // url of the link the text is in

    auto flush = [&]() {
        if (word.empty())
            return;
        markdownWord_t w;
        w.text = word;
        w.flags = flags;
        if (flags & MARKDOWN_LINK)
            w.link = link;
        w.spaceBefore = space;
        w.breakBefore = breakBefore;
        words->push_back(w);
        word.clear();
        space = false;
        breakBefore = false;
    };

    for (size_t i = 0; i < s.size(); ) {
        char c = s[i];
        char next = i + 1 < s.size() ? s[i + 1] : '\0';

        // End of the link text, skip the url
        if (i == linkEnd) {
            flush();
            flags &= ~MARKDOWN_LINK;
            linkEnd = std::string::npos;
            i = linkResume;
            continue;
        }

        // The second byte of a double-byte character can be a '\', '_', '`', ...
        int charLength = charset_getCharLength(s.c_str() + i);
        if (charLength > 1) {
            word.append(s, i, charLength);
            i += charLength;
            continue;
        }

        if (c == ' ') {
            flush();
            space = true;
            i++;
            continue;
        }

        // Inside `code` everything up to the closing ` is text
        if (flags & MARKDOWN_CODE) {
            if (c == '`') {
                flush();
                flags &= ~MARKDOWN_CODE;
            } else {
                word += c;
            }
            i++;
            continue;
        }

        if (c == '\\' && ispunct((unsigned char)next)) {
            word += next;
            i += 2;
            continue;
        }
        if (c == '*' && next == '*') {
            flush();
            flags ^= MARKDOWN_BOLD;
            i += 2;
            continue;
        }
        if (c == '_' && next == '_') {
            flush();
            flags ^= MARKDOWN_UNDERLINE;
            i += 2;
            continue;
        }
        if (c == '~' && next == '~') {
            flush();
            flags ^= MARKDOWN_STRIKE;
            i += 2;
            continue;
        }
        if (c == '*') {
            // "2 * 3" stays text: the opening '*' has to be followed by a character, the closing one has to follow one
            bool opens = !(flags & MARKDOWN_ITALIC) && next && next != ' ';
            bool closes = (flags & MARKDOWN_ITALIC) && i > 0 && s[i - 1] != ' ';
            if (opens || closes) {
                flush();
                flags ^= MARKDOWN_ITALIC;
                i++;
                continue;
            }
        }
        if (c == '`') {
            flush();
            flags |= MARKDOWN_CODE;
            i++;
            continue;
        }
        if (c == '<' && s.compare(i, 4, "<br>") == 0) {
            flush();
            breakBefore = true;
            space = false;
            i += 4;
            continue;
        }

        // [text](url) - the text is shown as a link; ![alt](url) inside a text - only the alt text is shown
        if ((c == '[' || (c == '!' && next == '[')) && linkEnd == std::string::npos) {
            size_t open = (c == '!') ? i + 1 : i;
            // An escaped "\]" is text, the escape would also jump over the end of the link text
            size_t close = markdown_findTextEnd(s, open, true);
            size_t end = (close != std::string::npos) ? s.find(')', close) : std::string::npos;
            if (end != std::string::npos) {
                flush();
                if (c == '[') {
                    flags |= MARKDOWN_LINK;
                    link = s.substr(close + 2, end - close - 2);
                }
                linkEnd = close;
                linkResume = end + 1;
                i = open + 1;
                continue;
            }
        }

        word += c;
        i++;
    }
    flush();
}

// Picture line "![alt](url)" or "![alt](url =WxH)", or a picture that is a link "[![alt](url)](link)".
// Returns false if the line is not a picture.
static bool markdown_parseImage(const std::string& line, markdownBlock_t* block)
{
    std::string s = line;

    // Picture inside a link
    if (s.size() > 8 && s.compare(0, 3, "[![") == 0 && s.back() == ')') {
        size_t close = s.rfind("](");
        if (close == std::string::npos || close < 3 || s[close - 1] != ')')
            return false;
        block->link = s.substr(close + 2, s.size() - close - 3);
        s = s.substr(1, close - 1);
    }

    if (s.size() < 5 || s[0] != '!' || s[1] != '[' || s.back() != ')')
        return false;

    size_t close = markdown_findTextEnd(s, 0, false);
    if (close == std::string::npos)
        return false;

    std::string alt = s.substr(2, close - 2);
    std::string target = s.substr(close + 2, s.size() - close - 3);

    // Size after the url
    size_t size = target.find(" =");
    if (size != std::string::npos) {
        const char* p = target.c_str() + size + 2;
        const char* x = strchr(p, 'x');
        int width = atoi(p);
        int height = x ? atoi(x + 1) : 0;
        if (width > 0 && width <= 640)
            block->imageWidth = width;
        if (height > 0 && height <= 480)
            block->imageHeight = height;

        // Side of a picture the next blocks are next to, it needs the whole size
        if (block->imageWidth > 0 && block->imageHeight > 0)
            block->imageSide = strstr(p, " left") ? 1 : strstr(p, " right") ? 2 : 0;
        target.erase(size);
    }
    while (!target.empty() && target.back() == ' ')
        target.pop_back();
    if (target.empty())
        return false;

    block->type = MARKDOWN_BLOCK_IMAGE;
    block->url = target;
    markdown_parseInline(alt, &block->words, false);
    return true;
}

/**
 * Parses the markdown text (UTF-8) into the blocks of the document.
 */
void markdown_parse(const char* text, markdownDoc_t* doc)
{
    doc->blocks.clear();
    if (!text)
        return;

    std::string source = markdown_toGameText(text);

    bool insideCode = false;    // inside a ``` code block
    bool open = false;          // the last block can be continued by the next line
    bool hardBreak = false;     // the previous line ended with a hard line break

    for (size_t pos = 0; pos <= source.size() && doc->blocks.size() < MARKDOWN_MAX_BLOCKS; ) {
        size_t eol = source.find('\n', pos);
        if (eol == std::string::npos)
            eol = source.size();
        std::string line = source.substr(pos, eol - pos);
        pos = eol + 1;

        // Indentation: 2 spaces or 1 tab is one level
        size_t start = 0;
        int columns = 0;
        while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) {
            columns += (line[start] == '\t') ? 2 : 1;
            start++;
        }
        std::string rest = line.substr(start);

        if (rest.compare(0, 3, "```") == 0) {
            insideCode = !insideCode;
            open = false;
            hardBreak = false;
            continue;
        }

        markdownBlock_t block;

        if (insideCode) {
            markdownWord_t w;
            for (char c : line) {
                if (c == '\t')
                    w.text += "    ";
                else
                    w.text += c;
            }
            block.type = MARKDOWN_BLOCK_CODE;
            block.words.push_back(w);
            doc->blocks.push_back(block);
            continue;
        }

        // Hard line break: 2 spaces or a backslash at the end of the line
        bool lineBreak = false;
        if (rest.size() >= 2 && rest.compare(rest.size() - 2, 2, "  ") == 0)
            lineBreak = true;
        while (!rest.empty() && rest.back() == ' ')
            rest.pop_back();
        if (markdown_endsWithBackslash(rest)) {
            lineBreak = true;
            rest.pop_back();
        }
        bool breakBefore = hardBreak;
        hardBreak = lineBreak;

        if (rest.empty()) {
            if (!doc->blocks.empty() && doc->blocks.back().type != MARKDOWN_BLOCK_SPACE) {
                block.type = MARKDOWN_BLOCK_SPACE;
                doc->blocks.push_back(block);
            }
            open = false;
            hardBreak = false;
            continue;
        }

        block.indent = columns / 2;
        if (block.indent > MARKDOWN_MAX_INDENT)
            block.indent = MARKDOWN_MAX_INDENT;

        // Heading
        size_t hashes = 0;
        while (hashes < rest.size() && rest[hashes] == '#')
            hashes++;
        if (hashes >= 1 && hashes <= 6 && hashes < rest.size() && rest[hashes] == ' ') {
            std::string title = rest.substr(hashes + 1);
            while (!title.empty() && (title.back() == '#' || title.back() == ' '))
                title.pop_back();
            block.type = MARKDOWN_BLOCK_HEADING;
            block.level = (int)hashes;
            markdown_parseInline(title, &block.words, false);
            doc->blocks.push_back(block);
            open = false;
            continue;
        }

        // Horizontal line
        if (rest.size() >= 3 && (rest[0] == '-' || rest[0] == '*' || rest[0] == '_') &&
            rest.find_first_not_of(rest[0]) == std::string::npos) {
            block.type = MARKDOWN_BLOCK_RULE;
            doc->blocks.push_back(block);
            open = false;
            continue;
        }

        // Picture
        if (markdown_parseImage(rest, &block)) {
            doc->blocks.push_back(block);
            open = false;
            continue;
        }

        // Quote
        if (rest[0] == '>') {
            std::string quote = rest.substr(rest.size() > 1 && rest[1] == ' ' ? 2 : 1);
            if (open && doc->blocks.back().type == MARKDOWN_BLOCK_QUOTE) {
                markdown_parseInline(quote, &doc->blocks.back().words, breakBefore);
            } else {
                block.type = MARKDOWN_BLOCK_QUOTE;
                markdown_parseInline(quote, &block.words, false);
                doc->blocks.push_back(block);
            }
            open = true;
            continue;
        }

        // Bullet list item
        if (rest.size() >= 2 && (rest[0] == '-' || rest[0] == '*' || rest[0] == '+') && rest[1] == ' ') {
            block.type = MARKDOWN_BLOCK_LIST_ITEM;
            block.level = 0;
            markdown_parseInline(rest.substr(2), &block.words, false);
            doc->blocks.push_back(block);
            open = true;
            continue;
        }

        // Ordered list item
        size_t digits = 0;
        while (digits < rest.size() && digits < 4 && isdigit((unsigned char)rest[digits]))
            digits++;
        if (digits > 0 && digits + 1 < rest.size() && (rest[digits] == '.' || rest[digits] == ')') && rest[digits + 1] == ' ') {
            int number = atoi(rest.c_str());
            block.type = MARKDOWN_BLOCK_LIST_ITEM;
            block.level = number > 0 ? number : 1;
            markdown_parseInline(rest.substr(digits + 2), &block.words, false);
            doc->blocks.push_back(block);
            open = true;
            continue;
        }

        // Text: continues the last paragraph, list item or quote, or starts a new paragraph
        if (open) {
            markdown_parseInline(rest, &doc->blocks.back().words, breakBefore);
        } else {
            block.type = MARKDOWN_BLOCK_PARAGRAPH;
            markdown_parseInline(rest, &block.words, false);
            doc->blocks.push_back(block);
            open = true;
        }
    }
}



// ======================================================================================================
// Drawing
// ======================================================================================================

// State while a document is drawn. Coordinates are in units of the 640x480 screen.
struct markdownDraw_t {
    float right;
    float top;              // rectangle of the document
    float bottom;
    bool clipped;           // the drawing is cut by the rectangle (else only what fits as a whole is drawn)
    float y;                // top of the next line, moved up by the scroll position
    horizontalAlign_e horzAlign;
    verticalAlign_e vertAlign;
    textStyle_e textStyle;
    float color[4];         // color of the regular text
    float dimColor[4];      // ... with half of the alpha, for the lines
    markdownInput_t* input; // can be NULL
};

/**
 * Index of the drawn link at the position (real screen pixels) in input->links, -1 = none.
 */
int markdown_linkAt(const markdownInput_t* input, float x, float y)
{
    for (size_t i = 0; i < input->links.size(); i++) {
        if (input->links[i].rect.contains(x, y))
            return (int)i;
    }
    return -1;
}

// Remembers the rectangle of a drawn link. Returns true when the cursor is over it.
static bool markdown_addLink(const markdownDraw_t* draw, float x, float y, float w, float h, const std::string* url)
{
    markdownInput_t* input = draw->input;
    if (!input || url->empty())
        return false;

    // Only the part inside the rectangle of the document can be clicked
    if (y < draw->top) {
        h -= draw->top - y;
        y = draw->top;
    }
    if (y + h > draw->bottom)
        h = draw->bottom - y;
    if (h <= 0.0f)
        return false;

    markdownLinkRect_t link;
    link.rect = drawing_screenRect(x, y, w, h, draw->horzAlign, draw->vertAlign);
    link.url = url;
    input->links.push_back(link);

    bool hovered = input->hasCursor && link.rect.contains(input->cursorX, input->cursorY);
    if (hovered)
        input->hovered = (int)input->links.size() - 1;
    return hovered;
}

// True when the line at draw->y of the height is drawn: when a part of it is inside the rectangle of the document
// (the rest is cut), or without clipping when all of it is inside. The layout continues for the lines that are not.
static bool markdown_visible(const markdownDraw_t* draw, float height)
{
    if (draw->clipped) {
        // The characters reach a bit over the line
        float margin = 8.0f;
        return draw->y + height + margin > draw->top && draw->y - margin < draw->bottom;
    }
    return draw->y >= draw->top && draw->y + height <= draw->bottom;
}

static void markdown_drawRect(const markdownDraw_t* draw, float x, float y, float w, float h, const float* color)
{
    if (w <= 0.0f || h <= 0.0f)
        return;

    // A thin line (horizontal line, underline, frame) is put on the real pixels and is at least one of them thick:
    // thinner or between two pixels it covers the center of none and is not drawn at all
    screenRect_t real = drawing_screenRect(x, y, w, h, draw->horzAlign, draw->vertAlign);
    if (real.h > 0.0f && real.h < 1.5f) {
        float pixel = h / real.h; // one real pixel in units of the 640x480 screen
        y += (floorf(real.y + 0.5f) - real.y) * pixel;
        h = pixel;
    }
    if (real.w > 0.0f && real.w < 1.5f) {
        float pixel = w / real.w;
        x += (floorf(real.x + 0.5f) - real.x) * pixel;
        w = pixel;
    }

    UI_DrawHandlePic(x, y, w, h, draw->horzAlign, draw->vertAlign, (float*)color, shaderWhite);
}

// Frame of a picture with a link while the cursor is over it, in the focus color
static void markdown_drawFrame(const markdownDraw_t* draw, float x, float y, float w, float h, float thickness)
{
    float color[4] = { draw->input->focusColor[0], draw->input->focusColor[1], draw->input->focusColor[2], draw->color[3] };
    markdown_drawRect(draw, x, y, w, thickness, color);
    markdown_drawRect(draw, x, y + h - thickness, w, thickness, color);
    markdown_drawRect(draw, x, y, thickness, h, color);
    markdown_drawRect(draw, x + w - thickness, y, thickness, h, color);
}

// Dark background: black with the alpha (of the text alpha)
static void markdown_drawShade(const markdownDraw_t* draw, float x, float y, float w, float h, float alpha)
{
    float color[4] = { 0.0f, 0.0f, 0.0f, alpha * draw->color[3] };
    markdown_drawRect(draw, x, y, w, h, color);
}

// Draws a picture (a dark box while it is not loaded). A picture with a link gets a frame in the focus color while
// the cursor is over it.
static void markdown_drawImage(const markdownDraw_t* draw, picture_t* picture, float x, float y, float w, float h, const std::string* link, float frameThickness)
{
    if (picture)
        picture_draw(picture, x, y, w, h, draw->horzAlign, draw->vertAlign);
    else
        markdown_drawShade(draw, x, y, w, h, 0.25f);

    if (markdown_addLink(draw, x, y, w, h, link))
        markdown_drawFrame(draw, x, y, w, h, frameThickness);
}

// The first length bytes of the text as a text of its own (all of it with length <= 0 or past its end). The game counts
// the characters of a text - a UTF-8 letter has more bytes - so a part of a text is copied, not limited by a count.
static const char* markdown_part(const char* text, int length)
{
    static std::string part;
    if (length <= 0 || strnlen(text, (size_t)length + 1) <= (size_t)length)
        return text;
    part.assign(text, (size_t)length);
    return part.c_str();
}

// Draws the first length bytes of the text (INT_MAX = all)
static void markdown_drawText(const markdownDraw_t* draw, const char* text, int length, fontHandle_t* font, float x, float y, float scale, float* color)
{
    UI_DrawText(markdown_part(text, length), INT_MAX, font, x, y, draw->horzAlign, draw->vertAlign, scale, color, draw->textStyle);
}

// Font of a word, regularFont is the font of the text without a style
static fontHandle_t* markdown_getFont(int flags, fontHandle_t* regularFont)
{
    if (flags & MARKDOWN_CODE)
        return fontConsole;
    if (flags & MARKDOWN_BOLD)
        return fontNormalBold;
    return regularFont;
}

static void markdown_getColor(int flags, const float* base, float* out)
{
    const float* color = base;
    if (flags & MARKDOWN_LINK)
        color = markdown_linkColor;
    else if (flags & MARKDOWN_CODE)
        color = markdown_codeColor;
    else if (flags & MARKDOWN_ITALIC)
        color = markdown_emphasisColor;

    out[0] = color[0];
    out[1] = color[1];
    out[2] = color[2];
    out[3] = base[3];
}

// Width of the text (length = number of bytes, 0 = all). UI_TextWidth returns whole units of the 640x480
// screen - the error of every word and space would add up in a line, so the text is measured 64 times bigger.
static float markdown_textWidth(const char* text, int length, fontHandle_t* font, float scale)
{
    return (float)UI_TextWidth(markdown_part(text, length), 0, font, scale * 64.0f) / 64.0f;
}

// Height of the characters of the regular text
static float markdown_textHeight(float scale)
{
    float height = (float)UI_TextHeight(UI_GetFontHandle(0, scale), scale);
    return height > 1.0f ? height : 1.0f;
}

// Thickness of the lines drawn with a text of the height (underline, horizontal line)
static float markdown_lineThickness(float textHeight)
{
    return textHeight * 0.06f > 0.5f ? textHeight * 0.06f : 0.5f;
}

/**
 * Height of a line of the regular text of the scale, in units of the 640x480 screen.
 */
float markdown_lineHeight(float scale)
{
    return markdown_textHeight(scale) * MARKDOWN_LINE_HEIGHT;
}

// Number of the first bytes of the text (at least one character) that fit into the width. No character is cut.
static int markdown_fitLength(const char* text, int length, fontHandle_t* font, float scale, float maxWidth)
{
    // Mostly all of it
    if (length <= 1 || markdown_textWidth(text, length, font, scale) <= maxWidth)
        return length > 1 ? length : 1;

    // The ends of the characters
    static std::vector<int> ends;
    ends.clear();
    for (int i = 0; i < length; ) {
        int charLength = charset_getCharLength(text + i);
        i = (i + charLength < length) ? i + charLength : length;
        ends.push_back(i);
    }

    size_t low = 0;
    size_t high = ends.size() - 1;
    while (low < high) {
        size_t middle = (low + high + 1) / 2;
        if (markdown_textWidth(text, ends[middle], font, scale) <= maxWidth)
            low = middle;
        else
            high = middle - 1;
    }
    return ends[low];
}

// Moves the text codes that are on (codes) behind the first length bytes of the text
static void markdown_continueCodes(char codes[TEXT_RESTORE_CODES_SIZE], const char* text, int length)
{
    static std::string before;
    before.assign(codes);
    before.append(text, (size_t)length);
    text_getEndCodes(before.c_str(), codes);
}

// Draws the words wrapped into lines between x and the right edge, each line starts at x.
// extraFlags is added to the style of every word.
static void markdown_drawWords(markdownDraw_t* draw, const std::vector<markdownWord_t>& words, float x, float scale, int extraFlags, const float* color)
{
    // Word, or a part of a word that is longer than a line
    struct piece_t {
        const char* text;       // points into the word
        int length;
        const std::string* link;
        int flags;
        bool spaceBefore;
        bool breakBefore;
        float width;
        char codes[TEXT_RESTORE_CODES_SIZE];    // text codes that are on in front of it
    };

    fontHandle_t* regularFont = UI_GetFontHandle(0, scale);
    float maxWidth = draw->right - x;
    float textHeight = markdown_textHeight(scale);
    float lineHeight = textHeight * MARKDOWN_LINE_HEIGHT;
    float lineThickness = markdown_lineThickness(textHeight);
    float spaceWidth = markdown_textWidth(" ", 0, regularFont, scale);
    if (spaceWidth <= 0.0f)
        spaceWidth = textHeight * 0.3f;

    // Measure the words; a word longer than a line is split. The lists are kept between the calls, they are filled
    // for every drawn block in every frame.
    static std::vector<piece_t> pieces;
    static std::string run;
    pieces.clear();

    // Every line and every run of a style is drawn as its own text, so the text codes ("^3") that are on are put in
    // front of it. A link, emphasis and `code` have a color of their own: they start without codes and theirs end with them.
    const int ownColorFlags = MARKDOWN_LINK | MARKDOWN_CODE | MARKDOWN_ITALIC;
    char textCodes[TEXT_RESTORE_CODES_SIZE] = "";
    char ownCodes[TEXT_RESTORE_CODES_SIZE] = "";
    const markdownWord_t* previous = NULL;

    auto measure = [&](const piece_t& piece, fontHandle_t* font) {
        if (!piece.codes[0])
            return markdown_textWidth(piece.text, piece.length, font, scale);
        run.assign(piece.codes);
        run.append(piece.text, piece.length);
        return markdown_textWidth(run.c_str(), 0, font, scale);
    };

    for (const markdownWord_t& word : words) {
        if (word.text.empty())
            continue;

        if (!previous || previous->flags != word.flags || previous->link != word.link)
            ownCodes[0] = '\0';
        previous = &word;
        char* codes = (word.flags & ownColorFlags) ? ownCodes : textCodes;

        piece_t piece;
        piece.text = word.text.c_str();
        piece.length = (int)std::min(word.text.size(), (size_t)MARKDOWN_MAX_WORD);
        piece.link = &word.link;
        piece.flags = word.flags | extraFlags;
        piece.spaceBefore = word.spaceBefore;
        piece.breakBefore = word.breakBefore;

        fontHandle_t* font = markdown_getFont(piece.flags, regularFont);
        memcpy(piece.codes, codes, sizeof(piece.codes));
        piece.width = measure(piece, font);

        while (piece.width > maxWidth && piece.length > 1) {
            int fit = markdown_fitLength(piece.text, piece.length, font, scale, maxWidth);
            if (fit >= piece.length)
                break;

            piece_t head = piece;
            head.length = fit;
            head.width = measure(head, font);
            pieces.push_back(head);
            markdown_continueCodes(codes, head.text, head.length);

            piece.text += fit;
            piece.length -= fit;
            piece.spaceBefore = false;
            piece.breakBefore = false;
            memcpy(piece.codes, codes, sizeof(piece.codes));
            piece.width = measure(piece, font);
        }
        pieces.push_back(piece);
        markdown_continueCodes(codes, piece.text, piece.length);
    }

    for (size_t i = 0; i < pieces.size(); ) {

        // Words of the line
        size_t first = i;
        float lineWidth = 0.0f;
        while (i < pieces.size()) {
            const piece_t& piece = pieces[i];
            float space = (i > first && piece.spaceBefore) ? spaceWidth : 0.0f;
            if (i > first && (piece.breakBefore || lineWidth + space + piece.width > maxWidth))
                break;
            lineWidth += space + piece.width;
            i++;
        }

        if (!markdown_visible(draw, lineHeight)) {
            draw->y += lineHeight;
            continue;
        }

        // Words of the same style (and link) are drawn as one text
        float cx = x;
        float baseline = draw->y + textHeight;
        for (size_t k = first; k < i; ) {
            int flags = pieces[k].flags;
            const std::string* link = pieces[k].link;

            run.assign(pieces[k].codes);
            run.append(pieces[k].text, pieces[k].length);
            size_t last = k;
            while (last + 1 < i && pieces[last + 1].flags == flags && *pieces[last + 1].link == *link) {
                last++;
                if (pieces[last].spaceBefore)
                    run += ' ';
                run.append(pieces[last].text, pieces[last].length);
            }

            if (k > first && pieces[k].spaceBefore)
                cx += spaceWidth;

            float runColor[4];
            markdown_getColor(flags, color, runColor);
            fontHandle_t* font = markdown_getFont(flags, regularFont);
            float runWidth = markdown_textWidth(run.c_str(), 0, font, scale);

            // The link under the cursor has the focus color
            if ((flags & MARKDOWN_LINK) && markdown_addLink(draw, cx, draw->y, runWidth, lineHeight, link)) {
                runColor[0] = draw->input->focusColor[0];
                runColor[1] = draw->input->focusColor[1];
                runColor[2] = draw->input->focusColor[2];
            }

            markdown_drawText(draw, run.c_str(), INT_MAX, font, cx, baseline, scale, runColor);

            if (flags & (MARKDOWN_UNDERLINE | MARKDOWN_LINK))
                markdown_drawRect(draw, cx, baseline + textHeight * 0.08f, runWidth, lineThickness, runColor);
            if (flags & MARKDOWN_STRIKE)
                markdown_drawRect(draw, cx, baseline - textHeight * 0.32f, runWidth, lineThickness, runColor);

            cx += runWidth;
            k = last + 1;
        }

        draw->y += lineHeight;
    }
}

// Draws one line of a code block: console font on a dark bar, cut at the right edge.
static void markdown_drawCodeLine(markdownDraw_t* draw, const std::string& text, float x, float scale)
{
    float textHeight = markdown_textHeight(scale);
    float lineHeight = textHeight * MARKDOWN_LINE_HEIGHT;
    if (!markdown_visible(draw, lineHeight)) {
        draw->y += lineHeight;
        return;
    }

    markdown_drawShade(draw, x, draw->y, draw->right - x, lineHeight, 0.35f);

    float padding = textHeight * 0.3f;
    float maxWidth = draw->right - x - padding * 2.0f;

    if (!text.empty()) {
        int length = markdown_fitLength(text.c_str(), (int)text.size(), fontConsole, scale, maxWidth);
        float color[4];
        markdown_getColor(MARKDOWN_CODE, draw->color, color);
        markdown_drawText(draw, text.c_str(), length, fontConsole, x + padding, draw->y + textHeight, scale, color);
    }

    draw->y += lineHeight;
}

/**
 * Draws the document into the rectangle x, y, w, h of the 640x480 screen (placed by the aligns like a menu item).
 * scale is the size of the regular text (textscale of a menu item), color its color.
 * scroll is the height of the document above the top edge of the rectangle (0 = from the start). What is outside
 * the rectangle is cut. Returns the height of the whole document, in the same units.
 * input (can be NULL) gets the rectangles of the drawn links; they point into the document, which has
 * to stay unchanged while they are used.
 * offsetX moves the document to the side (a text that slides in or out), it is still cut by the rectangle.
 */
float markdown_draw(const markdownDoc_t* doc, float x, float y, float w, float h, float scroll, int horzAlign, int vertAlign,
    float scale, const float* color, int textStyle, markdown_getImage_t getImage, markdownInput_t* input, float offsetX)
{
    static const std::string emptyLine;

    if (scale <= 0.0f)
        scale = 0.25f;
    if (input) {
        input->links.clear();
        input->hovered = -1;
    }

    markdownDraw_t draw;
    draw.right = x + w;
    draw.top = y;
    draw.bottom = y + h;
    draw.y = y - scroll;
    draw.horzAlign = (horizontalAlign_e)horzAlign;
    draw.vertAlign = (verticalAlign_e)vertAlign;
    draw.textStyle = (textStyle_e)textStyle;
    draw.input = input;
    Vector4Copy(color, draw.color);
    Vector4Copy(color, draw.dimColor);
    draw.dimColor[3] *= 0.5f;

    // Clip rectangle in real pixels: exact at the top and bottom, with some room for the shadows of the text on the sides
    float clipX = x, clipY = y, clipW = w, clipH = h;
    CalcScreenPlacement(&clipX, &clipY, &clipW, &clipH, horzAlign, vertAlign);
    int clipTop = (int)floorf(clipY);
    int clipBottom = (int)ceilf(clipY + clipH);
    draw.clipped = renderer_setClip((int)floorf(clipX) - 4, clipTop, (int)ceilf(clipW) + 8, clipBottom - clipTop);

    // The document moved to the side stays cut by the rectangle
    x += offsetX;
    draw.right += offsetX;

    float textHeight = markdown_textHeight(scale);
    float lineHeight = textHeight * MARKDOWN_LINE_HEIGHT;
    float indentWidth = textHeight * 1.2f;

    // Picture at a side: the blocks after it are drawn next to it, in the rest of the width. It ends under the
    // picture, or sooner with the next such picture or a horizontal line (the drawing goes on under the picture then).
    int sideOf = 0;                 // 0 = none, 1 = picture at the left, 2 = at the right
    float sideWidth = 0.0f;         // width taken by the picture and the gap next to it
    float sideBottom = 0.0f;
    const float fullRight = draw.right;

    auto startSide = [&](const markdownBlock_t& image) {
        sideOf = image.imageSide;
        sideWidth = (float)image.imageWidth + textHeight * 0.8f;
        sideBottom = draw.y + textHeight * 0.3f + (float)image.imageHeight + textHeight * 0.3f;
        if (sideOf == 2)
            draw.right = fullRight - sideWidth;
    };
    auto endSide = [&](bool moveUnder) {
        if (sideOf != 0 && moveUnder && draw.y < sideBottom)
            draw.y = sideBottom;
        sideOf = 0;
        draw.right = fullRight;
    };

    for (size_t i = 0; i < doc->blocks.size(); i++) {
        const markdownBlock_t& block = doc->blocks[i];
        float blockTop = draw.y;
        bool sideImage = block.type == MARKDOWN_BLOCK_IMAGE && block.imageSide != 0 && (float)block.imageWidth < w * 0.6f;
        bool endsSide = sideImage || block.type == MARKDOWN_BLOCK_RULE;

        // A block outside of the rectangle (all of it, with some room for the characters that reach over a line)
        // is only skipped when its height is known from the last time. A picture at a side has no height of its
        // own, the blocks next to it have.
        float blockHeight = sideImage ? (float)block.imageHeight + textHeight : block.layoutHeight;
        bool outside = draw.y + blockHeight < draw.top - textHeight || draw.y > draw.bottom + textHeight;
        if (block.layoutWidth == w && block.layoutScale == scale && outside) {
            if (endsSide)
                endSide(false); // the height of the block has the way under the picture in it
            draw.y += block.layoutHeight;
            if (sideImage)
                startSide(block);
            else if (sideOf != 0 && draw.y >= sideBottom)
                endSide(false);
            continue;
        }
        bool heightKnown = true;

        if (endsSide)
            endSide(true);

        // Picture at a side: fitted into its box, the next blocks start at its top
        if (sideImage) {
            picture_t* picture = getImage ? getImage(block.url) : NULL;
            float boxX = block.imageSide == 1 ? x : fullRight - (float)block.imageWidth;
            float boxY = draw.y + textHeight * 0.3f;
            float width = (float)block.imageWidth;
            float height = (float)block.imageHeight;
            if (picture) {
                float fit = fminf(width / (float)picture->width, height / (float)picture->height);
                width = (float)picture->width * fit;
                height = (float)picture->height * fit;
                boxX += ((float)block.imageWidth - width) * 0.5f;
            }

            draw.y = boxY;
            if (markdown_visible(&draw, height))
                markdown_drawImage(&draw, picture, boxX, boxY, width, height, &block.link, textHeight * 0.12f);
            draw.y = blockTop;

            startSide(block);
            block.layoutWidth = w;
            block.layoutScale = scale;
            block.layoutHeight = 0.0f;
            continue;
        }

        // Left edge of the block, a deep indentation still leaves some room for the text
        float bx = x + (float)block.indent * indentWidth + (sideOf == 1 ? sideWidth : 0.0f);
        if (bx > draw.right - textHeight * 6.0f)
            bx = draw.right - textHeight * 6.0f;
        if (bx < x)
            bx = x;

        switch (block.type) {

            case MARKDOWN_BLOCK_SPACE:
                draw.y += textHeight * 0.6f;
                break;

            case MARKDOWN_BLOCK_PARAGRAPH:
                markdown_drawWords(&draw, block.words, bx, scale, 0, draw.color);
                break;

            case MARKDOWN_BLOCK_HEADING: {
                int level = block.level >= 1 && block.level <= 6 ? block.level : 6;
                if (i > 0)
                    draw.y += textHeight * 0.3f;
                markdown_drawWords(&draw, block.words, bx, scale * markdown_headingScales[level - 1], MARKDOWN_BOLD, draw.color);
                draw.y += textHeight * 0.15f;
                break;
            }

            case MARKDOWN_BLOCK_LIST_ITEM: {
                // The bullet or the number, with the first line of the text
                bool visible = markdown_visible(&draw, lineHeight);

                float textX = bx + textHeight * 0.9f;
                if (block.level == 0) {
                    // Bullet: a small square in the middle of the lowercase characters
                    if (visible) {
                        float size = textHeight * 0.22f;
                        markdown_drawRect(&draw, bx + textHeight * 0.25f, draw.y + textHeight * 0.68f - size * 0.5f, size, size, draw.color);
                    }
                } else {
                    char number[16];
                    snprintf(number, sizeof(number), "%d.", block.level);
                    fontHandle_t* font = UI_GetFontHandle(0, scale);
                    float numberWidth = markdown_textWidth(number, 0, font, scale) + textHeight * 0.3f;
                    if (visible)
                        markdown_drawText(&draw, number, INT_MAX, font, bx, draw.y + textHeight, scale, draw.color);
                    if (numberWidth > textHeight * 0.9f)
                        textX = bx + numberWidth;
                }

                if (block.words.empty())
                    draw.y += lineHeight;
                else
                    markdown_drawWords(&draw, block.words, textX, scale, 0, draw.color);
                break;
            }

            case MARKDOWN_BLOCK_QUOTE: {
                float top = draw.y;
                float quoteColor[4] = { draw.color[0] * 0.8f, draw.color[1] * 0.8f, draw.color[2] * 0.8f, draw.color[3] };

                markdown_drawWords(&draw, block.words, bx + textHeight * 0.7f, scale, 0, quoteColor);

                // The bar next to the lines that are inside the rectangle
                float barTop = top > draw.top ? top : draw.top;
                float barBottom = draw.y < draw.bottom ? draw.y : draw.bottom;
                markdown_drawRect(&draw, bx, barTop, textHeight * 0.14f, barBottom - barTop, draw.dimColor);
                break;
            }

            case MARKDOWN_BLOCK_CODE:
                markdown_drawCodeLine(&draw, block.words.empty() ? emptyLine : block.words[0].text, bx, scale * 0.9f);
                break;

            case MARKDOWN_BLOCK_RULE:
                if (markdown_visible(&draw, textHeight * 0.7f))
                    markdown_drawRect(&draw, bx, draw.y + textHeight * 0.3f, draw.right - bx, markdown_lineThickness(textHeight), draw.dimColor);
                draw.y += textHeight * 0.7f;
                break;

            case MARKDOWN_BLOCK_IMAGE: {
                picture_t* picture = getImage ? getImage(block.url) : NULL;

                // The size of a picture that is not loaded yet can change
                heightKnown = picture || (block.imageWidth > 0 && block.imageHeight > 0);
                float width = (float)block.imageWidth;
                float height = (float)block.imageHeight;

                // Size not set: one pixel of the picture is one unit of the 640x480 screen. One side set: keep the ratio.
                if (picture) {
                    if (width <= 0.0f && height <= 0.0f) {
                        width = (float)picture->width;
                        height = (float)picture->height;
                    } else if (width <= 0.0f) {
                        width = height * (float)picture->width / (float)picture->height;
                    } else if (height <= 0.0f) {
                        height = width * (float)picture->height / (float)picture->width;
                    }
                }

                // Not loaded and the size is not known: the alternative text takes its place
                if (width <= 0.0f || height <= 0.0f) {
                    if (!block.words.empty())
                        markdown_drawWords(&draw, block.words, bx, scale, MARKDOWN_ITALIC, draw.color);
                    break;
                }

                if (width > draw.right - bx) {
                    height *= (draw.right - bx) / width;
                    width = draw.right - bx;
                }
                if (!markdown_visible(&draw, height)) {
                    draw.y += height + textHeight * 0.3f;
                    break;
                }

                markdown_drawImage(&draw, picture, bx, draw.y, width, height, &block.link, textHeight * 0.12f);
                draw.y += height + textHeight * 0.3f;
                break;
            }
        }

        block.layoutWidth = heightKnown ? w : -1.0f;
        block.layoutScale = scale;
        block.layoutHeight = draw.y - blockTop;

        // The blocks reached the bottom of the picture at a side
        if (sideOf != 0 && draw.y >= sideBottom)
            endSide(false);
    }
    endSide(true);

    if (draw.clipped)
        renderer_clearClip();

    return draw.y + scroll - y;
}



// ======================================================================================================
// Helpers to write markdown from values
// ======================================================================================================

/** Text on one line that can be put into a heading or into the [] of a link. */
std::string markdown_oneLine(const std::string& text)
{
    std::string line = text;
    for (char& c : line) {
        if (c == '\r' || c == '\n' || c == '[' || c == ']')
            c = ' ';
    }
    return line;
}

/** Url that can be put into the () of a link or a picture: empty when it has a character that would end it there. */
std::string markdown_url(const std::string& url)
{
    for (unsigned char c : url) {
        if (c <= ' ' || c == '(' || c == ')' || c == '[' || c == ']')
            return std::string();
    }
    return url;
}
