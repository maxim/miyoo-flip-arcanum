#ifndef ARCANUM_FLIP_THINGS_H_
#define ARCANUM_FLIP_THINGS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

// Who and what is around the hero, as far as the player can see it.

typedef struct FlipThing {
    int64_t obj;
    int64_t loc;
    int type; // OBJ_TYPE_...
    SDL_FPoint feet; // in the game's picture
    int distance; // from the hero, in tiles
} FlipThing;

// As many as we ever look at. There are never this many on one screen.
#define FLIP_MAX_THINGS 160

// The hero, or OBJ_HANDLE_NULL when there's no game.
int64_t flip_hero(void);
int64_t flip_place_of(int64_t obj);

// Everything around that isn't just part of the scenery, nearest first: what's
// on the screen, and what would be if the camera moved over a bit. Returns how
// many. The hero isn't one of them.
int flip_things_around(FlipThing* things, int max);

bool flip_is_on_screen(SDL_FPoint point);

// Whether the player can see this: it's drawn, not hidden from the hero, and
// not under a roof.
bool flip_thing_is_seen(int64_t obj);

// Whether a chest, a heap or a rock stands on this tile, so nobody else can.
bool flip_is_taken_up(int64_t loc);

// The name the game shows for it, such as "Wolf" or "Door".
void flip_thing_name(int64_t obj, char* name, size_t size);

// Some of the game's names end with a space.
void flip_trim_end(char* text);

bool flip_is_critter(int64_t obj);

// The hero's own people.
bool flip_is_ours(int64_t obj);

// Someone who fights us, or would as soon as they see us.
bool flip_is_enemy(int64_t obj);

// Only those who already do.
bool flip_fights_us(int64_t npc);

// Whether a wall or a closed door is between them and the hero.
bool flip_is_behind_wall(int64_t obj);

// Someone in the next room or behind the rocks, who can't be picked. In a fight,
// an enemy around the corner still can.
bool flip_is_out_of_reach(int64_t obj);

// Whether there's anything to take from this body or chest.
bool flip_has_loot(int64_t obj);

// Whether something happens when this is used: a lever, a bed, a sign.
bool flip_is_usable_scenery(int64_t obj);

// Scenery with something to read, such as a grave. The original shows it when the mouse
// is on it.
bool flip_is_readable_scenery(int64_t obj);

// Whether a script of this kind (SAP_...) is attached to it.
bool flip_has_script(int64_t obj, int attachment);

// The middle of a tile, in the game's picture.
SDL_FPoint flip_tile_middle(int64_t loc);

// Where something stands right now, even between two tiles.
SDL_FPoint flip_feet_of(int64_t obj);

#endif /* ARCANUM_FLIP_THINGS_H_ */
