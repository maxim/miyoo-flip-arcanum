#ifndef ARCANUM_FLIP_FIGHT_H_
#define ARCANUM_FLIP_FIGHT_H_

#include <stdbool.h>
#include <stdint.h>

#include "flip/target.h"

// Fights in turns: whose turn it is, what the action points allow, and what
// everything costs. All numbers are the engine's own.

// The hero has the weapon drawn, in turns or not.
bool flip_in_combat(void);

// In turns, and whether this one is the hero's.
bool flip_fight_is_on(void);
bool flip_fight_is_our_turn(void);

// Whether action points mean anything now: in turns, or in a fight in real time whose
// pace is set by them. Otherwise nobody needs to know them.
bool flip_fight_counts_points(void);

// Whoever has their turn, or OBJ_HANDLE_NULL while nobody the player could see
// does anything. When the engine moves several at once, it's one of them.
int64_t flip_fight_actor(void);

// To be called once a frame.
void flip_fight_find_actor(void);

// Whether the weapon may go away now.
bool flip_fight_can_leave(void);

// The hero's action points left in this turn, and at its start.
int flip_fight_points(void);
int flip_fight_points_at_start(void);

// What a step to the next tile costs now. In turns the hero runs whenever they
// can, because a step then costs half as much. Someone who sneaks only looks as if
// they walked: the engine charges them for running too.
int flip_fight_step_cost(void);

// What getting up costs a hero who lies on the ground. Whatever they do next
// starts with that, except for loading and throwing.
int flip_fight_get_up_price(void);

// How many tiles the points still last for.
int flip_fight_steps_left(void);

typedef struct FlipPrice {
    int points; // for all of it, with the way there
    int left; // afterwards
    int more; // how often it could be done again from there
    int chance; // to hit, in percent, or -1
    int steps; // on the way there
    bool walks_closer; // because the shot only works from there
    int64_t place; // where that is
    bool gets_up; // first, from the ground
    bool can_pay;
    int fatigue; // what's paid with fatigue for the last missing point
    const char* trouble; // why it won't work, or NULL
    bool no_way; // from here to them, or to where the weapon would work
} FlipPrice;

// What A would do and cost now. False if nobody counts action points now, or
// there's nothing to do. Then only `chance`, `walks_closer` and `trouble` say
// something, about an attack.
bool flip_fight_price(const FlipTarget* target, FlipPrice* price);

// What's paid with fatigue for the last missing point, if this many are needed.
int flip_fight_missing_fatigue(int points);

// Why A won't do it for this price, or NULL.
const char* flip_fight_refusal(const FlipPrice* price);

// The chance to hit this with the weapon in hand, aimed at a body part.
int flip_fight_chance(int64_t obj, int part, const char** trouble);

// The same for throwing this at somebody, or at a tile if `obj` is OBJ_HANDLE_NULL.
int flip_fight_throw_chance(int64_t item, int64_t obj, int64_t loc);

// Whether the weapon in hand can be aimed at a body part at all.
bool flip_fight_has_parts(void);

// The body part A aims at: HIT_LOC_TORSO means wherever it hits.
int flip_fight_part(void);
void flip_fight_aim_at(int part);
void flip_fight_aim_step(int step); // -1 is up the body
const char* flip_fight_part_name(int part);

// Y: as soon as the hero has finished what they're doing.
void flip_fight_end_turn(void);

// Whether the next blow could knock the hero out: they drop as soon as their fatigue
// runs out, and then nobody defends them.
bool flip_fight_is_tired(void);

// Why the hero can't do anything now, or NULL: "You're stunned". Then neither can the
// player, except for ending the turn.
const char* flip_hero_trouble(void);

// Whether someone is doing something, and not just standing there.
bool flip_is_busy(int64_t obj);

// The gun has to be loaded, or cleared, before A can attack.
bool flip_fight_must_reload(void);

void flip_fight_tick(float seconds);
void flip_fight_reset(void);

// Shows the tiles the hero can still get to, for a moment.
void flip_fight_show_reach(void);
void flip_fight_draw_reach(void);
int flip_fight_reach_count(void);

#endif /* ARCANUM_FLIP_FIGHT_H_ */
