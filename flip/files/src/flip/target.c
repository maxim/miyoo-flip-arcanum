#include "flip/target.h"

#include <stdio.h>

#include "flip/around.h"
#include "flip/errand.h"
#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/layer.h"
#include "flip/locks.h"
#include "flip/notice.h"
#include "flip/opening.h"
#include "flip/paint.h"
#include "flip/pointer.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/reload.h"
#include "game/script.h"
#include "game/target.h"
#include "ui/called_shot.h"
#include "ui/combat_ui.h"
#include "ui/intgame.h"

// How often we look around, in seconds. Looking at every frame would only make
// the prompt restless, and costs time.
#define LOOK_SECONDS 0.12f

// Without being asked, A is only offered for what's this near, in tiles.
#define NEAR 5
#define NEAR_ENEMY 12
#define NEAR_EXIT 3
#define NEAR_FRIEND 2

// What we chose ourselves stays until it's this far away.
#define NEAR_STILL FLIP_NEAR_STILL

// How much better something else has to be to take over while the hero walks,
// in the units of `cost_of`.
#define MUCH_BETTER 15

// And for each eighth of a turn away from where the hero looks. What's behind
// them is two and a half tiles further than what's in front.
#define TURN_COST 6

// An enemy without a way to them comes after all others.
#define NO_WAY_COST 500

// A little less than `flip_errand_failed` remembers it.
#define WAY_HOLDS_MS 15000

// A press right after the target changed by itself still means the old one.
#define GRACE_SECONDS 0.25f

// How long A waits for the hero to finish something else.
#define WAIT_SECONDS 1.5f

// And for each step, if they walk closer first.
#define STEP_SECONDS 0.5f

#define MAX_SEARCHED 64

#define NO_TURN (-1)

static FlipTarget targets[FLIP_MAX_TARGETS];
static int target_count;

static FlipTarget current;
static bool has_current;
static bool picked; // by the player, so it stays

// What it was until it changed by itself.
static FlipTarget former;
static float since_change;

// Whether the prompt offered anything in the last frame. While others have
// their turn, it only says whose it is.
static bool was_offered;

static FlipTarget wanted; // A was pressed on it, and the hero isn't ready yet
static float wanted_for;
static int wanted_in; // the turn it was pressed in, or NO_TURN
static bool has_walked; // closer, for the shot

static float until_look;
static int64_t looked_from;

// Those L1 already went through, so it goes on to the next even when everyone
// moves about. A lock comes up twice: to pick it, and to bash it.
typedef struct Visited {
    int64_t obj;
    bool bashes;
} Visited;

static Visited visited[FLIP_MAX_TARGETS];
static int visited_count;

// What `look_for_way` found out about last.
typedef struct WayAsked {
    int64_t obj;
    int64_t loc;
    int64_t from;
    int64_t turn;
} WayAsked;

static Uint64 way_asked_at;

// How it was before the last `flip_target_next`.
static FlipTarget undo_target;
static bool undo_has_target;
static bool undo_picked;
static int undo_visited_count;

// Emptied containers and bodies don't get offered again.
static int64_t searched[MAX_SEARCHED];
static int searched_next;

// The one the hero is on the way to, and whether there was nothing in it.
static int64_t searching;
static bool found_nothing;

const char* flip_verb_name(FlipVerb verb)
{
    switch (verb) {
    case FLIP_VERB_ATTACK:
        return "Attack";
    case FLIP_VERB_TALK:
        return "Talk";
    case FLIP_VERB_OPEN:
        return "Open";
    case FLIP_VERB_CLOSE:
        return "Close";
    case FLIP_VERB_CLIMB:
        return "Climb through";
    case FLIP_VERB_SEARCH:
        return "Search";
    case FLIP_VERB_TAKE:
        return "Take";
    case FLIP_VERB_USE:
        return "Use";
    case FLIP_VERB_SLEEP:
        return "Sleep";
    case FLIP_VERB_LOOK:
        return "Look at";
    case FLIP_VERB_ENTER:
        return "Go through";
    case FLIP_VERB_PICK:
        return "Pick the lock";
    case FLIP_VERB_BASH:
        return "Bash open";
    default:
        return "";
    }
}

