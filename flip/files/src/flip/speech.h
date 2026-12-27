#ifndef ARCANUM_FLIP_SPEECH_H_
#define ARCANUM_FLIP_SPEECH_H_

#include <stddef.h>

#include <SDL3/SDL.h>

#include "game/obj.h"

// What people say over their heads, in our own type. The engine keeps its text
// bubbles (game/tb.c) and tells us about them through flip.h.

// The one whose words are in the conversation panel. They don't need a bubble.
void flip_speech_leave_out(int64_t speaker);

void flip_speech_tick(void);
void flip_speech_draw(void);

// Whether one of them is on this part of the screen.
bool flip_speech_covers(const SDL_Rect* rect);

// For tests: "bubble X Y W H" for each one on the screen.
void flip_speech_describe(char* text, size_t size);

#endif /* ARCANUM_FLIP_SPEECH_H_ */
