#ifndef ARCANUM_FLIP_NOTICE_H_
#define ARCANUM_FLIP_NOTICE_H_

#include <stdio.h>

#include <SDL3/SDL.h>

// The game's short messages, shown for a few seconds at the top of the screen
// while the bar that would show them is gone.

#define FLIP_MAX_NOTICES 3

// For what one has to know, such as a new quest: it waits until there's room,
// and until the others are gone, instead of pushing them away.
void flip_notice_add_important(SDL_Color color, const char* text);

void flip_notice_add(SDL_Color color, const char* text);
void flip_notice_clear(void);

// There's something newer about the same thing.
void flip_notice_take_back(const char* text);

// Called every frame.
void flip_notice_tick(float seconds);
void flip_notice_draw(void);

// For pages of our own, whose titles shouldn't be covered: this time, draws only
// the newest one, and above this line.
void flip_notice_place_above(int y);

// The same, but within these columns, for a page with a list next to them.
void flip_notice_place_beside(int x, int width);

// What it said was about something that's no longer in focus.
void flip_notice_dismiss(void);

// The same for a panel at the bottom, but at the top of the screen: this time,
// draws as many as there's room for.
void flip_notice_end_above(int y);

// Where they are at the top of the screen, so that nothing else is put there.
// Returns how many. `rects` has room for FLIP_MAX_NOTICES.
int flip_notice_places(SDL_Rect* rects);

// For play-tests: one on each line, the ones that are shown first.
void flip_notice_write(FILE* stream);

#endif /* ARCANUM_FLIP_NOTICE_H_ */
