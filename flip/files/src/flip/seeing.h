#ifndef ARCANUM_FLIP_SEEING_H_
#define ARCANUM_FLIP_SEEING_H_

// At night and in caves the world is shown brighter than the engine lights it, and
// a ring on the ground marks the hero wherever they're hard to tell.

// Every frame while the world is shown.
void flip_seeing_tick(float seconds);

// How dark it is where the hero stands, from 0 in daylight to 1.
float flip_darkness(void);

// How much the picture's dark tones are lifted now. 0 leaves it as it is.
float flip_lift(void);

// How clearly the ring shows, from 0 to 1.
float flip_mark_strength(void);

// Another place, or another game: at once, not little by little.
void flip_seeing_reset(void);

#endif /* ARCANUM_FLIP_SEEING_H_ */
