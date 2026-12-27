#ifndef ARCANUM_FLIP_ROUTE_H_
#define ARCANUM_FLIP_ROUTE_H_

#include <stdbool.h>
#include <stdint.h>

// A way for the hero over any distance on one map. The engine's own search only
// covers 31 tiles, so choosing a street further away was always "blocked".
//
// It takes a while in a large town, so it's done bit by bit.

// Starts looking for a way to this tile, or as near to it as one can get.
void flip_route_begin(int64_t from, int64_t to);

// The same, to where the town ends and the hero can travel. If there's a river
// or a mountain, not every edge of a town leads everywhere: `leads_on` says
// whether a sector outside is a good one to start from. With NULL, all are.
void flip_route_begin_out_of_town(int64_t from, bool (*leads_on)(int64_t sector));

// Goes on looking for this long. Returns true once it's done.
bool flip_route_search(int milliseconds);

// What was found: the tiles in order, without the first one. 0 if there's no way
// at all.
int flip_route_length(void);
int64_t flip_route_tile(int index);

// Whether it ends where it was meant to, and not just near it.
bool flip_route_arrives(void);

void flip_route_forget(void);

#endif /* ARCANUM_FLIP_ROUTE_H_ */
