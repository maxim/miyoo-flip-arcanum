#ifndef ARCANUM_FLIP_DETOUR_H_
#define ARCANUM_FLIP_DETOUR_H_

#include <stdbool.h>
#include <stdint.h>

// The way around something small: a tree, a barrel, a corner made of two rocks.
// It's never long, hardly ever goes back, and always ends where the hero can go
// on as the stick points. For a real wall there's none.

#define FLIP_DETOUR_STEPS 10

typedef enum FlipWay {
    FLIP_WAY_SHUT,
    FLIP_WAY_FREE,
    FLIP_WAY_FRIEND, // free, once somebody of ours has made room
} FlipWay;

// Whether one can step from this tile in this direction.
typedef FlipWay (*FlipWayFunc)(int64_t from, int towards);

typedef struct FlipDetour {
    int count;
    int steps[FLIP_DETOUR_STEPS];
    int cost; // 10 for a straight step, and more for a slanted one or a friend
} FlipDetour;

// `side` is 1 or -1: if both sides are as good, it goes around on this one.
bool flip_detour_find(int64_t from, int wanted, int side, FlipWayFunc way, FlipDetour* detour);

#endif /* ARCANUM_FLIP_DETOUR_H_ */
