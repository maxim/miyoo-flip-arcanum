#ifndef ARCANUM_FLIP_STILL_H_
#define ARCANUM_FLIP_STILL_H_

#include <stdbool.h>

// Holds the world still while a layer wants that (`still` in layer.h), the way
// the engine does it for its own menu: the game's clock and all animations
// stop, and go on later as if nothing had happened. The start of a fight in real
// time does too (opening.h).

// Every frame, after the layers.
void flip_still_tick(void);

bool flip_is_still(void);

#endif /* ARCANUM_FLIP_STILL_H_ */
