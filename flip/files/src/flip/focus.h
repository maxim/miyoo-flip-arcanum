#ifndef ARCANUM_FLIP_FOCUS_H_
#define ARCANUM_FLIP_FOCUS_H_

#include <stdbool.h>

#include <tig/tig.h>

// Moves a frame between whatever can be pressed in the game's own windows, for
// those that keep their picture.

// Goes to the next button in this direction. Returns false if there's none.
bool flip_focus_step(int dx, int dy);

// The button in focus. If that one is gone, the first one that can be pressed.
// TIG_BUTTON_HANDLE_INVALID if there's nothing to press.
tig_button_handle_t flip_focus_button(void);
void flip_focus_set(tig_button_handle_t button_handle);

// Where a button is in the game's picture. Returns false if it can't be
// pressed now, because it's hidden or something is on top of it.
bool flip_focus_button_rect(tig_button_handle_t button_handle, TigRect* rect);

#endif /* ARCANUM_FLIP_FOCUS_H_ */
