#ifndef ARCANUM_FLIP_NAMES_H_
#define ARCANUM_FLIP_NAMES_H_

#include <stdbool.h>

// Holding L1: the names of everyone and everything nearby that A can do
// something with.

void flip_names_show(bool show);
bool flip_names_are_shown(void);

void flip_names_draw(void);

#endif /* ARCANUM_FLIP_NAMES_H_ */
