#ifndef ARCANUM_FLIP_AROUND_H_
#define ARCANUM_FLIP_AROUND_H_

#include "flip/target.h"
#include "flip/things.h"

// Everything around the hero that A could do something with, and what it would
// do to each. target.h is about which of them it is.

// One more for an exit.
#define FLIP_MAX_TARGETS (FLIP_MAX_THINGS + 1)

// Exits are found up to this many tiles away. What the player chose stays
// chosen that far too.
#define FLIP_NEAR_STILL 7

// From near to far. `targets` has room for FLIP_MAX_TARGETS.
int flip_look_around(FlipTarget* targets);

// Whether this door still is what it was. Of a double door only one half is found by
// looking around, and from another side it may be the other one.
bool flip_is_same_door(const FlipTarget* target);

#endif /* ARCANUM_FLIP_AROUND_H_ */
