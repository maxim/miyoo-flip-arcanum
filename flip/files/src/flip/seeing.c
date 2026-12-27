#include "flip/seeing.h"

#include <tig/tig.h>

#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/hidden.h"
#include "flip/layer.h"
#include "flip/target.h"
#include "flip/things.h"
#include "game/critter.h"
#include "game/gamelib.h"
#include "game/light.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/tile.h"

// How bright the engine's light is, of 255: from here on it's day, and from here
// down it can't get darker.
#define DAY 170.0f
#define NIGHT 50.0f

// The lift in full darkness.
#define MOST_LIFT 1.6f

// Changes take this long, so walking out of a cave isn't a flash.
#define LIFT_SECONDS 0.6f
#define MARK_SECONDS 0.25f

// Somebody this near could be taken for the hero.
#define NEAR_TILES 3
#define DARK_ENOUGH 0.35f

// Quiet, and unlike the rings of the target, which are green, yellow or red.
#define RING_RED 185.0f
#define RING_GREEN 165.0f
#define RING_BLUE 130.0f

// From the middle of a door's tile to the ground in front of it.
#define DOOR_STEP_X 40
#define DOOR_STEP_Y 20

static float lift;
static bool starts = true;

typedef struct Ring {
    int64_t obj;
    float strength;
    TigRect place; // where it's drawn now, on the screen
} Ring;

// One for the hero, and one for the plant, the chest or the door the player chose with
// L1. The engine puts a ring under people, but many things look the same.
static Ring hero_ring;
static Ring thing_ring;

static float darkness_of(int64_t loc)
{
    bool indoors = tig_art_tile_id_type_get(tile_art_id_at(loc)) == 0;
    tig_color_t color = indoors ? light_get_indoor_color() : light_get_outdoor_color();
    float light = (float)(uint8_t)tig_color_rgb_to_grayscale(color);

    return SDL_clamp((DAY - light) / (DAY - NIGHT), 0.0f, 1.0f);
}

float flip_darkness(void)
{
    int64_t hero = flip_hero();

    return hero != OBJ_HANDLE_NULL ? darkness_of(flip_place_of(hero)) : 0.0f;
}

static bool is_somebody_near(void)
{
    const FlipTarget* target;
    int index;

    for (index = 0; (target = flip_target_at(index)) != NULL; index++) {
        if (target->distance > NEAR_TILES) {
            return false;
        }
        if (flip_is_critter(target->obj) && !critter_is_dead(target->obj)) {
            return true;
        }
    }

    return false;
}

static bool is_hard_to_tell(void)
{
    int64_t hero = flip_hero();

    // In turns the engine marks whose turn it is.
    if (hero == OBJ_HANDLE_NULL || critter_is_dead(hero) || flip_fight_is_on()) {
        return false;
    }

    return flip_in_combat()
        || flip_darkness() > DARK_ENOUGH
        || flip_is_hidden_from_view(hero)
        || is_somebody_near();
}

static float approach(float now, float wanted, float step)
{
    return now < wanted ? SDL_min(now + step, wanted) : SDL_max(now - step, wanted);
}

// The thing the player chose, or OBJ_HANDLE_NULL.
static int64_t chosen_thing(void)
{
    const FlipTarget* target = flip_target();

    if (target == NULL || target->obj == OBJ_HANDLE_NULL || !flip_target_was_picked()
        || flip_layer_scene()->view != FLIP_VIEW_WORLD) {
        return OBJ_HANDLE_NULL;
    }

    return !flip_is_critter(target->obj) || critter_is_dead(target->obj) ? target->obj : OBJ_HANDLE_NULL;
}

static TigRect place_of(int64_t obj)
{
    SDL_Point glide;
    TigRect place = { 0 };

    if (obj != OBJ_HANDLE_NULL && obj_handle_is_valid(obj)) {
        glide = flip_glide_offset(obj);
        object_mark_rect(obj, &place);
        place.x += glide.x;
        place.y += glide.y;
    }

    return place;
}

// The ring walks along. Where it was and where it is now are drawn again, and nothing
// as long as it stays the same.
static void show_ring(Ring* ring, int64_t obj, float strength)
{
    Ring now = { obj, strength, strength > 0.0f ? place_of(obj) : (TigRect) { 0 } };

    if (now.strength != ring->strength || SDL_memcmp(&(now.place), &(ring->place), sizeof(now.place)) != 0) {
        gamelib_invalidate_rect(&(ring->place));
        gamelib_invalidate_rect(&(now.place));
    }
    *ring = now;
}

void flip_seeing_tick(float seconds)
{
    float wanted_lift = MOST_LIFT * flip_darkness();
    float wanted_mark = is_hard_to_tell() ? 1.0f : 0.0f;
    float mark = hero_ring.strength;
    int64_t thing = chosen_thing();

    lift = starts ? wanted_lift : approach(lift, wanted_lift, MOST_LIFT * seconds / LIFT_SECONDS);
    mark = starts ? wanted_mark : approach(mark, wanted_mark, seconds / MARK_SECONDS);
    starts = false;

    show_ring(&hero_ring, flip_hero(), flip_hero() != OBJ_HANDLE_NULL ? mark : 0.0f);
    show_ring(&thing_ring, thing, thing != OBJ_HANDLE_NULL ? 1.0f : 0.0f);
}

float flip_lift(void)
{
    return flip_layer_scene()->view == FLIP_VIEW_WORLD ? lift : 0.0f;
}

float flip_mark_strength(void)
{
    return hero_ring.strength;
}

void flip_seeing_reset(void)
{
    starts = true;
}

// ----- For the engine -----

bool flip_mark(int index, int64_t* obj, tig_color_t* color)
{
    const Ring* rings[] = { &hero_ring, &thing_ring };
    size_t at;

    for (at = 0; at < SDL_arraysize(rings); at++) {
        float strength = rings[at]->strength;

        if (strength > 0.0f && obj_handle_is_valid(rings[at]->obj) && index-- == 0) {
            *obj = rings[at]->obj;
            *color = tig_color_make((int)(RING_RED * strength), (int)(RING_GREEN * strength), (int)(RING_BLUE * strength));
            return true;
        }
    }

    return false;
}

SDL_Point flip_mark_shift(int64_t obj)
{
    int rotation;

    if (obj_field_int32_get(obj, OBJ_F_TYPE) != OBJ_TYPE_PORTAL) {
        return (SDL_Point) { 0, 0 };
    }

    // A door has a front and a back, and both walls that can be seen have the ground
    // before them further down on the screen: to the right of one, to the left of the
    // other.
    rotation = tig_art_id_rotation_get(obj_field_int32_get(obj, OBJ_F_CURRENT_AID));
    return rotation % 4 == 3 ? (SDL_Point) { DOOR_STEP_X, DOOR_STEP_Y } : (SDL_Point) { -DOOR_STEP_X, DOOR_STEP_Y };
}
