#ifndef OWNERDRAW_WEB_IMAGE_H
#define OWNERDRAW_WEB_IMAGE_H

#include "ownerdraw.h"
#include "picture.h"

#include <string>

// Pictures downloaded from the web and the menu item with such a picture, see ownerdraw_web_image.cpp

bool ownerdraw_web_image_isWebUrl(const char* url);
picture_t* ownerdraw_web_image_get(const char* url, bool trusted);
void ownerdraw_web_image_add(const char* url, const std::string& data);

// Menu item with a picture from the web (ownerdraw 502)
void ownerdraw_web_image_draw(const ownerDraw_t& draw);

void ownerdraw_web_image_frame();

#endif
