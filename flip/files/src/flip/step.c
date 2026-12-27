#include "flip/step.h"

#include <SDL3/SDL.h>

#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/legs.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/anim.h"
#include "game/anim_private.h"
#include "game/critter.h"
#include "game/location.h"
#include "game/map.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/skill.h"

// The engine's flags of a walk, `run_info->flags`.
#define IN_A_STEP 0x10
#define HAS_BEGUN 0x20
#define IS_RUNNING 0x40
#define PACE_CHANGED 0x80

// And those of its way, `run_info->path.flags`.
#define NO_WAY_YET 0x01
#define SECOND_HALF 0x02
#define NEW_TARGET 0x04
#define MUST_END 0x08

// In `anim_goal_node_attempt_move`: someone is in the way, so the engine waits
// up to 300 ms and gives up.
#define STATE_BLOCKED 9

static bool is_walk(const AnimRunInfo* run_info)
{
    switch (run_info->goals[0].type) {
    case AG_MOVE_TO_TILE:
    case AG_RUN_TO_TILE:
    case AG_MOVE_NEAR_TILE:
    case AG_RUN_NEAR_TILE:
        return true;
    default:
        return false;
    }
}

// Walks up to something, as after a press of A, end near it and not on a tile.
// Those we leave as they are.
static bool goes_to_a_tile(const AnimRunInfo* run_info)
{
    return run_info->goals[0].type == AG_MOVE_TO_TILE || run_info->goals[0].type == AG_RUN_TO_TILE;
}

// `anim_is_current_goal_type` only looks at the first of the hero's animations,
// but a flinch or a glow may play next to the walk.
static AnimRunInfo* walk_of(int64_t hero)
{
    int last = -1;
    int slot = anim_find_first(hero);

    while (slot != -1 && slot != last) {
        if (is_walk(&anim_run_info[slot])) {
            return &anim_run_info[slot];
        }

        last = slot;
        slot = anim_find_next(slot, hero);
    }

    return NULL;
}

static int goal_now(const AnimRunInfo* run_info)
{
    return run_info->goals[run_info->current_goal].type;
}

static bool is_in_a_step(const AnimRunInfo* run_info)
{
    return (run_info->flags & IN_A_STEP) != 0
        && (run_info->path.flags & NO_WAY_YET) == 0
        && run_info->path.curr < run_info->path.max;
}

static int direction_of_step(const AnimRunInfo* run_info)
{
    return run_info->path.rotations[run_info->path.curr];
}

bool flip_step_is_on(int64_t hero)
{
    return walk_of(hero) != NULL;
}

bool flip_step_goes_to(int64_t hero, int64_t tile)
{
    AnimRunInfo* run_info = walk_of(hero);

    return run_info != NULL
        && goes_to_a_tile(run_info)
        && run_info->goals[0].params[AGDATA_TARGET_TILE].loc == tile;
}

int64_t flip_step_place(int64_t hero)
{
    int64_t here = obj_field_int64_get(hero, OBJ_F_LOCATION);
    AnimRunInfo* run_info = walk_of(hero);
    int64_t next;

    if (run_info == NULL || !is_in_a_step(run_info)) {
        return here;
    }

    // Straight up, down or sideways, the hero crosses the corner of a tile
    // that's not meant.
    if (direction_of_step(run_info) % 2 == 0 && run_info->extra_target_tile != 0) {
        return run_info->extra_target_tile;
    }

    if ((run_info->path.flags & SECOND_HALF) != 0
        || !location_in_dir(here, direction_of_step(run_info), &next)) {
        return here;
    }

    return next;
}

// ----- What we saw -----

// The hero's last step, as we saw it. What the engine keeps about a step doesn't tell how it
// began: it looks the same after a turn, a cut or a load.
typedef struct LastStep {
    AnimID walk;
    int64_t from;
    int map;
    SDL_Point place; // of the picture, when it began

    // The hero had arrived on that tile properly, with whatever is on it.
    bool from_is_entered;
    // The stick began it, and we've seen that.
    bool is_ours;
    bool is_changed;
    bool is_cut;
    int64_t arrived_on;

    // How long it has been going on, with what was won or lost by another pace.
    float ms;
} LastStep;

static LastStep last_step;

