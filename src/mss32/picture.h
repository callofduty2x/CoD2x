#ifndef PICTURE_H
#define PICTURE_H

#include <stdint.h>
#include <stddef.h>
#include <vector>

// Picture loaded by picture_loadBmp, size in pixels. The pixels and the texture are kept by picture.cpp.
struct picture_t {
    int width = 0;
    int height = 0;
};

bool picture_decodeBmp(const uint8_t* data, size_t size, int maxSize, std::vector<uint8_t>* pixels, int* width, int* height, int* bits);
picture_t* picture_loadBmp(const uint8_t* data, size_t size);
picture_t* picture_loadPixels(const uint8_t* bgra, int width, int height);
picture_t* picture_getGradient();
void picture_free(picture_t* picture);
void picture_draw(picture_t* picture, float x, float y, float w, float h, int horzAlign, int vertAlign, const float* color = NULL);

void picture_frame();
void picture_init();

#endif
