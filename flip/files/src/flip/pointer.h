#ifndef ARCANUM_FLIP_POINTER_H_
#define ARCANUM_FLIP_POINTER_H_

#include <stdbool.h>

#include <SDL3/SDL.h>

#include "flip/pad.h"

// The game's mouse and keyboard, worked by the Flip's buttons.

// The right stick moves the pointer, and brings it back if it was hidden.
// `fine` moves it slowly, for small things.
void flip_pointer_push(FlipStick stick, bool fine, float seconds);

// Puts the pointer at a position in the game's picture, and shows it.
void flip_pointer_move(float x, float y);
SDL_FPoint flip_pointer_position(void);

// While it's hidden, the game finds it nowhere, so nothing lights up under it.
void flip_pointer_show(void);
void flip_pointer_hide(void);
bool flip_pointer_is_shown(void);

// Keeps the pointer inside what the screen will show.
void flip_pointer_keep_in_view(void);

// Which way the pointer is being pushed against the edge of the screen: -1, 0
// or 1 in each direction. Returns false if it isn't.
bool flip_pointer_at_edge(int* dx, int* dy);

// Holds a mouse button (TIG_MOUSE_BUTTON_...) down for as long as the pad's
// button is held, so dragging works.
void flip_pointer_press(int mouse_button, FlipButton held_by);
void flip_pointer_release(FlipButton held_by);

// One click where the pointer is.
void flip_pointer_click(int mouse_button);

// Presses a key once, as on a keyboard.
void flip_key(SDL_Scancode scancode);

#endif /* ARCANUM_FLIP_POINTER_H_ */