// It belongs to the first step of this walk and to nothing else. Until something is loaded, the
// engine gives no number twice, so whatever ends or replaces the walk ends this, too.
typedef struct Departure {
    AnimID walk;
    bool has_begun;
    FlipDeparture about;
} Departure;

static const Departure no_departure = { .walk = { .slot_num = -1 } };
static Departure departure = { .walk = { .slot_num = -1 } };

// Not by params[0]: those are only what the engine's last piece of work was given.
static bool is_heros(const AnimRunInfo* run_info)
{
    return flip_enabled() && run_info->anim_obj == flip_hero();
}

static bool is_this_walk(const AnimRunInfo* run_info, const AnimID* walk)
{
    return run_info->id.slot_num == walk->slot_num && run_info->id.unique_id == walk->unique_id;
}

static bool is_last(const AnimRunInfo* run_info)
{
    return is_this_walk(run_info, &last_step.walk);
}

// An interrupt puts the hero in the middle of the tile they're on, and if that was in the
// second half of a step, they've never arrived there: a trap on it is still armed. The same
// goes for wherever a blow has thrown them. On another map they start like in a new game.
static bool is_entered(int64_t here)
{
    return last_step.map != map_current_map()
        || here == last_step.arrived_on
        || (here == last_step.from && last_step.from_is_entered);
}

static bool is_in_middle(int64_t hero, const AnimRunInfo* run_info)
{
    // From one step to the next they may be a few pixels too far.
    return (run_info->flags & HAS_BEGUN) != 0
        || (obj_field_int32_get(hero, OBJ_F_OFFSET_X) == 0 && obj_field_int32_get(hero, OBJ_F_OFFSET_Y) == 0);
}

// The first step of the walk, and there. Until then the engine may send the same walk elsewhere,
// or have it go around somebody.
static bool is_departure(const AnimRunInfo* run_info)
{
    int64_t next;

    return !departure.has_begun
        && is_this_walk(run_info, &departure.walk)
        && location_in_dir(obj_field_int64_get(run_info->anim_obj, OBJ_F_LOCATION), direction_of_step(run_info), &next)
        && next == departure.about.to;
}

static void depart(const AnimRunInfo* run_info)
{
    if (!is_departure(run_info)) {
        departure = no_departure;
    }
    departure.has_begun = true;
}

const FlipDeparture* flip_step_departure(int64_t hero)
{
    AnimRunInfo* run_info = walk_of(hero);

    return run_info != NULL && is_this_walk(run_info, &departure.walk) ? &departure.about : NULL;
}

void flip_step_begins(const AnimRunInfo* run_info)
{
    int64_t hero = run_info->anim_obj;
    int64_t here;

    if (!is_heros(run_info)) {
        return;
    }

    depart(run_info);

    here = obj_field_int64_get(hero, OBJ_F_LOCATION);
    last_step = (LastStep) {
        .walk = run_info->id,
        .from = here,
        .map = map_current_map(),
        .place = flip_map_point_of(hero),
        .from_is_entered = is_entered(here) && is_in_middle(hero, run_info),
        .is_ours = flip_is_walking() && goes_to_a_tile(run_info),
    };
}

// Every step of every walk is one of these goals, also on the way to a thing or an enemy.
static bool is_step(const AnimRunInfo* run_info)
{
    return goal_now(run_info) == AG_ATTEMPT_MOVE
        || goal_now(run_info) == AG_ATTEMPT_MOVE_NEAR
        || goal_now(run_info) == AG_ATTEMPT_MOVE_NEAR_COMBAT;
}

// From a loaded game: nobody knows how it began. But in the middle of its last tile, and not
// arrived yet, is how a cut leaves them.
static void notice_unseen(const AnimRunInfo* run_info)
{
    if (is_step(run_info) && !is_last(run_info)) {
        last_step = (LastStep) {
            .walk = run_info->id,
            .from = obj_field_int64_get(run_info->anim_obj, OBJ_F_LOCATION),
            .map = map_current_map(),
            .is_cut = (run_info->path.flags & SECOND_HALF) != 0
                && obj_field_int32_get(run_info->anim_obj, OBJ_F_OFFSET_X) == 0
                && obj_field_int32_get(run_info->anim_obj, OBJ_F_OFFSET_Y) == 0,
        };
    }
}

