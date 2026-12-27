#ifndef ARCANUM_FLIP_AIMED_H_
#define ARCANUM_FLIP_AIMED_H_

#include <stdbool.h>
#include <stdint.h>

#include "flip/things.h"
#include "game/target.h"

// What the engine waits for a target for, and whom or what it could be used
// on. aim.h is about aiming it.

#define FLIP_MAX_CHOICES (FLIP_MAX_THINGS + 1)

typedef enum FlipAimKind {
    AIM_NOTHING,
    AIM_SPELL,
    AIM_SKILL,
    AIM_ITEM,
    AIM_ORDER,
    AIM_DRAGGED, // from the inventory, which has closed since
    AIM_THROW, // what `flip_aim_throw` got
} FlipAimKind;

// What's being aimed, and what the player should know about it.
typedef struct FlipAimed {
    FlipAimKind kind;
    int64_t item; // that's used or thrown
    int spell; // that it casts, or -1
    int64_t source; // of that spell: the hero, or the item with the magic in it
    int range; // in tiles, or 0 if it doesn't matter
    int points; // once the hero is there
    int energy; // the fatigue it takes from the hero
    bool harms;
    bool is_against; // somebody, although the rules don't count it as harm: Charm
    bool helps; // healing, fatigue, protection: it starts on the hero
    bool on_ground; // it's for a tile, whoever is there, unless a door is chosen
    bool disarms;
    bool gets_up; // first, if the hero lies on the ground. Nobody does to throw
    char verb[24];
    char name[64];
} FlipAimed;

// What's waiting for a target now.
FlipAimKind flip_aimed_kind(void);
void flip_aimed_find(FlipAimed* aim);

// Throwing isn't a mode of the engine's, so we remember what it's about.
void flip_aimed_throw(int64_t item);

bool flip_aimed_is_grenade(int64_t item);

// Whether it's meant for enemies, by the rules or by what it does.
bool flip_aimed_is_for_enemies(const FlipAimed* aim);

// Whether the player would mind it on this one of ours.
bool flip_aimed_is_bad_for_ours(const FlipAimed* aim, int64_t obj);

// Whether it could be used on this, or where the pointer is. The engine may
// take the tile instead of whoever stands on it.
bool flip_aimed_at(const FlipAimed* aim, int64_t obj, TargetDescriptor* descriptor);
bool flip_aimed_at_pointer(const FlipAimed* aim, TargetDescriptor* descriptor);

// Whether nothing is in the way of the spell. If there is, the engine refuses it,
// and a scroll is used up all the same.
bool flip_aimed_is_seen(const FlipAimed* aim, const TargetDescriptor* descriptor);

// What a throw would hit on the way, or OBJ_HANDLE_NULL. It flies no further, and a
// grenade goes off there.
int64_t flip_aimed_in_the_way(const FlipAimed* aim, const TargetDescriptor* descriptor);

// How many steps the hero walks first, or -1 if there's no way.
int flip_aimed_steps(const FlipAimed* aim, const TargetDescriptor* descriptor);

// Why it would be wasted on them, such as "Not hurt", or NULL. The engine uses it up
// all the same.
const char* flip_aimed_waste(const FlipAimed* aim, const TargetDescriptor* descriptor);

// The same for a spell, or the one in an item.
const char* flip_spell_waste(int spell, int64_t obj);

// The fatigue the hero really pays for a spell. Some of what they wear pays a part.
int flip_spell_fatigue(int spell);

// Whether the hero is so tired that this spell would only cost its fatigue, and
// nothing would come of it.
bool flip_spell_fails(int spell);

// Everything on the screen it could be used on, the likeliest first. `choices`
// has room for FLIP_MAX_CHOICES.
int flip_aimed_choices(const FlipAimed* aim, int64_t* choices);

#endif /* ARCANUM_FLIP_AIMED_H_ */