static bool same(const FlipTarget* a, const FlipTarget* b)
{
    // An exit is one and the same whichever of its tiles is nearest.
    return a->obj == b->obj && a->verb == b->verb;
}

static const FlipTarget* find(const FlipTarget* target)
{
    int index;

    for (index = 0; index < target_count; index++) {
        if (same(&(targets[index]), target)) {
            return &(targets[index]);
        }
    }

    return NULL;
}

static const FlipTarget* find_obj(int64_t obj)
{
    int index;

    for (index = 0; index < target_count; index++) {
        if (targets[index].obj == obj && obj != OBJ_HANDLE_NULL) {
            return &(targets[index]);
        }
    }

    return NULL;
}

// ----- Choosing -----

// Only what the hero has looked into: nobody else could know that it's empty.
static bool is_known_empty(int64_t obj)
{
    int index;

    for (index = 0; index < MAX_SEARCHED; index++) {
        if (searched[index] == obj) {
            return !flip_has_loot(obj);
        }
    }

    return false;
}

static int turn_towards(const FlipTarget* target)
{
    int64_t hero = flip_hero();
    int facing = tig_art_id_rotation_get(obj_field_int32_get(hero, OBJ_F_CURRENT_AID));
    int turn = SDL_abs(location_rot(flip_place_of(hero), target->loc) - facing);

    return SDL_min(turn, 8 - turn);
}

static int reach_of(const FlipTarget* target)
{
    if (target->enemy) {
        return NEAR_ENEMY;
    }

    if (target->verb == FLIP_VERB_ENTER) {
        return NEAR_EXIT;
    }

    return flip_is_ours(target->obj) ? NEAR_FRIEND : NEAR;
}

// Whether A may be offered for this without being asked.
static bool offers_itself(const FlipTarget* target)
{
    // One press too many would shut the door that was just opened. And nobody
    // walks through windows by accident.
    if (target->verb == FLIP_VERB_CLOSE || target->verb == FLIP_VERB_CLIMB) {
        return false;
    }

    if (target->verb == FLIP_VERB_BASH) {
        return false;
    }

    // Picking a flower would take the whole turn. And never a bystander: that's a
    // fight nobody asked for.
    if (!target->enemy && (flip_in_combat() || target->verb == FLIP_VERB_ATTACK)) {
        return false;
    }

    if (target->verb == FLIP_VERB_SEARCH && is_known_empty(target->obj)) {
        return false;
    }

    // Towns are full of plaques, so reading one takes L1.
    if (target->verb == FLIP_VERB_LOOK) {
        return false;
    }

    // An enemy is one all the same, and says what's wrong.
    if (target->buried || (!target->enemy && flip_errand_failed(target->obj))) {
        return false;
    }

    // Someone behind a wall isn't meant, though they may be the nearest.
    if (target->enemy && !target->seen) {
        return false;
    }

    // In turns the camera shows them.
    if (target->enemy && flip_fight_is_on()) {
        return true;
    }

    return target->distance <= reach_of(target)
        && (target->obj == OBJ_HANDLE_NULL || flip_is_on_screen(flip_feet_of(target->obj)));
}

// Ten for each tile, and something for everything that makes it less likely
// to be meant.
static int cost_of(const FlipTarget* target)
{
    int cost = target->distance * 10 + turn_towards(target) * TURN_COST;

    if (target->enemy) {
        cost += flip_errand_failed(target->obj) ? NO_WAY_COST : 0;
        return flip_in_combat() ? cost - 1000 : cost - 20;
    }

    if (target->obj != OBJ_HANDLE_NULL && flip_is_ours(target->obj)) {
        cost += 40;
    }

    if (target->verb == FLIP_VERB_SLEEP) {
        cost += 15;
    }

    return cost;
}

static const FlipTarget* best(void)
{
    const FlipTarget* chosen = NULL;
    int least = 0;
    int index;

    for (index = 0; index < target_count; index++) {
        int cost;

        if (!offers_itself(&(targets[index]))) {
            continue;
        }

        cost = cost_of(&(targets[index]));
        if (chosen == NULL || cost < least) {
            chosen = &(targets[index]);
            least = cost;
        }
    }

    return chosen;
}

