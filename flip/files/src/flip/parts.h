#ifndef ARCANUM_FLIP_PARTS_H_
#define ARCANUM_FLIP_PARTS_H_

// How to attack: the body parts of the target next to it, with the chance to
// hit each one. It shows while R2 is held, and for a moment after the D-pad
// chose another part.

void flip_parts_show(float seconds);
void flip_parts_hide(void);

void flip_parts_tick(float seconds);
void flip_parts_draw(void);

#endif /* ARCANUM_FLIP_PARTS_H_ */
