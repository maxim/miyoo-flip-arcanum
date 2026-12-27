#ifndef ARCANUM_FLIP_ITEMS_H_
#define ARCANUM_FLIP_ITEMS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

#include "flip/page.h"

// Things somebody carries, as a list to read instead of a grid of pictures.

// As many as an inventory has squares.
#define FLIP_ITEM_MAX 960
#define FLIP_ITEM_NAME_LENGTH 100

// What makes two things with the same name differ. Whatever a merchant, a repair
// or a use would treat differently has to be in here.
typedef struct FlipItemState {
    int64_t prototype;

    // `flip_describe_variant`.
    int variant;
    int health;
    int health_most;

    // Charges of magic or of a healing kit, or 0 if it has none that the hero
    // knows of.
    int uses;
    bool stolen;
    bool worn;
} FlipItemState;

FlipItemState flip_item_state(int64_t item_obj);
bool flip_item_is_same(const FlipItemState* a, const FlipItemState* b);

// A row of the list. Things that are all the same share one.
typedef struct FlipItem {
    int64_t obj;
    int count;

    // The one among them that's a favorite, or none.
    int64_t favorite_obj;

    // An object type, in the order the list has them.
    int kind;
    char name[FLIP_ITEM_NAME_LENGTH];

    // How it differs from others of its name in the list, in a word or two.
    // Empty if there are none.
    char difference[32];

    FlipItemState state;
} FlipItem;

// What somebody carries, with the focus on one of the rows.
typedef struct FlipItems {
    FlipItem rows[FLIP_ITEM_MAX];
    int count;
    FlipList list;

    // When the game took away what was in focus, so something else is now.
    Uint64 slipped_ms;

    // What it was filled from: `flip_items_mark`.
    Uint64 mark;
} FlipItems;

// A number that changes with anything somebody carries: what there is, how many,
// in what state, and where. Much cheaper than filling a list.
Uint64 flip_items_mark(int64_t owner_obj);

// Fills in what they carry, sorted by kind and name, and what they wear at the
// start, if that's wanted. `fits` can leave things out. The focus stays on the
// same thing, even if it has another name and place now. Does nothing and returns
// false if nothing has changed since the last time.
bool flip_items_fill(FlipItems* items, int64_t owner_obj, bool worn_too, bool (*fits)(int64_t item_obj));

// The one in focus, or none.
const FlipItem* flip_items_focused(const FlipItems* items);
int64_t flip_items_focused_obj(const FlipItems* items);

void flip_items_step(FlipItems* items, int by);

// Puts the focus on this thing, if it's in the list.
void flip_items_focus(FlipItems* items, int64_t item_obj);

// Whether a press can be meant for what's in focus, as `flip_picker_is_steady`.
bool flip_items_are_steady(const FlipItems* items);

// The player did that themselves, so they know.
void flip_items_settle(FlipItems* items);

// Draws a row: its picture, name and number, and marks.
void flip_item_draw_row(const SDL_Rect* row, const FlipItem* item, SDL_Color color);

// The same with something at the right end, such as a price. It can be "".
void flip_item_draw_row_with(const SDL_Rect* row, const FlipItem* item, SDL_Color color, const char* word);

const char* flip_item_kind_name(int kind);
bool flip_item_is_worn(int64_t item_obj);
bool flip_item_is_favorite(int64_t item_obj);

// What the game's own window doesn't show either, such as what lies on the body
// for a script. Favorites are shown, though they have no place in its grid.
bool flip_item_is_hidden(int64_t item_obj);

// The thing as it looks in the pack, and as large as fits.
void flip_item_picture(const SDL_Rect* rect, int64_t item_obj);

bool flip_item_is_damaged(int64_t item_obj);

// Whether this spell would do anything to it. The engine would cast it anyway.
bool flip_item_needs_spell(int64_t item_obj, int spell);

// Why using it would be wasted on them, such as "Not hurt", or NULL. NULL too if
// the hero doesn't know yet what it does.
const char* flip_item_waste(int64_t item_obj, int64_t obj);

// Where it would be worn, or -1.
int flip_item_place(int64_t item_obj);
const char* flip_item_place_name(int place);

// The same for this wearer: a second ring goes on the other hand.
int flip_item_place_for(int64_t item_obj, int64_t user_obj);

// What it's good for in a few lines: up to this height, next to what's worn in
// its place now.
void flip_item_draw_details(const SDL_Rect* rect, int64_t item_obj, int64_t user_obj);

// Total attack and defence, and how much of each ammunition there is, small. Both
// return where the next thing can be drawn.
int flip_item_draw_totals(int x, int y, int64_t critter_obj);
int flip_item_draw_ammo(int x, int y, int64_t critter_obj);

// The part of a page beneath the list: the name, a word on the right, and what
// it's good for to the hero. `item_obj` can be none.
void flip_item_draw_band(int y, int64_t item_obj, const char* name, const char* word);

// Everything about it as a text.
void flip_item_explain(int64_t item_obj, int64_t user_obj, char* text, size_t size);

// The same to read, for the hero.
void flip_item_open_explanation(int64_t item_obj);

// ----- Doing things. The engine says what's wrong if it can't be done. -----

// Why it can't be put on, or "" if it can. `place` is -1 for where it belongs.
const char* flip_item_wear_blocker(int64_t item_obj, int64_t user_obj, int place);

// Puts it on in this place, or where it belongs if `place` is -1.
bool flip_item_wear(int64_t item_obj, int64_t user_obj, int place);
bool flip_item_take_off(int64_t item_obj);

#endif /* ARCANUM_FLIP_ITEMS_H_ */
