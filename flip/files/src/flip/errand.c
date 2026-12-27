#include "flip/errand.h"

#include <stdio.h>

#include "flip/fight.h"
#include "flip/glide.h"
#include "flip/journey.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/still.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/ai.h"
#include "game/anim.h"
#include "game/anim_private.h"
#include "game/critter.h"
#include "game/location.h"
#include "game/map.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/portal.h"
#include "game/tile.h"

// The hero hasn't moved for this long. While the engine means to go on by itself, it
// gets a little more time.
#define IDLE_SECONDS 0.25f
#define WAITING_SECONDS 0.5f

// One long frame isn't enough to say so.
#define STILL_FRAMES 4

// For what we didn't start ourselves. Walking with the stick and by the map look
// after themselves, and sooner.
#define STUCK_SECONDS 1.5f

// How long followers get to make room.
#define ROOM_SECONDS 2.5f

// The hero can do things from this far away, in tiles.
#define REACH 1
#define REACH_OF_USING 2

// What couldn't be reached is forgotten once the hero is somewhere else, or after a
// while: somebody may have been in the way.
#define MAX_FAILED 8
#define FAILED_TILES 4
#define FAILED_MS 20000

static FlipTarget errand;
static bool is_on;
static int map;
static bool began_in_fight;

static float room_for; // how much longer followers are asked
static bool tried_side;
static bool goes_around; // by a way that's too long for the engine

// Where the hero goes first, to do it from there, or 0.
static int64_t side;

// How long nothing has moved.
static SDL_Point last_point;
static float still_for;
static int still_frames;

typedef struct Failed {
    int64_t obj;
    int64_t loc;
    int64_t from;
    Uint64 at;
} Failed;

static Failed failed[MAX_FAILED];
static int failed_next;

// ----- What couldn't be reached -----

void flip_errand_remember(const FlipTarget* target)
{
    failed[failed_next] = (Failed) { target->obj, target->loc, flip_place_of(flip_hero()), SDL_GetTicks() };
    failed_next = (failed_next + 1) % MAX_FAILED;
}

bool flip_errand_failed(int64_t obj)
{
    int index;

    for (index = 0; index < MAX_FAILED; index++) {
        const Failed* one = &(failed[index]);

        if (one->obj == obj
            && obj != OBJ_HANDLE_NULL
            && SDL_GetTicks() - one->at < FAILED_MS
            && flip_place_of(obj) == one->loc
            && location_dist(flip_place_of(flip_hero()), one->from) < FAILED_TILES) {
            return true;
        }
    }

    return false;
}

void flip_errand_fail(const FlipTarget* target)
{
    char text[128];

    if (flip_is_critter(target->obj) && !critter_is_dead(target->obj)) {
        snprintf(text, sizeof(text), "There's no way to %s.", target->name);
    } else {
        snprintf(text, sizeof(text), "You can't get to that.");
    }

    flip_notice_add(flip_color_gold, text);
    flip_errand_remember(target);
    flip_errand_forget();
}

// ----- Where it can be done -----

static int reach_of(const FlipTarget* target)
{
    switch (target->verb) {
    case FLIP_VERB_TAKE:
    case FLIP_VERB_ENTER:
        return 0;
    case FLIP_VERB_TALK:
        return ai_max_dialog_distance(flip_hero()) - 1;
    case FLIP_VERB_OPEN:
    case FLIP_VERB_CLOSE:
    case FLIP_VERB_USE:
    case FLIP_VERB_SLEEP:
        return REACH_OF_USING;
    default:
        return REACH;
    }
}

// The same question the engine asks. Around the corner of a wall is near, but not
// near enough.
static bool can_do_from(int64_t place)
{
    if (location_dist(place, errand.loc) > reach_of(&errand)) {
        return false;
    }

    switch (errand.verb) {
    case FLIP_VERB_TAKE:
    case FLIP_VERB_ENTER:
    case FLIP_VERB_TALK:
    case FLIP_VERB_CLIMB:
        return true;
    default:
        return anim_is_open_to(flip_hero(), place, errand.obj);
    }
}

