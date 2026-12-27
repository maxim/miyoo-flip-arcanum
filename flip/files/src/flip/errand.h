#ifndef ARCANUM_FLIP_ERRAND_H_
#define ARCANUM_FLIP_ERRAND_H_

#include <stdbool.h>
#include <stdint.h>

#include "flip/target.h"

// What A sent the hero to do, until they're there. When the engine finds no way, it
// gives up without a word, or tries the same again every second for ever. So we look
// whether the hero gets anywhere, try it from another side, ask followers for room,
// and otherwise say that it can't be done. In turns, nothing is started that can't
// work, and `stall.c` watches the rest.
//
// Only what A was last for may move the hero. So the world's layer ends an errand with
// any button that starts something, and when a page, a talk or the map takes over.

// The engine was just asked for this.
void flip_errand_begin(const FlipTarget* target);

void flip_errand_forget(void);

// Every frame. Gives what the engine should be asked for once more, or NULL.
const FlipTarget* flip_errand_tick(float seconds);

// Whether the hero lately couldn't get to this, from about here.
bool flip_errand_failed(int64_t obj);

// The hero can't get to this, as if they had tried. The first one also says so.
void flip_errand_fail(const FlipTarget* target);
void flip_errand_remember(const FlipTarget* target);

#endif /* ARCANUM_FLIP_ERRAND_H_ */
