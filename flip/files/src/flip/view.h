#ifndef ARCANUM_FLIP_VIEW_H_
#define ARCANUM_FLIP_VIEW_H_

#include <stdbool.h>

#include <SDL3/SDL.h>

// Which part of the game's 800x600 picture the Flip's 640x480 screen shows.
//
// "Game" positions are in the picture, where the engine finds everything.
// "Screen" positions are the Flip's own pixels, where we draw.

#define FLIP_SCREEN_WIDTH 640
#define FLIP_SCREEN_HEIGHT 480

#define FLIP_GAME_WIDTH 800
#define FLIP_GAME_HEIGHT 600

// The part shown right now, which may still be on its way to the target.
extern SDL_FRect flip_view;

// Goes there quickly but smoothly, or at once.
void flip_view_go(const SDL_FRect* target);
void flip_view_jump(const SDL_FRect* target);

// Where the view is going, or is.
const SDL_FRect* flip_view_target(void);

// The same place, but the picture itself or the camera moved a little: goes
// along without starting over.
void flip_view_follow(const SDL_FRect* target);

// The engine moved what's in its picture by this much. On the screen it stays
// where it is.
void flip_view_shift(float dx, float dy);

// Moves on by this many seconds. Returns true if that changed anything.
bool flip_view_update(float seconds);

SDL_FPoint flip_view_to_game(float x, float y);
SDL_FPoint flip_view_to_screen(float x, float y);

// One step closer to the world with 1, or further away with -1. It stops at the ends
// and is kept with the options. The steps are in view.c.
void flip_view_zoom(int direction);

// How large the world is shown: 1 is the game's own size.
float flip_view_scale(void);

// The part of the picture the world is shown with.
SDL_FPoint flip_view_world_size(void);

// What the screen would show without zooming in, around the same middle. Whoever is in
// there still counts as near, though they may be off the screen now.
SDL_FRect flip_view_wide(void);

// How far the camera has moved the view away from the middle of the picture. That's
// cheaper than moving the picture.
extern SDL_Point flip_view_pan;

// How far it can, before the picture ends.
SDL_Point flip_view_most_pan(void);

// Zooms in on a part of a window that's too small to read, until another
// window comes up or this gets NULL. In the world it's as near as the player zoomed in.
void flip_view_look_at(const SDL_FRect* part);
bool flip_view_looks_at_part(void);

// Where the view belongs now, in the world or in one of the game's windows.
SDL_FRect flip_view_wanted(bool in_world);

#endif /* ARCANUM_FLIP_VIEW_H_ */