static bool is_free(int64_t place)
{
    ObjectList people;
    ObjectNode* node;
    bool free = !tile_is_blocking(place, false) && !flip_is_taken_up(place);

    object_list_location(place, OBJ_TM_CRITTER, &people);
    for (node = people.head; node != NULL && free; node = node->next) {
        free = critter_is_dead(node->obj);
    }
    object_list_destroy(&people);

    return free;
}

// The nearest place around it that the hero can walk to, or 0.
static int64_t find_side(void)
{
    int64_t hero = flip_hero();
    int64_t here = flip_place_of(hero);
    int64_t nearest = 0;
    int64_t other = 0; // only the long way around gets there, if anything does
    int steps = 0;
    int dx;
    int dy;

    for (dy = -REACH; dy <= REACH; dy++) {
        for (dx = -REACH; dx <= REACH; dx++) {
            int64_t place = LOCATION_MAKE(LOCATION_GET_X(errand.loc) + dx, LOCATION_GET_Y(errand.loc) + dy);
            int way;

            if (place == here || !is_free(place) || !can_do_from(place)) {
                continue;
            }

            way = anim_path_length_to_tile(hero, place);
            if (way > 0 && (nearest == 0 || way < steps)) {
                nearest = place;
                steps = way;
            }
            if (other == 0 || location_dist(here, place) < location_dist(here, other)) {
                other = place;
            }
        }
    }

    goes_around = nearest == 0 && other != 0;
    return goes_around ? other : nearest;
}

static bool go_to_side(void)
{
    if (side == 0) {
        return false;
    }
    if (goes_around) {
        flip_journey_go_around(side);
        return true;
    }

    return anim_goal_run_to_tile(flip_hero(), side);
}

// ----- Whether the hero gets anywhere -----

static void stand_still_from_now(void)
{
    last_point = flip_map_point_of(flip_hero());
    still_for = 0.0f;
    still_frames = 0;
}

static void watch(float seconds)
{
    SDL_Point point = flip_map_point_of(flip_hero());

    if (point.x != last_point.x || point.y != last_point.y) {
        stand_still_from_now();
        return;
    }

    still_for += seconds;
    still_frames++;
}

static bool is_walking_goal(int goal)
{
    switch (goal) {
    case AG_MOVE_TO_TILE:
    case AG_RUN_TO_TILE:
    case AG_ATTEMPT_MOVE:
    case AG_MOVE_TO_PAUSE:
    case AG_MOVE_NEAR_TILE:
    case AG_MOVE_NEAR_OBJ:
    case AG_RUN_NEAR_TILE:
    case AG_RUN_NEAR_OBJ:
    case AG_ATTEMPT_MOVE_NEAR:
    case AG_MOVE_NEAR_OBJ_COMBAT:
    case AG_ATTEMPT_MOVE_NEAR_COMBAT:
        return true;
    default:
        return false;
    }
}

// The engine means the hero to walk. Picking a lock or casting a spell takes a while
// on the spot, and that's all right.
static bool is_to_walk(void)
{
    int64_t hero = flip_hero();
    int index;

    for (index = 0; index < anim_run_info_high_water; index++) {
        const AnimRunInfo* run = &(anim_run_info[index]);

        if ((run->flags & 0x1) != 0
            && run->current_goal >= 0
            && run->anim_obj == hero
            && is_walking_goal(run->goals[run->current_goal].type)) {
            return true;
        }
    }

    return false;
}

static bool stands_still(void)
{
    if (still_frames < STILL_FRAMES) {
        return false;
    }

    return flip_is_busy(flip_hero())
        ? still_for >= WAITING_SECONDS && is_to_walk()
        : still_for >= IDLE_SECONDS;
}

// A blow takes as long as it takes, and the next one follows by itself.
static bool is_blow(const FlipTarget* target)
{
    return target->verb == FLIP_VERB_ATTACK || target->verb == FLIP_VERB_BASH;
}

// Such as a fight with somebody across the water, or a spell on them.
static void end_what_is_stuck(void)
{
    if (still_for < STUCK_SECONDS || still_frames < STILL_FRAMES || !is_to_walk()
        || flip_is_walking() || flip_journey_is_on() || !critter_is_active(flip_hero())) {
        return;
    }

    flip_hero_stop();
    stand_still_from_now();
    if (flip_in_combat() && is_blow(&errand) && obj_handle_is_valid(errand.obj)) {
        flip_errand_fail(&errand);
    } else {
        flip_notice_add(flip_color_gold, "Something is in your way.");
    }
}

