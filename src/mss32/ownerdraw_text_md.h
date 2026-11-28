#ifndef OWNERDRAW_TEXT_MD_H
#define OWNERDRAW_TEXT_MD_H

#include <string>

#include "drawing.h"
#include "markdown.h"
#include "ownerdraw.h"

// Markdown text drawn by a menu item, scrolled when it is higher than the item. See ownerdraw_text_md.cpp.
struct textMd_t {
    std::string text;
    bool trusted = false;           // the text is one of CoD2x from the master server, not of a mod (for its pictures, see ownerdraw_web_image_get)
    markdownDoc_t doc;
    markdownInput_t input;          // cursor and the links of the last drawn frame, the links point into doc
    unsigned int drawFrame = 0;     // frame it was drawn in the last time
    itemDef_t* item = NULL;         // menu item it was drawn for, used while it is on the screen
    std::string hovered;            // url of the link under the cursor in the last drawn frame, empty = none (the index in input.links changes with scrolling)

    // Scrolling, in units of the 640x480 screen
    float scroll = 0.0f;            // height of the text above the top edge, as it is drawn
    float scrollTarget = 0.0f;      // ... as it was scrolled to, the drawn one moves to it
    float maxScroll = 0.0f;         // height of the text that does not fit, 0 = nothing to scroll
    float pageHeight = 0.0f;        // height of the visible part
    float contentHeight = -1.0f;    // height of the whole text as it was drawn or measured the last time, -1 = not known
    float wheelStep = 0.0f;
    float offsetX = 0.0f;           // the text is drawn this much to the right (a view that slides in or out), set before ownerdraw_text_md_draw
    int lastTime = 0;               // time of the last drawn frame

    // Last drawn frame
    screenRect_t rect;              // the menu item
    screenRect_t track;             // the scrollbar (with the room around it that takes the mouse), no width = not drawn
    screenRect_t thumb;
    bool dragging = false;          // the thumb is held by the mouse
    float dragOffset = 0.0f;        // from the top of the thumb to the cursor
};

void ownerdraw_text_md_setText(textMd_t* view, const std::string& text);
void ownerdraw_text_md_draw(textMd_t* view, const ownerDraw_t& draw, float backgroundAlpha = 0.0f);
float ownerdraw_text_md_getHeight(textMd_t* view, const ownerDraw_t& draw);
bool ownerdraw_text_md_handleKey(textMd_t* view, menuDef_t* menu, int key, int down);
bool ownerdraw_text_md_scroll(textMd_t* view, float delta);
void ownerdraw_text_md_getCursor(float* x, float* y);

// Menu item with a markdown text (ownerdraw 501)
void ownerdraw_text_md_itemDraw(const ownerDraw_t& draw);
bool ownerdraw_text_md_itemHandleKey(menuDef_t* menu, int key, int down);

void ownerdraw_text_md_frame();

#endif