void flip_step_goes_on(const AnimRunInfo* run_info)
{
    if (!is_heros(run_info)) {
        return;
    }

    notice_unseen(run_info);

    // The engine has just done whatever belongs to an arrival.
    if (is_last(run_info) && (run_info->flags & IN_A_STEP) == 0) {
        last_step.arrived_on = obj_field_int64_get(run_info->anim_obj, OBJ_F_LOCATION);
        departure = no_departure;
    }
}

void flip_step_tick(int64_t hero, float ms)
{
    int last = -1;
    int slot = anim_find_first(hero);

    last_step.ms += ms;

    while (slot != -1 && slot != last) {
        if ((anim_run_info[slot].flags & IN_A_STEP) != 0) {
            notice_unseen(&anim_run_info[slot]);
        }

        last = slot;
        slot = anim_find_next(slot, hero);
    }
}

void flip_step_forget(void)
{
    last_step = (LastStep) { .walk = { .slot_num = -1 }, .map = -1 }; // none at all
    departure = no_departure;
}

bool flip_step_is_ours(int64_t hero)
{
    AnimRunInfo* run_info = walk_of(hero);

    return run_info != NULL && is_last(run_info) && last_step.is_ours;
}

void flip_step_add_time(float ms)
{
    last_step.ms += ms;
}

float flip_step_ahead(int64_t hero, float pixel_ms)
{
    SDL_Point place = flip_map_point_of(hero);
    float way = flip_ground_distance((float)(place.x - last_step.place.x), (float)(place.y - last_step.place.y));

    return flip_step_is_ours(hero) ? way * pixel_ms - last_step.ms : 0.0f;
}

// ----- Looking and pace -----

static void look(int64_t hero, int towards)
{
    tig_art_id_t art_id = obj_field_int32_get(hero, OBJ_F_CURRENT_AID);

    if (tig_art_id_rotation_get(art_id) != towards) {
        object_set_current_aid(hero, tig_art_id_rotation_set(art_id, towards));
    }
}

// The engine's own rules, from `anim_move_art_id_get`.
static bool can_run(int64_t hero)
{
    bool sneaks = critter_is_concealed(hero)
        && basic_skill_training_get(hero, BASIC_SKILL_PROWLING) < TRAINING_MASTER;

    return !sneaks
        && critter_fatigue_current(hero) > 0
        && critter_encumbrance_level_get(hero) < ENCUMBRANCE_LEVEL_SIGNIFICANT;
}

static void change_gait(int64_t hero, AnimRunInfo* run_info, int from, int to)
{
    tig_art_id_t art_id = obj_field_int32_get(hero, OBJ_F_CURRENT_AID);

    if (tig_art_id_anim_get(art_id) == from) {
        art_id = tig_art_id_anim_set(art_id, to);
        object_set_current_aid(hero, tig_art_id_frame_set(art_id, 0));
        run_info->flags |= PACE_CHANGED;
    }
}

// In turns the engine charges by this flag, and not by what the hero looks like:
// whoever sneaks still pays the lower price.
static void set_flag(int64_t hero, AnimRunInfo* run_info, bool run)
{
    if (run && (can_run(hero) || flip_runs_in_turns(hero))) {
        run_info->flags |= IS_RUNNING;
    } else {
        run_info->flags &= ~IS_RUNNING;
    }
}

// The engine only looks at the pace when a walk begins or its way bends, and
// ours goes straight on.
static void set_pace(int64_t hero, AnimRunInfo* run_info, bool run)
{
    set_flag(hero, run_info, run);

    if (run && can_run(hero)) {
        change_gait(hero, run_info, TIG_ART_ANIM_WALK, TIG_ART_ANIM_RUN);
    } else {
        change_gait(hero, run_info, TIG_ART_ANIM_RUN, TIG_ART_ANIM_WALK);
    }
}

// ----- The way -----

// The corner of a tile is crossed on the way to this one. See `flip_step_place`.
static void set_next_tile(AnimRunInfo* run_info, int64_t next, int towards)
{
    run_info->extra_target_tile = towards % 2 == 0 ? next : 0;
}

