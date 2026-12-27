#ifndef ARCANUM_FLIP_GLIDE_H_
#define ARCANUM_FLIP_GLIDE_H_

#include <stdint.h>

#include <SDL3/SDL.h>

// The engine moves people in jumps of several pixels, fifteen or so times a
// second. With a camera that follows them that looks like shaking, so whoever
// the camera follows is drawn on the way between two jumps. The engine knows
// nothing of it: they are where they always were.
//
// Positions here are pixels of the whole map, which stay the same while the
// picture scrolls.

// Moves on by this many seconds. With another object than before, it starts
// where that one stands.
void flip_glide_tick(int64_t obj, float seconds);

// Where they're drawn now.
SDL_FPoint flip_glide_place(void);

// Call this when somebody was just put elsewhere, this many pixels back from where
// they were. They're drawn as if they walked over there.
void flip_glide_carry(int64_t obj, int x, int y);

// Where something is, as a point on the map. The picture of the hero may be elsewhere than
// the engine has them (half.h). `flip_engine_point_of` is the place the engine has.
SDL_Point flip_map_point_of(int64_t obj);
SDL_Point flip_engine_point_of(int64_t obj);

// The middle of a tile there.
SDL_Point flip_map_point(int64_t loc);

// How far from where the engine has them they're drawn now. Nothing for anybody else.
SDL_Point flip_glide_offset(int64_t obj);

void flip_glide_reset(void);

#endif /* ARCANUM_FLIP_GLIDE_H_ */