// A press now means the new one: the player chose it, or it's gone.
static void change_to(const FlipTarget* target)
{
    if (target == NULL ? !has_current : has_current && same(target, &current)) {
        if (target != NULL) {
            current = *target;
        }
        return;
    }

    since_change = GRACE_SECONDS;
    has_current = target != NULL;
    if (has_current) {
        current = *target;
    }

    flip_redraw();
}

// A press right now may still mean the old one.
static void change_by_itself(const FlipTarget* target)
{
    FlipTarget before = current;
    bool had_one = has_current;
    bool changes = target != NULL && had_one && !same(target, &current);

    change_to(target);
    if (changes && was_offered) {
        former = before;
        since_change = 0.0f;
    }
}

// Whether what we have should stay, though something else may be nearer.
static bool stays(const FlipTarget* still_there, const FlipTarget* better, bool walked)
{
    if (still_there == NULL) {
        return false;
    }

    if (picked) {
        return true;
    }

    if (!offers_itself(still_there) && still_there->distance > NEAR_STILL) {
        return false;
    }

    // Somebody else is right here, and this one is across the water.
    if (better != NULL && better->enemy && still_there->enemy
        && flip_errand_failed(still_there->obj) && !flip_errand_failed(better->obj)) {
        return false;
    }

    // Enemies come first as soon as there's a fight.
    if (better != NULL && better->enemy && !still_there->enemy && flip_in_combat()) {
        return false;
    }

    // Whoever walks past a hero who stands still doesn't matter. In a fight the
    // target only changes when it's gone.
    if (!walked || still_there->enemy) {
        return offers_itself(still_there);
    }

    return better == NULL || cost_of(still_there) < cost_of(better) + MUCH_BETTER;
}

static bool is_about_lock(FlipVerb verb)
{
    return verb == FLIP_VERB_PICK || verb == FLIP_VERB_SEARCH || verb == FLIP_VERB_OPEN;
}

// A lock that gives way changes what A does, but it's still about the same chest.
static const FlipTarget* find_unlocked(void)
{
    const FlipTarget* target = NULL;

    if (has_current && current.obj != OBJ_HANDLE_NULL && is_about_lock(current.verb)) {
        target = find_obj(current.obj);
    }

    return target != NULL && is_about_lock(target->verb) ? target : NULL;
}

static void choose(void)
{
    const FlipTarget* still_there = has_current ? find(&current) : NULL;
    const FlipTarget* better;
    int64_t here = flip_place_of(flip_hero());
    bool walked = here != looked_from;

    // Drawing the weapon changes what A does, not whom the player means.
    if (still_there == NULL && has_current && picked && current.obj != OBJ_HANDLE_NULL) {
        still_there = find_obj(current.obj);
        if (still_there != NULL && still_there->verb != FLIP_VERB_ATTACK && still_there->verb != FLIP_VERB_TALK) {
            still_there = NULL;
        }
    }

    if (still_there == NULL) {
        still_there = find_unlocked();
    }

    looked_from = here;
    better = best();
    if (stays(still_there, better, walked)) {
        change_to(still_there);
        return;
    }

    picked = false;
    change_by_itself(better);
}

// The right stick decides: whatever the pointer is on, as the engine sees it.
static void take_from_pointer(void)
{
    int64_t obj = object_hover_obj_get();
    const FlipTarget* target = find_obj(obj);

    picked = false;
    change_to(target);
}

// ----- Moving on -----

static void forget_visited(void)
{
    visited_count = 0;
}

static bool was_visited(const FlipTarget* target)
{
    int index;

    for (index = 0; index < visited_count; index++) {
        if (visited[index].obj == target->obj && visited[index].bashes == (target->verb == FLIP_VERB_BASH)) {
            return true;
        }
    }

    return false;
}

static void remember_visited(const FlipTarget* target)
{
    if (visited_count < FLIP_MAX_TARGETS) {
        visited[visited_count++] = (Visited) { target->obj, target->verb == FLIP_VERB_BASH };
    }
}

