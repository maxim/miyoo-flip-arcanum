#ifndef ARCANUM_FLIP_JOURNEY_H_
#define ARCANUM_FLIP_JOURNEY_H_

#include <stdbool.h>
#include <stdint.h>

// The hero goes somewhere by themselves, all the way through a town. Any button
// or stick stops them, and so does a fight or somebody who talks to them.

void flip_journey_start(int64_t loc);

// The same to the other side of a wall, for what the hero wants to do there. Not if
// it's far, and then `flip_journey_failed` says so. It doesn't if a button stops them.
void flip_journey_go_around(int64_t loc);
bool flip_journey_failed(void);

// To where the town ends, and then calls `arrived`. See route.h for `leads_on`.
void flip_journey_leave_town(bool (*leads_on)(int64_t sector), void (*arrived)(void));

bool flip_journey_is_on(void);
void flip_journey_forget(void);

// Each new press, before anything else gets it: the one that sets out isn't one of
// those that stop.
void flip_journey_pressed(void);

// Every frame, whatever is on the screen.
void flip_journey_tick(void);

#endif /* ARCANUM_FLIP_JOURNEY_H_ */
