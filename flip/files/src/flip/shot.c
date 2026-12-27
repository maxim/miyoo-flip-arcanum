#include "flip/shot.h"

#include "flip/fight.h"
#include "flip/things.h"
#include "game/ai.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/item.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/portal.h"

// Much further than anyone on the screen could be.
#define LONGEST_WAY 60

// What `anim_target_in_weapon_range_of` still calls a clear line.
#define COVER_MAX 25

bool flip_shot_is_throw(void)
{
    int64_t weapon = item_wield_get(flip_hero(), ITEM_INV_LOC_WEAPON);

    // As the engine decides it, in `intgame_perform_action_on_target`.
    return weapon != OBJ_HANDLE_NULL
        && obj_field_int32_get(weapon, OBJ_F_TYPE) == OBJ_TYPE_WEAPON
        && (obj_field_int32_get(weapon, OBJ_F_WEAPON_FLAGS) & OWF_DEFAULT_THROWS) != 0
        && item_check_remove(weapon) == ITEM_CANNOT_OK;
}

static int weapon_range(void)
{
    int64_t weapon = combat_critter_weapon(flip_hero());

    return weapon != OBJ_HANDLE_NULL ? SDL_max(item_weapon_range(weapon, flip_hero()), 1) : 1;
}

static bool works_now(int64_t target)
{
    const char* trouble;

    if (!flip_shot_is_throw() && !anim_target_in_weapon_range_of(flip_hero(), target)) {
        return false;
    }

    // Rolling the dice for a shot asks for a little more than starting one.
    flip_fight_chance(target, HIT_LOC_TORSO, &trouble);
    return trouble == NULL;
}

static bool works_from(int64_t place, int64_t target)
{
    int64_t blocker;
    int64_t loc = flip_place_of(target);

    return location_dist(place, loc) <= weapon_range()
        && ai_line_of_fire_cost_from(place, 0, 0, loc, &blocker) <= COVER_MAX
        && (blocker == OBJ_HANDLE_NULL || blocker == target);
}

static int points_for_door(int64_t from, int towards)
{
    int64_t hero = flip_hero();
    int64_t door = OBJ_HANDLE_NULL;

    if (!object_traversal_check_blocking_door(hero, from, towards, 0, &door)
        || door == OBJ_HANDLE_NULL
        || portal_is_open(door)) {
        return 0;
    }

    return combat_use_object_cost(hero, door);
}

// Along the way to them, until it works.
static bool find_place(int64_t target, FlipShot* shot)
{
    int8_t way[LONGEST_WAY];
    int64_t place = flip_place_of(flip_hero());
    int length = anim_path_directions(flip_hero(), flip_place_of(target), way, LONGEST_WAY);
    int index;

    for (index = 0; index < length; index++) {
        shot->door_points += points_for_door(place, way[index]);
        if (!location_in_dir(place, way[index], &place)) {
            return false;
        }

        if (works_from(place, target)) {
            shot->place = place;
            shot->steps = index + 1;
            return true;
        }
    }

    return false;
}

void flip_shot_find(int64_t target, FlipShot* shot)
{
    SDL_zerop(shot);

    if (works_now(target)) {
        shot->kind = FLIP_SHOT_NOW;
        return;
    }

    // Nobody walks up before a throw. The engine throws from where the hero is.
    shot->kind = !flip_shot_is_throw() && find_place(target, shot)
        ? FLIP_SHOT_AFTER_WALK
        : FLIP_SHOT_NEVER;
}
