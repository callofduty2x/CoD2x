#ifndef FILMTWEAK_MAPS_H
#define FILMTWEAK_MAPS_H

struct itemDef_t;

// The list: number of the rows, text of a column (drawn after the return)
int filmtweak_maps_getRowCount();
const char* filmtweak_maps_itemText(itemDef_t* item, int column, int index);

void filmtweak_maps_frame();
void filmtweak_maps_init();

#endif
