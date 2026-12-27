#ifndef ARCANUM_FLIP_LOCKS_H_
#define ARCANUM_FLIP_LOCKS_H_

#include <stdbool.h>
#include <stdint.h>

// Doors and chests with a lock, and the hero's lockpicks.

// Whether the lock keeps the hero out: nobody in the party has the key, and it's
// not the door that lets everybody out of the house.
bool flip_lock_bars(int64_t obj);

// Why it won't open, such as "Locked". Empty if nothing speaks against it.
const char* flip_lock_trouble(int64_t obj);

bool flip_is_lockpick(int64_t item);

// The best lockpicks in the pack, or OBJ_HANDLE_NULL.
int64_t flip_lockpicks(void);

// Whether the hero could try to pick this lock.
bool flip_lock_can_be_picked(int64_t obj);

// What the engine takes for a try, once the hero is there.
int flip_lock_price(void);

// As if the player had used the lockpicks on it. A follower who's better at it
// takes over, as always.
void flip_lock_pick(int64_t obj);

#endif /* ARCANUM_FLIP_LOCKS_H_ */
