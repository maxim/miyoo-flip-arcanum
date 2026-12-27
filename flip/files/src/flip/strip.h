#ifndef ARCANUM_FLIP_STRIP_H_
#define ARCANUM_FLIP_STRIP_H_

#include <stddef.h>

#include "flip/pad.h"

// The bottom of the screen in the world: what A does, always in the same place,
// and how the hero is doing. In a fight also the action points, what A would
// take of them, and the weapon.

void flip_strip_tick(float seconds);

// Returns where it begins, so others can draw above it.
int flip_strip_draw(void);

// How much of the right side above that is taken by what L2 and R2 do.
int flip_strip_tags_height(void);
int flip_strip_tags_width(void);

// Instead of what A does, for as long as somebody calls this every frame:
// `trouble` is red, and `points` are the action points it takes. All but `verb`
// may be NULL. B then cancels it.
void flip_strip_say(const char* verb, const char* name, const char* detail, const char* trouble, int points);

// Together with that: something else that can be done instead. `label` has to
// last.
void flip_strip_offer(FlipButton button, const char* label);

// Life over the heads of whoever fights us.
void flip_strip_draw_heads(void);

// For play-tests: the prompt as text, and what's said about L2 and R2.
void flip_strip_text(char* text, size_t size);
void flip_strip_tags_text(char* text, size_t size);

#endif /* ARCANUM_FLIP_STRIP_H_ */
