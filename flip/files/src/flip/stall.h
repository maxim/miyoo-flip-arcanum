#ifndef ARCANUM_FLIP_STALL_H_
#define ARCANUM_FLIP_STALL_H_

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

// A fight in turns goes on once everybody's actions have ended. One that never does
// would hold it up for good, and no button would help. So we watch: when nothing has
// moved for a while, whatever claims to be under way, it's ended, and so is the turn.
// What it was is in the log.
//
// The engine has a guard of its own (`combat_turn_based_anims_complete`), but only
// asks it when no action is under way.

// Every frame.
void flip_stall_tick(float seconds);

// Another game, or another place.
void flip_stall_reset(void);

// For play-tests: how long nothing has moved, and an action that never begins.
void flip_stall_tell(FILE* stream);
bool flip_stall_cause(int64_t obj, int64_t target);

#endif /* ARCANUM_FLIP_STALL_H_ */