static int rank_of(const FlipTarget* target)
{
    int rank = target->distance * 10 + turn_towards(target) * TURN_COST;

    if (flip_in_combat()) {
        rank += target->enemy ? 0 : 10000;
    }

    if (!target->seen || flip_errand_failed(target->obj)) {
        rank += 5000;
    }

    // Windows, open doors and our own people come after what's new.
    if (target->verb == FLIP_VERB_CLOSE || target->verb == FLIP_VERB_CLIMB) {
        rank += 20000;
    } else if (target->obj != OBJ_HANDLE_NULL && flip_is_ours(target->obj)) {
        rank += 30000;
    }

    // It's loud, and wears the weapon out.
    if (target->verb == FLIP_VERB_BASH) {
        rank += 40000;
    }

    return rank;
}

bool flip_is_bystander(const FlipTarget* target)
{
    return target->verb == FLIP_VERB_ATTACK && !target->enemy;
}

static bool any_enemy(void)
{
    int index;

    for (index = 0; index < target_count; index++) {
        if (targets[index].enemy) {
            return true;
        }
    }

    return false;
}

static const FlipTarget* nearest_not_visited(void)
{
    const FlipTarget* nearest = NULL;
    bool only_enemies = any_enemy();
    int index;

    for (index = 0; index < target_count; index++) {
        const FlipTarget* target = &(targets[index]);

        // Going through the attackers mustn't end with somebody who only stands by.
        if (only_enemies && flip_is_bystander(target)) {
            continue;
        }

        if (!was_visited(target) && (nearest == NULL || rank_of(target) < rank_of(nearest))) {
            nearest = target;
        }
    }

    return nearest;
}

static void pick(const FlipTarget* target)
{
    if (target == NULL) {
        return;
    }

    change_to(target);
    picked = true;
    flip_pointer_hide();
    flip_redraw();
}

static void go_back(void)
{
    // The last one is where we are.
    visited_count = SDL_max(visited_count - 2, 0);
    if (visited_count > 0) {
        pick(find_obj(visited[visited_count - 1].obj));
    }
}

void flip_target_undo_next(void)
{
    visited_count = undo_visited_count;
    picked = undo_picked;
    change_to(undo_has_target ? &undo_target : NULL);
}

void flip_target_next(int step)
{
    const FlipTarget* next;

    undo_target = current;
    undo_has_target = has_current;
    undo_picked = picked;
    undo_visited_count = visited_count;

    target_count = flip_look_around(targets);

    if (step < 0) {
        go_back();
        return;
    }

    if (has_current && !was_visited(&current)) {
        remember_visited(&current);
    }

    next = nearest_not_visited();
    if (next == NULL) {
        forget_visited();
        next = nearest_not_visited();
    }

    if (next != NULL) {
        remember_visited(next);
        pick(next);
    }
}

static float x_of(const FlipTarget* target)
{
    return target->obj != OBJ_HANDLE_NULL
        ? flip_feet_of(target->obj).x
        : flip_tile_middle(target->loc).x;
}

// In a fight only opponents count here, so the way from one to the next is
// short.
static bool counts_beside(const FlipTarget* target)
{
    return !flip_in_combat() || target->enemy;
}

void flip_target_beside(int direction)
{
    const FlipTarget* next = NULL;
    const FlipTarget* furthest = NULL;
    float from;
    int index;

    target_count = flip_look_around(targets);
    from = has_current ? x_of(&current) : flip_feet_of(flip_hero()).x;

    for (index = 0; index < target_count; index++) {
        const FlipTarget* target = &(targets[index]);
        float ahead = (x_of(target) - from) * (float)direction;

        if (!counts_beside(target) || (has_current && same(target, &current))) {
            continue;
        }

        if (ahead >= 0.0f && (next == NULL || ahead < (x_of(next) - from) * (float)direction)) {
            next = target;
        }

        // Past the last one, it starts again on the other side.
        if (furthest == NULL || ahead < (x_of(furthest) - from) * (float)direction) {
            furthest = target;
        }
    }

    pick(next != NULL ? next : furthest);
}

bool flip_target_pick(int64_t obj)
{
    const FlipTarget* target;

    target_count = flip_look_around(targets);
    target = find_obj(obj);
    pick(target);
    return target != NULL;
}

