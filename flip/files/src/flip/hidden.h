#ifndef ARCANUM_FLIP_HIDDEN_H_
#define ARCANUM_FLIP_HIDDEN_H_

#include <stdbool.h>
#include <stdint.h>

// The hero, the followers and the target, when a tree, a wall or a roof stands in
// front of them. The engine draws them once more over it, so they shine through.

// Every frame while the world is shown.
void flip_hidden_tick(float seconds);

bool flip_is_hidden_from_view(int64_t obj);

// Another place, or another game.
void flip_hidden_reset(void);

#endif /* ARCANUM_FLIP_HIDDEN_H_ */
