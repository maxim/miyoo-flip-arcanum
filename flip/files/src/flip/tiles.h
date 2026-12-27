#ifndef ARCANUM_FLIP_TILES_H_
#define ARCANUM_FLIP_TILES_H_

#include <stdbool.h>
#include <stdint.h>

#include <SDL3/SDL.h>

// Marks on the ground. A tile is a diamond, twice as wide as it's tall. Draw
// only from a layer's `draw`.

void flip_tile_fill(int64_t loc, SDL_Color color);

// The line between a tile and its neighbor in this direction: 1, 3, 5 or 7, as
// the engine counts them. The others only touch at a corner.
void flip_tile_edge(int64_t loc, int direction, SDL_Color color);

// A line around everything that's at most this many tiles away.
void flip_tile_range(int64_t middle, int tiles, SDL_Color color);

// A ring of this width around a point in the game's picture, flat on the ground.
void flip_tile_ring(SDL_FPoint middle, float width, SDL_Color color);

#endif /* ARCANUM_FLIP_TILES_H_ */
