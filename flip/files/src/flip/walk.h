#ifndef ARCANUM_FLIP_WALK_H_
#define ARCANUM_FLIP_WALK_H_

#include <stdbool.h>
#include <stdint.h>

#include "flip/pad.h"

// Walking with the stick or the D-pad, in the directions of the screen.

// Every frame: walks where the stick points, goes around small things and along
// walls, and opens doors that are in the way. A stick at 0, 0 stops at the next
// tile, or halfway there (half.h).
void flip_walk(FlipStick stick, bool run, float seconds);

// Another game.
void flip_walk_reset(void);

// Stops, if it was us who made the hero walk.
void flip_walk_stop(void);
bool flip_is_walking(void);

// The stick was let go, and the hero just finishes the step.
bool flip_walk_is_ending(void);

// How long the next picture of the hero's walk shall take, if it's this long at the ordinary
// pace, and never less than that. To be asked once for each, as that's how we know how much
// time they've won.
int flip_walk_delay(int milliseconds, int least);

// The pace they have now, as a part of the time that a picture takes at the ordinary one.
float flip_walk_pace(void);

// How far they're ahead of somebody who had walked all along, as a part of a step. For tests.
float flip_walk_ahead(void);

// Stops whatever the hero is on the way to, whoever started it.
void flip_hero_stop(void);

// Where the stick is pushing the hero, as a direction on the screen of length
// 1, or 0, 0.
FlipStick flip_walk_heading(void);

// A follower who stands on this tile, or right beside it, makes room. False if
// there's none. To be asked again until there's a way.
bool flip_walk_ask_room(int64_t loc);

// Whether the hero may take this step by themselves: nothing is in the way, and
// no trap they know of.
bool flip_can_step(int64_t from, int direction);

// The engine's direction, from 0 for up and on clockwise, for a push of the
// stick. `last` is the one before, or -1: it's kept until the stick clearly
// points elsewhere.
int flip_direction_of(FlipStick stick, int last);

#endif /* ARCANUM_FLIP_WALK_H_ */