// ----- The errand itself -----

void flip_errand_begin(const FlipTarget* target)
{
    errand = *target;
    is_on = !is_blow(target) && target->verb != FLIP_VERB_LOOK;
    map = map_current_map();
    began_in_fight = flip_in_combat();
    side = 0;
    goes_around = false;
    tried_side = false;
    room_for = ROOM_SECONDS;
    stand_still_from_now();
}

void flip_errand_forget(void)
{
    is_on = false;
    errand.verb = FLIP_VERB_NONE;
    side = 0;
    goes_around = false;
}

// Taken, or gone from the world. A way to another place is no object. Nothing else may
// be asked about what's gone.
static bool is_gone(void)
{
    return errand.obj != OBJ_HANDLE_NULL
        && (!obj_handle_is_valid(errand.obj)
            || (obj_field_int32_get(errand.obj, OBJ_F_FLAGS) & (OF_DESTROYED | OF_OFF | OF_INVENTORY)) != 0);
}

// What the hero set out for isn't there any more, or a fight has begun since.
static bool makes_no_sense(void)
{
    return map_current_map() != map
        || is_gone()
        || (flip_in_combat() && !began_in_fight);
}

// The engine goes after somebody who walks away.
static bool has_moved(void)
{
    return errand.obj != OBJ_HANDLE_NULL && flip_place_of(errand.obj) != errand.loc;
}

// A door has no other side to try once it has opened or shut.
static bool has_turned(void)
{
    switch (errand.verb) {
    case FLIP_VERB_OPEN:
        return portal_is_open(errand.obj);
    case FLIP_VERB_CLOSE:
        return !portal_is_open(errand.obj);
    default:
        return false;
    }
}

static bool is_over(void)
{
    return has_moved() || has_turned() || !critter_is_active(flip_hero());
}

// Another side of it first, as that takes nobody's help.
static const FlipTarget* try_again(void)
{
    if (side == 0 && !tried_side) {
        tried_side = true;
        side = find_side();
        if (go_to_side()) {
            stand_still_from_now();
            return NULL;
        }
    }

    side = 0;
    stand_still_from_now();
    flip_hero_stop();
    if (room_for > 0.0f && flip_walk_ask_room(errand.loc)) {
        return &errand;
    }

    flip_errand_fail(&errand);
    return NULL;
}

// On the way to another side of it, only the errand moves the hero.
static void call_off(void)
{
    if (side != 0) {
        flip_hero_stop();
        flip_journey_forget();
    }
    flip_errand_forget();
}

// A button or somebody who attacks ends the walk, and with it what it was for.
static void see_how_it_ended(void)
{
    if (flip_place_of(flip_hero()) == side) {
        goes_around = false;
        return;
    }

    if (flip_journey_failed()) {
        flip_errand_remember(&errand);
    }
    flip_errand_forget();
}

const FlipTarget* flip_errand_tick(float seconds)
{
    // Nobody gets anywhere while the world waits, and nothing is in their way.
    if (flip_is_still()) {
        return NULL;
    }

    watch(seconds);

    // In turns, `stall.c` looks after that.
    if (flip_fight_is_on()) {
        flip_errand_forget();
        return NULL;
    }
    if (!is_on) {
        end_what_is_stuck();
        return NULL;
    }
    if (makes_no_sense()) {
        call_off();
        return NULL;
    }

    if (goes_around) {
        if (flip_journey_is_on()) {
            return NULL;
        }
        see_how_it_ended();
        if (!is_on) {
            return NULL;
        }
    }

    room_for -= seconds;
    if (side != 0 && flip_place_of(flip_hero()) == side && !flip_is_busy(flip_hero())) {
        side = 0;
        stand_still_from_now();
        return &errand;
    }

    if (side == 0 && is_over()) {
        flip_errand_forget();
        return NULL;
    }
    if (!stands_still()) {
        return NULL;
    }

    // Only now, since the engine doesn't stop at the first place that would do. It can
    // go on to one where the corner of a wall is in between.
    if (side == 0 && can_do_from(flip_place_of(flip_hero()))) {
        flip_errand_forget();
        return NULL;
    }

    return try_again();
}
