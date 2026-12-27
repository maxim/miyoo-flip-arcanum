#include "flip/stall.h"

#include <string.h>

#include "flip/aim.h"
#include "flip/fight.h"
#include "flip/grounds.h"
#include "flip/still.h"
#include "flip/things.h"
#include "game/anim.h"
#include "game/anim_private.h"
#include "game/combat.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"

// Nobody has done as much as lift a finger for this long.
#define STILL_SECONDS 4.0f

// They do, but on the spot, and it costs nobody anything. Picking a lock takes ten
// seconds, and nothing takes longer.
#define ON_THE_SPOT_SECONDS 20.0f

#define MOST_WATCHED 64

// What somebody with an action under way looked like when we last saw them.
typedef struct Watched {
    int64_t obj;
    int64_t loc;
    int offset_x;
    int offset_y;
    tig_art_id_t picture;
} Watched;

static Watched watched[MOST_WATCHED];
static int watched_count;

// Whose turn it was, and the points they had left.
static int64_t owner;
static int points;

static float same_picture_for;
static float same_place_for;

void flip_stall_reset(void)
{
    watched_count = 0;
    owner = OBJ_HANDLE_NULL;
    same_picture_for = 0.0f;
    same_place_for = 0.0f;
}

// Fountains and torches go on for ever, and nobody waits for them.
static bool is_under_way(AnimRunInfo* run)
{
    return (run->flags & 0x1) != 0
        && run->current_goal >= 0
        && run->goals[0].type != AG_ANIM_FIDGET
        && obj_handle_is_valid(run->anim_obj)
        && !anim_goal_is_endless(run);
}

// ----- Whether anything moves -----

// Pages stop the fight or not, but never for long enough to matter. A conversation or
// a question may take as long as it likes.
static bool is_watching(void)
{
    const FlipLayer* ground = flip_layer_ground();

    return flip_fight_is_on()
        && !flip_is_still()
        && (ground == &flip_world_layer || ground == &flip_aim_layer);
}

// The hero stands there with points left, and it's the player who thinks.
static bool waits_for_player(void)
{
    return flip_fight_is_our_turn() && flip_fight_points() > 0 && !flip_is_busy(flip_hero());
}

static Watched look_at(int64_t obj)
{
    Watched now = { 0 };

    now.obj = obj;
    now.loc = obj_field_int64_get(obj, OBJ_F_LOCATION);
    now.offset_x = obj_field_int32_get(obj, OBJ_F_OFFSET_X);
    now.offset_y = obj_field_int32_get(obj, OBJ_F_OFFSET_Y);
    now.picture = obj_field_int32_get(obj, OBJ_F_CURRENT_AID);
    return now;
}

static Watched* find_watched(int64_t obj)
{
    int index;

    for (index = 0; index < watched_count; index++) {
        if (watched[index].obj == obj) {
            return &(watched[index]);
        }
    }

    return NULL;
}

// Whoever is new counts as something that moves. They're remembered when their action
// is gone, because one that's tried again and again comes and goes.
static void compare(int64_t obj)
{
    Watched now = look_at(obj);
    Watched* before = find_watched(obj);

    if (before == NULL) {
        same_picture_for = 0.0f;
        same_place_for = 0.0f;
        if (watched_count < MOST_WATCHED) {
            watched[watched_count++] = now;
        }
        return;
    }

    if (now.loc != before->loc || now.offset_x != before->offset_x || now.offset_y != before->offset_y) {
        same_picture_for = 0.0f;
        same_place_for = 0.0f;
    } else if (now.picture != before->picture) {
        same_picture_for = 0.0f;
    }
    *before = now;
}

static void watch(float seconds)
{
    int64_t owner_now = combat_turn_based_whos_turn_get();
    int points_now = combat_action_points_get();
    int index;

    same_picture_for += seconds;
    same_place_for += seconds;
    if (owner_now != owner || points_now != points) {
        flip_stall_reset();
        owner = owner_now;
        points = points_now;
    }

    for (index = 0; index < anim_run_info_high_water; index++) {
        if (is_under_way(&(anim_run_info[index]))) {
            compare(anim_run_info[index].anim_obj);
        }
    }
}