void flip_target_show(int64_t obj)
{
    const FlipTarget* target;

    target_count = flip_look_around(targets);
    target = find_obj(obj);
    if (target == NULL) {
        return;
    }

    picked = picked && has_current && same(target, &current);
    change_to(target);
    flip_redraw();
}

// ----- Acting -----

static void remember_searched(int64_t obj)
{
    searching = obj;
    searched[searched_next] = obj;
    searched_next = (searched_next + 1) % MAX_SEARCHED;
}

// The engine only lets bodies be searched in a fight while Alt is held, and only
// strikes at things then.
static void act_through_engine(const FlipTarget* target)
{
    bool searches_body = target->verb == FLIP_VERB_SEARCH && flip_is_critter(target->obj) && flip_in_combat();
    SDL_Keymod modifiers = SDL_GetModState();
    TargetDescriptor descriptor;

    if (searches_body || target->verb == FLIP_VERB_BASH) {
        SDL_SetModState(modifiers | SDL_KMOD_LALT);
    }
    if (target->verb == FLIP_VERB_ATTACK) {
        called_shot_replay_aim_set(flip_fight_part());
    }

    target_descriptor_set_obj(&descriptor, target->obj);
    intgame_perform_action_on_target(&descriptor);

    called_shot_replay_aim_clear();
    SDL_SetModState(modifiers);
}

// A window is between two tiles, its own and the next one. The hero wants the
// far one.
static int64_t place_beyond(const FlipTarget* window)
{
    int64_t here = flip_place_of(flip_hero());
    int rotation = tig_art_id_rotation_get(obj_field_int32_get(window->obj, OBJ_F_CURRENT_AID));
    int64_t next;

    if (location_in_dir(window->loc, rotation, &next)
        && location_dist(here, next) > location_dist(here, window->loc)) {
        return next;
    }

    return window->loc;
}

// As when the mouse is on it: from wherever it can be seen.
static void look_at(const FlipTarget* target)
{
    flip_notice_clear();
    object_script_execute(flip_hero(), target->obj, OBJ_HANDLE_NULL, SAP_EXAMINE, 0);
    picked = false;
}

static void do_it(const FlipTarget* target)
{
    if (target->verb == FLIP_VERB_LOOK) {
        look_at(target);
        return;
    }

    if (target->verb == FLIP_VERB_ENTER) {
        anim_goal_run_to_tile(flip_hero(), target->loc);
        return;
    }

    // "Using" one does nothing. The hero climbs whenever the way leads through.
    if (target->verb == FLIP_VERB_CLIMB) {
        anim_goal_run_to_tile(flip_hero(), place_beyond(target));
        picked = false;
        return;
    }

    if (target->verb == FLIP_VERB_SEARCH) {
        remember_searched(target->obj);
    }

    if (target->verb == FLIP_VERB_PICK) {
        flip_lock_pick(target->obj);
        picked = false;
        return;
    }

    if (target->verb == FLIP_VERB_ATTACK && flip_fight_must_reload()) {
        reload_command(flip_hero());
        return;
    }

    act_through_engine(target);

    // Done with it, so the next thing can offer itself. An opponent stays, and so does
    // what takes several blows.
    if (target->verb != FLIP_VERB_ATTACK && target->verb != FLIP_VERB_BASH) {
        picked = false;
    }
}

static bool is_ready(const FlipTarget* target)
{
    int64_t hero = flip_hero();

    if (target->verb == FLIP_VERB_ATTACK && !flip_in_combat()) {
        flip_opening_is_ours();
        combat_critter_activate_combat_mode(hero);
        return false;
    }

    if (!combat_turn_based_is_active()) {
        return true;
    }

    // The engine ignores what's asked for while the hero still does something.
    return flip_fight_is_our_turn() && combat_ui_actor_ready(hero);
}

static int turn_now(void)
{
    return combat_turn_based_is_active() ? combat_turn_based_turn_get() : NO_TURN;
}

// A press before the fight may wait for its first turn. One from a turn that's
// over isn't meant any more.
static bool is_still_wanted(void)
{
    return wanted_for > 0.0f
        && (wanted_in == NO_TURN || (wanted_in == turn_now() && flip_fight_is_our_turn()));
}

