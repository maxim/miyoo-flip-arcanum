#ifndef ARCANUM_FLIP_PROBE_WORLD_H_
#define ARCANUM_FLIP_PROBE_WORLD_H_

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

// The questions about the world for play-tests. probe.h lists them.

// Writes the answer. Returns false if it's something else.
bool flip_probe_world(const char* line, FILE* stream);

// A trap that goes off, but does no harm: one of the hero's own, so they know of it, or somebody
// else's that they never notice.
bool flip_probe_put_trap(int description, int kind, bool is_known, int64_t loc);

// Somebody who stands there and does nothing at all.
bool flip_probe_put_someone(int description, int64_t loc);

#endif /* ARCANUM_FLIP_PROBE_WORLD_H_ */
