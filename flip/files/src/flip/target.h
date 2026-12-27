#ifndef ARCANUM_FLIP_TARGET_H_
#define ARCANUM_FLIP_TARGET_H_

#include <stdbool.h>
#include <stdint.h>

// What A would act on right now, and how to move that on. The world keeps it
// up to date, so panels can ask at any time.

typedef enum FlipVerb {
    FLIP_VERB_NONE,
    FLIP_VERB_ATTACK,
    FLIP_VERB_TALK,
    FLIP_VERB_OPEN,
    FLIP_VERB_CLOSE,
    FLIP_VERB_CLIMB, // through a window
    FLIP_VERB_SEARCH, // containers and bodies
    FLIP_VERB_TAKE,
    FLIP_VERB_USE,
    FLIP_VERB_SLEEP,
    FLIP_VERB_LOOK, // at a grave or a shrine with something written on it
    FLIP_VERB_ENTER, // stairs and other ways to another place
    FLIP_VERB_PICK, // a lock
    FLIP_VERB_BASH, // the same, with the weapon in hand
} FlipVerb;

typedef struct FlipTarget {
    int64_t obj; // OBJ_HANDLE_NULL for FLIP_VERB_ENTER, which is only a place
    int64_t loc;
    FlipVerb verb;
    bool enemy;
    bool seen; // no wall or door hides them from the hero
    bool buried; // under something solid, so nobody can take it
    int distance; // from the hero, in tiles
    char name[64]; // as the game calls it, such as "Wolf"
} FlipTarget;

// NULL when there's nothing, or when it's gone since. `verb` is what A does to
// it. A spell or an item may be usable on it all the same, which only the
// engine can say.
const FlipTarget* flip_target(void);

// The next or previous one, from near to far, enemies first in a fight. It
// stays the target until it's gone, or the player moves on.
void flip_target_next(int step);

// As if `flip_target_next` hadn't been called: L1 moves on at once, and turns
// out to be held only later.
void flip_target_undo_next(void);

// The next one to the left (-1) or right (1) on the screen.
void flip_target_beside(int direction);

// Makes this the target, if the player can see it.
bool flip_target_pick(int64_t obj);

// Marks this one while something is aimed at it. The player didn't pick it, so the
// next thing to be aimed starts where it makes sense.
void flip_target_show(int64_t obj);

// Whether A would attack somebody who isn't an enemy.
bool flip_is_bystander(const FlipTarget* target);

// Does what A does.
void flip_target_act(void);

const char* flip_verb_name(FlipVerb verb);

// ----- For the world and the tests -----

void flip_target_tick(float seconds);

// While somebody else decides what's marked, or nothing should be.
void flip_target_hide(void);

// Forgets everything, for another place or another game.
void flip_target_reset(void);

// Whether A was pressed and the hero hasn't got to it yet.
bool flip_target_is_waiting(void);

// Whether the player chose this one, or only happens to be near it.
bool flip_target_was_picked(void);

void flip_target_stop_waiting(void);

// In the frame in which the hero gets to something with nothing in it.
bool flip_target_found_nothing(void);

// A fight begins: A is for the nearest enemy now, at once, and nothing else that
// was picked before.
void flip_target_fight_begins(void);

// Everything A could be pointed at now, counted from 0. NULL after the last.
const FlipTarget* flip_target_at(int index);

// B: forgets what was asked for and what was picked.
void flip_target_let_go(void);

#endif /* ARCANUM_FLIP_TARGET_H_ */
