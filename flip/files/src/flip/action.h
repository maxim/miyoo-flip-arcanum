#ifndef ARCANUM_FLIP_ACTION_H_
#define ARCANUM_FLIP_ACTION_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "flip/picker.h"

// Something the character can do: cast a spell, use a skill or an item, change
// weapons, give an order. This knows what it's called and costs, whether it can
// be done now, and how the engine starts it.

typedef enum FlipActionKind {
    FLIP_ACTION_NONE,
    FLIP_ACTION_SPELL, // data: the spell
    FLIP_ACTION_ITEM_SPELL, // data: the spell, thing: the staff
    FLIP_ACTION_END_SPELL, // data: the slot it's kept up in, thing: the spell
    FLIP_ACTION_SKILL, // data: its number in ui/skill_ui.h
    FLIP_ACTION_PICK_LOCKS, // a skill too, but the original only knows the tool for it
    // For these, data is what flip_describe_variant says.
    FLIP_ACTION_ITEM, // thing: what's used
    FLIP_ACTION_THROW, // thing: what's thrown
    FLIP_ACTION_WEAPON, // thing: the weapon, or OBJ_HANDLE_NULL for bare hands
    FLIP_ACTION_AIM, // data: the body part to attack from now on
    FLIP_ACTION_FIGHT, // starts or leaves a fight
    FLIP_ACTION_TURNS, // turn-based or real time
    FLIP_ACTION_RELOAD,
    FLIP_ACTION_ORDER, // data: its number in ui/follower_ui.h, thing: who
} FlipActionKind;

typedef struct FlipAction {
    FlipActionKind kind;
    int data;

    // For an item it's the prototype, not the item: there may be several, and
    // using one up shouldn't be the end of it. For an order it's the follower.
    int64_t thing;
} FlipAction;

FlipAction flip_action_of(const FlipPickerEntry* entry);
bool flip_action_is_same(const FlipAction* a, const FlipAction* b);

// Using, throwing or drawing this item.
FlipAction flip_action_with(FlipActionKind kind, int64_t item);

// The item the character would use, or OBJ_HANDLE_NULL if there's none left.
int64_t flip_action_item(const FlipAction* action);

// Whether it's made to be thrown, such as a grenade.
bool flip_action_throws(int64_t item);

// Adds it to a picker, with everything there is to know about it. Leaves it out
// if the character doesn't have it any more, or if it's in there already.
void flip_action_add(FlipPicker* picker, const FlipAction* action);

// Why the hero can't do anything now, such as someone else's turn. NULL if they
// can.
const char* flip_hero_blocker(void);

// Why it can't be done now. Empty if it can.
void flip_action_blocker(const FlipAction* action, char* reason, size_t size);

// The same for a thing it's about to be used on.
void flip_action_blocker_with(const FlipAction* action, int64_t item, char* reason, size_t size);

// What it takes, such as "4 AP". Empty if it's free.
void flip_action_cost(const FlipAction* action, char* text, size_t size);

// The same for a thing it's about to be used on.
void flip_action_cost_with(const FlipAction* action, int64_t item, char* text, size_t size);

void flip_action_explain(const FlipAction* action, char* text, size_t size);

// Does it the engine's way, which may ask for a target next. Close your panel
// first.
void flip_action_start(const FlipAction* action);

// ----- What was done last -----

#define FLIP_MAX_RECENT 8

// The most recent one comes first. Returns false if there aren't that many.
bool flip_action_recent(int index, FlipAction* action);
void flip_action_forget_recent(void);

// ----- Favorites: the engine's own hotkeys -----

#define FLIP_MAX_FAVORITES 10

// What this item would be as one: something to throw, to draw or to use.
FlipAction flip_favorite_of(int64_t item);

// What's in one of the places, if anything is.
bool flip_favorite(int index, FlipAction* action);
bool flip_favorite_is(const FlipAction* action);

// Whether this kind of thing can be one.
bool flip_favorite_can_be(const FlipAction* action);

// Makes it a favorite, or takes it off.
void flip_favorite_toggle(const FlipAction* action);

// Another game begins.
void flip_favorites_reset(void);

#endif /* ARCANUM_FLIP_ACTION_H_ */