// The nearest place for the shot. The engine alone would run right up to them.
static bool walk_closer(const FlipPrice* price)
{
    if (has_walked || !anim_goal_run_to_tile(flip_hero(), price->place)) {
        return false;
    }

    has_walked = true;
    wanted_for = WAIT_SECONDS + (float)price->steps * STEP_SECONDS;
    return true;
}

// In turns, nothing is started that can't work: it would cost points, or the
// rest of the turn.
static void do_it_in_turn(const FlipTarget* target)
{
    FlipPrice price;
    const char* why_not;

    flip_fight_price(target, &price);
    why_not = flip_fight_refusal(&price);

    if (why_not == NULL && price.walks_closer) {
        if (walk_closer(&price)) {
            return;
        }
        why_not = "No clear shot";
    }

    wanted_for = 0.0f;
    if (why_not != NULL) {
        flip_notice_add(flip_color_gold, why_not);
        return;
    }

    do_it(target);
}

// Once more what didn't work, if it's still there.
static void go_on_with_errand(float seconds)
{
    const FlipTarget* errand = flip_errand_tick(seconds);
    const FlipTarget* target;

    if (errand == NULL) {
        return;
    }

    target = find(errand);
    if (target == NULL && flip_is_same_door(errand)) {
        target = errand;
    }

    if (target != NULL) {
        do_it(target);
    } else {
        flip_errand_forget();
    }
}

// With the weapon out, A also attacks people who aren't enemies. But that has to be
// what the prompt was about.
static bool has_made_peace(const FlipTarget* target)
{
    return target->verb == FLIP_VERB_ATTACK && wanted.enemy && !target->enemy;
}

static void say_peace(const FlipTarget* target)
{
    char name[64];
    char text[128];

    flip_thing_name(target->obj, name, sizeof(name));
    SDL_snprintf(text, sizeof(text), "%s isn't fighting you any more.", name);
    flip_notice_add(flip_color_gold, text);
}

static void act_when_ready(float seconds)
{
    const FlipTarget* target;

    if (wanted_for <= 0.0f) {
        return;
    }

    wanted_for -= seconds;
    if (!is_still_wanted()) {
        wanted_for = 0.0f;
        return;
    }

    if (!is_ready(&wanted)) {
        return;
    }

    // It has to be what the prompt said: not someone who died or changed sides
    // since, and not a door that has opened.
    target_count = flip_look_around(targets);
    target = find(&wanted);
    if (target == NULL) {
        wanted_for = 0.0f;
        return;
    }
    if (has_made_peace(target)) {
        wanted_for = 0.0f;
        say_peace(target);
        return;
    }

    if (target->buried) {
        wanted_for = 0.0f;
        flip_errand_fail(target);
        return;
    }

    if (flip_fight_is_on()) {
        do_it_in_turn(target);
    } else {
        wanted_for = 0.0f;
        flip_errand_begin(target);
        do_it(target);
    }
}

// The one before, if a press can still mean that. Never someone who isn't an
// enemy: that would be a fight nobody asked for.
static const FlipTarget* meant_former(void)
{
    const FlipTarget* target = since_change < GRACE_SECONDS ? find(&former) : NULL;

    if (target != NULL && flip_errand_failed(target->obj)) {
        return NULL;
    }

    return target != NULL && target->verb == FLIP_VERB_ATTACK && !target->enemy ? NULL : target;
}

void flip_target_act(void)
{
    const FlipTarget* before = meant_former();

    if (before == NULL && flip_target() == NULL) {
        return;
    }

    // Outside of a fight it's never too early. In one it's only our turn that
    // counts, or presses would pile up while the others move.
    if (combat_turn_based_is_active() && !flip_fight_is_our_turn()) {
        return;
    }

    wanted = before != NULL ? *before : current;
    wanted_for = WAIT_SECONDS;
    wanted_in = turn_now();
    has_walked = false;
    flip_walk_stop();
    act_when_ready(0.0f);
}

bool flip_target_is_waiting(void)
{
    return wanted_for > 0.0f;
}

void flip_target_stop_waiting(void)
{
    wanted_for = 0.0f;
    flip_errand_forget();
}

bool flip_target_was_picked(void)
{
    return has_current && picked;
}

