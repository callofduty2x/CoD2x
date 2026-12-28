#ifndef CLIENT_DATA_H
#define CLIENT_DATA_H

// Texts of the CoD2x features from the server, see client_data.cpp

#include <string>
#include <vector>

#include "drawing.h"
#include "../shared/server_data.h"

const std::string& client_data_get(serverDataChannel_t channel);
bool client_data_isNew(serverDataChannel_t channel, int* lastChange);
materialHandle_t* client_data_getMaterial(const char* name);

std::vector<std::string> client_data_getCommands();
#if DEBUG
std::string client_data_getPrintable(const std::string& text);
#endif

void client_data_init();
void client_data_frame();
void client_data_patch();

#endif
