#ifndef ARCANUM_FLIP_WAYS_H_
#define ARCANUM_FLIP_WAYS_H_

#include "ui/wmap_ui.h"

// What gets onto the map of a town by itself.

// Stairs, doors and caves that lead to another map, as far as the player has
// been near them. Looks for them, for the map that's open, and says how many.
int flip_ways_find(void);
WmapUiPlace flip_way_get(int index);

// Every frame: signs that say what a house is are marked as soon as the hero
// sees them. In the original, the mouse has to touch them.
void flip_ways_tick(float seconds);

#endif /* ARCANUM_FLIP_WAYS_H_ */