void flip_target_let_go(void)
{
    flip_target_stop_waiting();
    picked = false;
    forget_visited();
}

static void see_what_was_found(void)
{
    found_nothing = false;
    if (searching == OBJ_HANDLE_NULL || flip_is_busy(flip_hero())) {
        return;
    }

    found_nothing = obj_handle_is_valid(searching)
        && !flip_has_loot(searching)
        && location_dist(flip_place_of(flip_hero()), flip_place_of(searching)) <= 1;
    searching = OBJ_HANDLE_NULL;
}

bool flip_target_found_nothing(void)
{
    return found_nothing;
}

// ----- Every frame -----

static bool is_gone(const FlipTarget* target)
{
    return target->obj != OBJ_HANDLE_NULL
        && (!obj_handle_is_valid(target->obj)
            || (obj_field_int32_get(target->obj, OBJ_F_FLAGS) & (OF_DESTROYED | OF_OFF | OF_INVENTORY)) != 0);
}

const FlipTarget* flip_target(void)
{
    return has_current && !is_gone(&current) ? &current : NULL;
}

// Those that are gone since we last looked around are left out.
const FlipTarget* flip_target_at(int index)
{
    int at;

    for (at = 0; at < target_count; at++) {
        if (!is_gone(&(targets[at])) && index-- == 0) {
            return &(targets[at]);
        }
    }

    return NULL;
}

// The engine's own mark: a ring under people, and a glow on things.
static void mark(void)
{
    if (!flip_pointer_is_shown()) {
        object_hover_obj_set(flip_target() != NULL ? current.obj : OBJ_HANDLE_NULL);
    }
}

// Finds out about whoever A would attack. Looking for a way takes a while, so it's
// only done again when somebody has moved, or for a new turn.
static void look_for_way(void)
{
    static WayAsked before;
    WayAsked now = { current.obj, current.loc, flip_place_of(flip_hero()), turn_now() };
    bool is_new_turn = now.turn != before.turn;
    FlipPrice price;

    // Before the hero stands still, there's no telling.
    if (!has_current || !current.enemy || !flip_in_combat() || critter_is_dead(flip_hero())
        || flip_is_busy(flip_hero()) || (flip_fight_is_on() && !flip_fight_is_our_turn())) {
        return;
    }
    if (SDL_memcmp(&now, &before, sizeof(now)) == 0 && SDL_GetTicks() - way_asked_at < WAY_HOLDS_MS) {
        return;
    }

    before = now;
    way_asked_at = SDL_GetTicks();
    flip_fight_price(&current, &price);
    if (price.no_way) {
        flip_errand_remember(&current);
        // The player chose them in a turn before, when they stood elsewhere.
        picked = picked && !is_new_turn;
    }
}

static void look(void)
{
    until_look = LOOK_SECONDS;
    target_count = flip_look_around(targets);
    look_for_way();

    if (flip_pointer_is_shown()) {
        take_from_pointer();
    } else {
        choose();
    }
}

void flip_target_fight_begins(void)
{
    if (!has_current || !current.enemy) {
        flip_target_let_go();
        has_current = false;
    }

    look();
    since_change = GRACE_SECONDS;
}

void flip_target_tick(float seconds)
{
    until_look -= seconds;
    since_change = SDL_min(since_change + seconds, GRACE_SECONDS);

    if (has_current && is_gone(&current)) {
        has_current = false;
        until_look = 0.0f;
    }

    if (until_look <= 0.0f) {
        look();
    }
    was_offered = !combat_turn_based_is_active() || flip_fight_is_our_turn();

    act_when_ready(seconds);
    go_on_with_errand(seconds);
    see_what_was_found();
    mark();
}

void flip_target_hide(void)
{
    if (!flip_pointer_is_shown()) {
        object_hover_obj_set(OBJ_HANDLE_NULL);
    }
}

void flip_target_reset(void)
{
    target_count = 0;
    has_current = false;
    picked = false;
    flip_target_stop_waiting();
    since_change = GRACE_SECONDS;
    until_look = 0.0f;
    forget_visited();
    searching = OBJ_HANDLE_NULL;
    found_nothing = false;
    SDL_zeroa(searched);
}
