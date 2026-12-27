#ifndef ARCANUM_FLIP_LEGS_H_
#define ARCANUM_FLIP_LEGS_H_

#include <stdbool.h>

#include <tig/tig.h>

// The pictures of a walk, chosen by how far somebody has come. The engine shows the next
// one after a while and moves whoever walks by as much as belongs to it. In a footstep
// (half.h) our picture of the hero walks another way than the engine's hero does, so it
// needs legs of its own. All of this only looks at the pictures.

// How far these pictures get somebody along, all of them once, as if a tile were as far
// down on the screen as it's across there.
float flip_legs_whole_way(tig_art_id_t art_id);

// Whether this body, as it's dressed now, has the walk we know: ten pictures, with the feet
// side by side in the first and in the sixth.
bool flip_legs_are_known(tig_art_id_t art_id);

// They go this far from now on, beginning with this picture of the walk. In the end the
// feet are side by side, so it may be a few pictures more or fewer than the way needs.
void flip_legs_go(tig_art_id_t art_id, int frame, float way);

// The picture for this part of the way, from 0 to 1.
int flip_legs_at(tig_art_id_t art_id, float part);

// Whether somebody is heard to put a foot down in this picture.
bool flip_legs_are_heard(int frame);

#endif /* ARCANUM_FLIP_LEGS_H_ */