// Between two steps the engine has already prepared the next one, so it has to
// be prepared again if it leads elsewhere now.
static void prepare_step(int64_t hero, AnimRunInfo* run_info, int towards)
{
    int64_t next;

    if (direction_of_step(run_info) != towards) {
        anim_set_obj_offset(hero, 0, 0);
        look(hero, towards);
    }

    if (location_in_dir(obj_field_int64_get(hero, OBJ_F_LOCATION), towards, &next)) {
        set_next_tile(run_info, next, towards);
    }
}

static void write_way(int64_t hero, AnimRunInfo* run_info, int towards, int tiles, int64_t target)
{
    AnimPath* path = &run_info->path;
    int count = 0;

    if (is_in_a_step(run_info)) {
        path->rotations[count++] = path->rotations[path->curr];
        path->flags &= ~NEW_TARGET;
    } else {
        if ((run_info->flags & HAS_BEGUN) != 0 && (path->flags & NO_WAY_YET) == 0) {
            prepare_step(hero, run_info, towards);
        }
        path->flags &= ~(NO_WAY_YET | SECOND_HALF | NEW_TARGET);
        departure = no_departure; // another step comes first now
    }

    while (tiles-- > 0) {
        path->rotations[count++] = towards;
    }

    path->curr = 0;
    path->max = count;
    run_info->path_attached_to_stack_index = 0;
    run_info->goals[0].params[AGDATA_TARGET_TILE].loc = target;
}

// ----- Going -----

// The engine just waits, and then ends the walk.
static bool is_waiting(const AnimRunInfo* run_info)
{
    return goal_now(run_info) == AG_MOVE_TO_PAUSE
        || (goal_now(run_info) == AG_ATTEMPT_MOVE && run_info->current_state == STATE_BLOCKED);
}

// Not while they open a door or get up, for example.
static bool takes_steps(const AnimRunInfo* run_info)
{
    return run_info->current_goal == 0
        || goal_now(run_info) == AG_ATTEMPT_MOVE
        || goal_now(run_info) == AG_ROTATE;
}

static int64_t tile_ahead(int64_t from, int towards, int tiles)
{
    while (tiles-- > 0) {
        location_in_dir(from, towards, &from);
    }

    return from;
}

int64_t flip_step_go(int64_t hero, int towards, int tiles, bool run)
{
    AnimRunInfo* run_info = walk_of(hero);
    int64_t target;

    if (run_info != NULL && is_waiting(run_info)) {
        anim_interrupt(&run_info->id, PRIORITY_HIGHEST);
        run_info = NULL;
    }

    target = tile_ahead(flip_step_place(hero), towards, tiles);
    if (run_info == NULL || !goes_to_a_tile(run_info)) {
        if (!anim_goal_move_to_tile(hero, target)) {
            return 0;
        }

        run_info = walk_of(hero);
        if (run_info == NULL || !goes_to_a_tile(run_info)) {
            return target;
        }
    }

    if (takes_steps(run_info) && (run_info->path.flags & MUST_END) == 0) {
        write_way(hero, run_info, towards, tiles, target);
        set_pace(hero, run_info, run);
    }
    return target;
}

bool flip_step_set_out(int64_t hero, int64_t next, bool run, int pushed, int seen)
{
    AnimRunInfo* run_info;

    // Turning on the spot would take the engine a moment. The hero's idle movements go on
    // until the walk begins, and don't count.
    if (!flip_is_busy(hero)) {
        look(hero, location_rot(flip_place_of(hero), next));
    }

    if (!(run && can_run(hero) ? anim_goal_run_to_tile(hero, next) : anim_goal_move_to_tile(hero, next))) {
        return false;
    }

    run_info = walk_of(hero);
    if (run_info != NULL) {
        departure = (Departure) { run_info->id, is_last(run_info), { next, pushed, seen } };
    }
    return true;
}

static bool is_free(int64_t loc)
{
    ObjectList critters;
    ObjectNode* node;
    bool free = true;

    object_list_location(loc, OBJ_TM_CRITTER, &critters);
    for (node = critters.head; node != NULL; node = node->next) {
        free = free && critter_is_dead(node->obj);
    }
    object_list_destroy(&critters);

    return free;
}

