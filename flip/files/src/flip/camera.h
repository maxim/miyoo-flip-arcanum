#ifndef ARCANUM_FLIP_CAMERA_H_
#define ARCANUM_FLIP_CAMERA_H_

#include <stdbool.h>

#include <SDL3/SDL.h>

#include "flip/pad.h"

// The camera in the world. It stays with the hero, looks a little ahead when
// they walk, and moves over so a distant target can be seen too. Between turns
// it's with whoever acts.

// Every frame while the world is shown.
void flip_camera_tick(float seconds);

// Moves on by itself while the pointer is pushed against the edge of the screen,
// as far as the hero could look in the original. It stays there until
// `flip_camera_return`, or until somebody else's turn.
void flip_camera_look_with_pointer(float seconds);
void flip_camera_return(void);
bool flip_camera_is_away(void);

// The player has just chosen a target. Zoomed in, it may be too far away to be on the
// screen together with the hero. Then the target is shown, until the hero walks or it's
// somebody else's turn.
void flip_camera_show_target(void);

// Another place, or another game.
void flip_camera_reset(void);

// How many tiles from the hero something can be and still fit on the screen
// together with them.
#define FLIP_CAMERA_REACH_X 520
#define FLIP_CAMERA_REACH_Y 320

#endif /* ARCANUM_FLIP_CAMERA_H_ */
