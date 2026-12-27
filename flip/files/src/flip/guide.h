#ifndef ARCANUM_FLIP_GUIDE_H_
#define ARCANUM_FLIP_GUIDE_H_

#include "flip/pad.h"

// What the buttons do right now. Holding Select shows it, whatever is on the
// screen: layer.c takes care of that.
//
// A layer tells it in its `guide` function, one line after the other, top to
// bottom. `hold` may be NULL, and so may `tap`.

void flip_guide_button(FlipButton button, const char* tap, const char* hold);

// Two buttons for the same thing in two directions, such as L1 and R1.
void flip_guide_pair(FlipButton first, FlipButton second, const char* tap, const char* hold);

// Select and another button.
void flip_guide_with_select(FlipButton button, const char* does);

void flip_guide_dpad(const char* does);
void flip_guide_left_stick(const char* does);
void flip_guide_right_stick(const char* does);

// What the buttons do in the world, for world.c. world_guide.c
void flip_guide_world(void);

// Shows what the layer on top says. Does nothing if it says nothing.
void flip_guide_open(void);

#endif /* ARCANUM_FLIP_GUIDE_H_ */
