#ifndef ARCANUM_FLIP_FIGHTLOG_H_
#define ARCANUM_FLIP_FIGHTLOG_H_

#include <stddef.h>

// The last few things that happened in a fight, so a turn that went by quickly
// can still be read. The engine tells us through `flip_log_...` in flip.h.

void flip_fightlog_tick(float seconds);

// With its last line ending here. Returns where its first one begins.
int flip_fightlog_draw(int bottom);

void flip_fightlog_clear(void);

// For play-tests: all lines, with | between them.
void flip_fightlog_text(char* text, size_t size);

// And where they are, if they're shown.
void flip_fightlog_place(char* text, size_t size);

#endif /* ARCANUM_FLIP_FIGHTLOG_H_ */
