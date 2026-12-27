#ifndef ARCANUM_FLIP_WINDOWS_H_
#define ARCANUM_FLIP_WINDOWS_H_

#include <stdbool.h>

#include "flip/page.h"

// The hero's windows, which L1 and R1 go through.

void flip_window_open(FlipWindow window);
bool flip_window_is_open(FlipWindow window);

// Closes this one and opens the one before it (-1) or after it (1). One that
// can't be opened now, such as the map in a fight, is passed over.
void flip_window_switch(FlipWindow from, int by);

// Closes whichever of them is open.
void flip_window_close_all(void);

// The character sheet of the hero or of a follower, whose points one may spend
// only with the unofficial patch's fixes.
void flip_window_open_sheet(int64_t obj);

#endif /* ARCANUM_FLIP_WINDOWS_H_ */
