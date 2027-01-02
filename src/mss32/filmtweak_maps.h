#ifndef FILMTWEAK_MAPS_H
#define FILMTWEAK_MAPS_H

struct itemDef_t;

#define FEEDER_FILMTWEAK_MAPS 54   // "feeder" of the list of the maps with own film tweaks, the game uses 0 .. 24 (ui/menudef.h)

// The list: number of the rows, text of a column (drawn after the return)
int filmtweak_maps_getRowCount();
const char* filmtweak_maps_itemText(const itemDef_t* item, int column, int index);

void filmtweak_maps_frame();
void filmtweak_maps_init();

#endif
