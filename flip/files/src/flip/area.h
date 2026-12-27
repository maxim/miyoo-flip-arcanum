#ifndef ARCANUM_FLIP_AREA_H_
#define ARCANUM_FLIP_AREA_H_

#include <stdbool.h>
#include <stdint.h>

#include "game/target.h"

// Whom a spell or a blast would hit, as the engine works it out when it happens.

#define FLIP_AREA_MOST 32

typedef struct FlipArea {
    int64_t middle;
    int radius; // in tiles, or 0 if it only hits what it's aimed at
    int64_t hit[FLIP_AREA_MOST]; // people, and only the living
    int hit_count;
    int friends; // how many of them are on our side
} FlipArea;

// `item` is what carries the spell, such as a grenade, or OBJ_HANDLE_NULL.
void flip_area_find(int spell, int64_t item, const TargetDescriptor* target, FlipArea* area);

void flip_area_draw(const FlipArea* area);

#endif /* ARCANUM_FLIP_AREA_H_ */
