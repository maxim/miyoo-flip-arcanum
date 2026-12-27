#ifndef ARCANUM_FLIP_CROSS_H_
#define ARCANUM_FLIP_CROSS_H_

#include <stdbool.h>
#include <stdint.h>

// Walking over a trap on purpose. For the party a trap they know of is like a
// wall, and in a doorway that would shut the hero out for good. So whoever
// keeps pushing the stick against one is asked, and then goes over it.

// The stick pushes the hero against the trap on this tile, and there's no way
// around it. Call it every frame. Returns true once the hero should go there.
bool flip_cross_push(int64_t loc);

// The stick doesn't push against a trap now. The hero may still be on the step
// over one.
void flip_cross_let_go(void);

// For another game.
void flip_cross_reset(void);

// `flip_crosses_trap` in flip.h tells the engine who may step on one.

#endif /* ARCANUM_FLIP_CROSS_H_ */
