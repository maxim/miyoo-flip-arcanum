#ifndef ARCANUM_FLIP_SHOT_H_
#define ARCANUM_FLIP_SHOT_H_

#include <stdbool.h>
#include <stdint.h>

// Whether the weapon in hand reaches somebody, and what to do if it doesn't.
// The original attacks anyway. With a gun the hero then runs right up to them,
// and if there's no way, the whole turn is lost.

typedef enum FlipShotKind {
    FLIP_SHOT_NOW,
    FLIP_SHOT_AFTER_WALK,
    FLIP_SHOT_NEVER,
} FlipShotKind;

typedef struct FlipShot {
    FlipShotKind kind;
    int64_t place; // the nearest tile on the way from which it works
    int steps; // to get there
    int door_points; // for opening what's in between
} FlipShot;

void flip_shot_find(int64_t target, FlipShot* shot);

// Throwing daggers and the like: an attack with one is a throw, with its price,
// and without aiming at a body part.
bool flip_shot_is_throw(void);

#endif /* ARCANUM_FLIP_SHOT_H_ */
