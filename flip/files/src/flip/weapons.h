#ifndef ARCANUM_FLIP_WEAPONS_H_
#define ARCANUM_FLIP_WEAPONS_H_

#include <stdbool.h>
#include <stdint.h>

// R2. With a gun that's loaded by hand, a tap is about loading it and nothing else:
// whoever only wants to be sure doesn't end up with another weapon, and without the
// action points for it. With any other weapon, it takes the next one from the pack.
void flip_weapon_tap(void);

// Holding R2 always takes the next one.
void flip_next_weapon(void);

// Whether the weapon in hand is such a gun, by the rules the game is played with.
bool flip_weapon_loads_by_hand(void);

// Which weapon would be next, or OBJ_HANDLE_NULL if there's no other.
int64_t flip_weapon_after(void);

void flip_weapons_tick(void);
void flip_weapons_reset(void);

#endif /* ARCANUM_FLIP_WEAPONS_H_ */
