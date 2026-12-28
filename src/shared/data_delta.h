#ifndef DATA_DELTA_H
#define DATA_DELTA_H

// What has changed between two versions of a text, see data_delta.cpp

#include <string>

std::string data_delta_make(const std::string& old, const std::string& text);
bool data_delta_apply(const std::string& old, const std::string& delta, size_t maxSize, std::string* text);

#endif