// Whether the step the hero is in may still be changed. In turns it's paid for.
static bool may_change_step(const AnimRunInfo* run_info)
{
    return run_info != NULL
        && goes_to_a_tile(run_info)
        && goal_now(run_info) == AG_ATTEMPT_MOVE
        && is_in_a_step(run_info)
        && !is_waiting(run_info)
        && !flip_fight_is_on();
}

// A tile may be taken by someone who came after the hero left it.
static bool may_go_to(int64_t hero, int64_t tile)
{
    return tile == obj_field_int64_get(hero, OBJ_F_LOCATION) || is_free(tile);
}

bool flip_step_get(int64_t hero, FlipStep* step)
{
    AnimRunInfo* run_info = walk_of(hero);
    SDL_FPoint feet = flip_feet_of(hero);
    SDL_FPoint start;
    SDL_FPoint end;

    if (!may_change_step(run_info)) {
        return false;
    }

    step->towards = direction_of_step(run_info);
    step->end = flip_step_place(hero);
    if (!location_in_dir(step->end, (step->towards + 4) % 8, &step->start)) {
        return false;
    }

    // Cut short, they've been put on its end, and never were on the tile before that.
    if (is_last(run_info) && last_step.is_cut) {
        step->start = step->end;
    }

    start = flip_tile_middle(step->start);
    end = flip_tile_middle(step->end);
    step->is_past_half = SDL_fabsf(feet.x - end.x) + SDL_fabsf(feet.y - end.y)
        < SDL_fabsf(feet.x - start.x) + SDL_fabsf(feet.y - start.y);
    return true;
}

bool flip_step_turn_back(int64_t hero)
{
    AnimRunInfo* run_info = walk_of(hero);
    FlipStep step;
    int back;

    if (!flip_step_get(hero, &step) || !may_go_to(hero, step.start)) {
        return false;
    }

    back = (step.towards + 4) % 8;

    if (step.start == step.end) {
        return flip_step_cut(hero, step.end, back);
    }

    last_step.is_changed = true;
    run_info->path.rotations[run_info->path.curr] = back;
    set_next_tile(run_info, step.start, back);
    look(hero, back);

    // What was the first half of the step is the second one on the way back.
    if (obj_field_int64_get(hero, OBJ_F_LOCATION) == step.start) {
        run_info->path.flags |= SECOND_HALF;
    } else {
        run_info->path.flags &= ~SECOND_HALF;
    }
    return true;
}

bool flip_step_cut(int64_t hero, int64_t tile, int towards)
{
    AnimRunInfo* run_info = walk_of(hero);
    SDL_Point before = flip_map_point_of(hero);
    SDL_Point after;

    if (!may_change_step(run_info) || !may_go_to(hero, tile)) {
        return false;
    }

    last_step.is_changed = true;
    last_step.is_cut = true;
    departure = no_departure;
    object_move_to(hero, tile, 0, 0);
    after = flip_map_point_of(hero);
    flip_glide_carry(hero, before.x - after.x, before.y - after.y);

    // To the engine this is the end of a step that led the new way all along. So
    // it does what belongs to an arrival, such as setting off a trap, and goes on.
    run_info->path.rotations[run_info->path.curr] = towards;
    run_info->path.flags |= SECOND_HALF;
    set_next_tile(run_info, tile, towards);
    look(hero, towards);
    return true;
}

void flip_step_stop(int64_t hero)
{
    AnimRunInfo* run_info = walk_of(hero);

    if (run_info != NULL && goes_to_a_tile(run_info) && is_in_a_step(run_info) && takes_steps(run_info)) {
        write_way(hero, run_info, 0, 0, flip_step_place(hero));
    } else {
        anim_goal_move_to_tile(hero, flip_step_place(hero));
    }
}

// ----- Ending one that has begun -----

int flip_step_begun(int64_t hero)
{
    AnimRunInfo* run_info = walk_of(hero);
    int64_t next;

    if (!may_change_step(run_info) || (run_info->path.flags & SECOND_HALF) != 0) {
        return -1;
    }

    // Only on a tile that they're allowed to stand on, as they've stood there before.
    if (!flip_step_is_ours(hero) || last_step.is_changed || !last_step.from_is_entered
        || last_step.from != flip_place_of(hero) || last_step.map != map_current_map()) {
        return -1;
    }

    // Where four tiles meet, a straight step crosses the corner of a third one. For a moment
    // the engine has the hero there, and they mustn't end up on it.
    return location_in_dir(flip_place_of(hero), direction_of_step(run_info), &next) && next == flip_step_place(hero)
        ? direction_of_step(run_info)
        : -1;
}