// ----- Going on -----

static void write_down(void)
{
    char name[64] = "nobody";
    int index;

    if (owner != OBJ_HANDLE_NULL && obj_handle_is_valid(owner)) {
        flip_thing_name(owner, name, sizeof(name));
    }
    tig_debug_printf("Flip: the fight hung for %.0f seconds in the turn of %s, with %d action points left\n",
        same_place_for, name, points);

    for (index = 0; index < anim_run_info_high_water; index++) {
        AnimRunInfo* run = &(anim_run_info[index]);

        if (is_under_way(run)) {
            flip_thing_name(run->anim_obj, name, sizeof(name));
            tig_debug_printf("Flip: under way was %s of %s, slot %d, goal %d, state %d, flags %x\n",
                anim_goal_names[run->goals[run->current_goal].type], name,
                index, run->current_goal, run->current_state, run->flags);
        }
    }
}

// Those of a group that acts together each have a turn to end.
static void end_turns(void)
{
    static int64_t others[ANIM_RUN_INFO_COUNT];
    int64_t hero = flip_hero();
    int count = 0;
    int index;

    for (index = 0; index < anim_run_info_high_water; index++) {
        AnimRunInfo* run = &(anim_run_info[index]);

        // A door that waits until nobody's in the way holds up nobody.
        if (!is_under_way(run) || run->goals[0].type == AG_PEND_CLOSING_DOOR) {
            continue;
        }

        if (run->anim_obj != hero && combat_turn_based_is_acting(run->anim_obj)) {
            others[count++] = run->anim_obj;
        }
        anim_interrupt(&(run->id), PRIORITY_HIGHEST);
    }

    for (index = 0; index < count; index++) {
        if (obj_handle_is_valid(others[index]) && combat_turn_based_is_acting(others[index])) {
            combat_turn_based_end_critter_turn(others[index]);
        }
    }

    // The hero is free again, and keeps the points they have. With none left it's over,
    // as it is for somebody who had nothing under way at all.
    if (flip_fight_is_on()
        && combat_turn_based_whos_turn_get() == owner
        && (owner != hero || combat_action_points_get() <= 0)) {
        combat_turn_based_end_critter_turn(owner);
    }
}

void flip_stall_tick(float seconds)
{
    if (!is_watching() || waits_for_player()) {
        flip_stall_reset();
        return;
    }

    watch(seconds);
    if (same_picture_for >= STILL_SECONDS || same_place_for >= ON_THE_SPOT_SECONDS) {
        write_down();
        end_turns();
        flip_stall_reset();
    }
}

// ----- For play-tests -----

void flip_stall_tell(FILE* stream)
{
    int index;

    fprintf(stream, "still=%.1f place=%.1f\n", same_picture_for, same_place_for);
    for (index = 0; index < anim_run_info_high_water; index++) {
        AnimRunInfo* run = &(anim_run_info[index]);
        char name[64];

        if (is_under_way(run)) {
            flip_thing_name(run->anim_obj, name, sizeof(name));
            fprintf(stream, "%s of %s state=%d\n",
                anim_goal_names[run->goals[run->current_goal].type], name, run->current_state);
        }
    }
}

static int stuck_slot;

static bool is_step_of_stuck(TimeEvent* timeevent)
{
    return timeevent->params[0].integer_value == stuck_slot;
}

// An attack whose first step never comes, as it was in the bank.
bool flip_stall_cause(int64_t obj, int64_t target)
{
    AnimGoalData goal;
    AnimID id;

    if (!anim_goal_data_init(&goal, obj, AG_ATTACK)) {
        return false;
    }

    goal.params[AGDATA_TARGET_OBJ].obj = target;
    if (!anim_goal_add(&goal, &id)) {
        return false;
    }

    stuck_slot = id.slot_num;
    timeevent_clear_all_ex(TIMEEVENT_TYPE_ANIM, is_step_of_stuck);
    return true;
}