bool flip_step_end(int64_t hero)
{
    if (flip_step_begun(hero) < 0) {
        return false;
    }

    anim_interrupt(&walk_of(hero)->id, PRIORITY_HIGHEST);
    if (flip_step_is_on(hero)) {
        return false;
    }

    // That's how the engine leaves whoever has arrived.
    anim_set_obj_offset(hero, 0, 0);
    flip_step_put_feet_together(hero);
    return true;
}

bool flip_step_send_home(int64_t hero)
{
    int64_t home = last_step.from;

    if (flip_step_departure(hero) == NULL || !departure.has_begun || last_step.map != map_current_map()
        || !may_change_step(walk_of(hero)) || !may_go_to(hero, home)) {
        return false;
    }

    anim_interrupt(&walk_of(hero)->id, PRIORITY_HIGHEST);
    if (flip_step_is_on(hero)) {
        return false;
    }

    object_move_to(hero, home, 0, 0);
    flip_step_put_feet_together(hero);
    return true;
}

void flip_step_put_feet_together(int64_t hero)
{
    tig_art_id_t art_id = obj_field_int32_get(hero, OBJ_F_CURRENT_AID);
    int anim = tig_art_id_anim_get(art_id);

    if ((anim == TIG_ART_ANIM_WALK || anim == TIG_ART_ANIM_RUN) && !flip_is_busy(hero) && !critter_is_concealed(hero)) {
        art_id = tig_art_id_anim_set(art_id, TIG_ART_ANIM_STAND);
        object_set_current_aid(hero, tig_art_id_frame_set(art_id, 0));
    }
}

// ----- How long it takes -----

float flip_ground_distance(float across, float down)
{
    return SDL_sqrtf(across * across + 4.0f * down * down);
}

float flip_step_left(int64_t hero)
{
    AnimRunInfo* run_info = walk_of(hero);
    SDL_FPoint feet = flip_feet_of(hero);
    SDL_FPoint end = flip_tile_middle(flip_step_place(hero));

    return run_info != NULL && is_in_a_step(run_info) ? flip_ground_distance(end.x - feet.x, end.y - feet.y) : 0.0f;
}

float flip_step_pixel_ms(int64_t hero, float frame_ms)
{
    AnimRunInfo* run_info = walk_of(hero);
    tig_art_id_t art_id = obj_field_int32_get(hero, OBJ_F_CURRENT_AID);
    TigArtAnimData data;
    float way = flip_legs_whole_way(art_id);

    if (run_info == NULL || !is_in_a_step(run_info) || way <= 0.0f || tig_art_anim_data(art_id, &data) != TIG_OK) {
        return 0.0f;
    }

    return flip_real_delay(run_info->pause_time.milliseconds, frame_ms) * (float)data.num_frames / way;
}

bool flip_step_is_pace(const AnimRunInfo* run_info)
{
    return run_info->anim_obj == flip_hero() && is_walk(run_info) && takes_steps(run_info);
}

// ----- What a step costs -----

bool flip_step_is_on_corner(const AnimRunInfo* run_info)
{
    int64_t next = 0;
    int64_t here;

    if (!is_heros(run_info) || !is_in_a_step(run_info) || run_info->extra_target_tile == 0) {
        return false;
    }

    here = obj_field_int64_get(run_info->anim_obj, OBJ_F_LOCATION);
    location_in_dir(here, direction_of_step(run_info), &next);
    return run_info->extra_target_tile != here && run_info->extra_target_tile != next;
}

bool flip_step_only_stops(const AnimRunInfo* run_info)
{
    return is_heros(run_info)
        && goes_to_a_tile(run_info)
        && (run_info->path.flags & MUST_END) == 0
        && run_info->goals[0].params[AGDATA_TARGET_TILE].loc == obj_field_int64_get(run_info->params[0].obj, OBJ_F_LOCATION);
}

void flip_step_face(int64_t hero, int towards)
{
    if (!anim_is_busy(hero, NULL)) {
        look(hero, towards);
    }
}
