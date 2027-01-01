#include "flip/fight.h"

#include "flip/flip.h"
#include "flip/layer.h"
#include "flip/locks.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/shot.h"
#include "flip/step.h"
#include "flip/things.h"
#include "flip/tiles.h"
#include "flip/walk.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/crit_effects.h"
#include "game/critter.h"
#include "game/item.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/player.h"
#include "game/reload.h"
#include "game/rt_budget.h"
#include "game/skill.h"
#include "ui/called_shot.h"
#include "ui/combat_ui.h"

// How many tiles from the hero we look for a way.
#define REACH 16
#define REACH_SIZE (2 * REACH + 1)

// Finding the way to every tile at once would take longer than a frame.
#define TILES_PER_FRAME 24

// How long the tiles stay after the hero has stopped.
#define REACH_SECONDS 1.0f

// Others' animations take this part of the usual time in their turns.
#define THEIR_PACE 0.6f

// Below this, one frame of an animation would be shorter than one of ours.
#define SHORTEST_MS 16

// With this much fatigue left, or this part of it, a blow or two take the rest.
#define TIRED_POINTS 8
#define TIRED_PART 5

// How long the end of the turn waits for the hero to finish something.
#define WAIT_SECONDS 1.5f

// The fight is over once nobody has been after us for this long.
#define PEACE_SECONDS 1.0f

// Who's still fighting takes a while to find out.
#define PEACE_LOOK_SECONDS 0.25f

static int64_t actor; // whose turn it is, or OBJ_HANDLE_NULL

static float end_turn_for;

// Whether the player knows that the hero could drop. Once a fight is enough.
static bool was_warned;

// Whether somebody fought us since the hero drew the weapon, and how long ago
// the last one stopped.
static bool was_fought;
static float peace_for;
static float until_peace_look;

static int part = HIT_LOC_TORSO;
static int64_t part_for; // whom it was chosen for

// ----- Turns -----

bool flip_in_combat(void)
{
    int64_t hero = flip_hero();

    return hero != OBJ_HANDLE_NULL && combat_critter_is_combat_mode_active(hero);
}

bool flip_fight_is_on(void)
{
    return combat_turn_based_is_active();
}

bool flip_fight_is_our_turn(void)
{
    int64_t hero = flip_hero();

    return combat_turn_based_is_active()
        && hero != OBJ_HANDLE_NULL
        && combat_turn_based_whos_turn_get() == hero;
}

bool flip_fight_counts_points(void)
{
    return flip_fight_is_on() || (flip_in_combat() && rt_budget_active());
}

bool flip_is_busy(int64_t obj)
{
    AnimID anim_id;

    return anim_is_busy(obj, &anim_id) && !anim_busy_goal_is_fidget(obj, &anim_id);
}

// Everyone gets a turn, also those who only stand about or are out of sight. They
// aren't worth a word, or the prompt would flicker.
static bool is_worth_watching(int64_t obj)
{
    return obj != OBJ_HANDLE_NULL
        && flip_is_critter(obj)
        && combat_turn_based_is_acting(obj)
        && flip_is_busy(obj)
        && flip_thing_is_seen(obj);
}

// With the engine's simultaneous turns, several act together. Looking for them
// takes a while, so only then.
static int64_t find_one_of_several(void)
{
    static FlipThing things[FLIP_MAX_THINGS];
    int count = flip_things_around(things, FLIP_MAX_THINGS);
    int index;

    for (index = 0; index < count; index++) {
        if (is_worth_watching(things[index].obj)) {
            return things[index].obj;
        }
    }

    return OBJ_HANDLE_NULL;
}

// Whoever pauses between a step and a blow still has their turn. Of several, we
// go on to the next then.
static bool still_acts(int64_t obj)
{
    return obj != OBJ_HANDLE_NULL
        && obj_handle_is_valid(obj)
        && combat_turn_based_is_acting(obj)
        && (obj == combat_turn_based_whos_turn_get() || flip_is_busy(obj));
}

static int64_t find_actor(void)
{
    int64_t owner = combat_turn_based_whos_turn_get();

    if (!combat_turn_based_is_active()) {
        return OBJ_HANDLE_NULL;
    }

    if (flip_fight_is_our_turn()) {
        return flip_hero();
    }

    if (still_acts(actor)) {
        return actor;
    }

    if (is_worth_watching(owner)) {
        return owner;
    }

    return combat_simultaneous_turns_enabled() ? find_one_of_several() : OBJ_HANDLE_NULL;
}

void flip_fight_find_actor(void)
{
    actor = find_actor();
}

int64_t flip_fight_actor(void)
{
    return actor;
}

// The engine doesn't take it while the hero still finishes a step or a blow.
static void end_turn_when_ready(float seconds)
{
    if (end_turn_for <= 0.0f) {
        return;
    }

    end_turn_for -= seconds;
    if (!flip_fight_is_our_turn() || combat_ui_end_turn_action()) {
        end_turn_for = 0.0f;
    }
}

int flip_fight_points(void)
{
    return flip_fight_is_our_turn() ? combat_action_points_get() : 0;
}

int flip_fight_points_at_start(void)
{
    return SDL_max(combat_action_points_per_turn(flip_hero()), flip_fight_points());
}

bool flip_fight_is_tired(void)
{
    int64_t hero = flip_hero();
    int most = critter_fatigue_max(hero);

    return critter_fatigue_current(hero) <= SDL_min(TIRED_POINTS, most / 2)
        || critter_fatigue_current(hero) <= most / TIRED_PART;
}

const char* flip_hero_trouble(void)
{
    int64_t hero = flip_hero();
    unsigned int flags = obj_field_int32_get(hero, OBJ_F_CRITTER_FLAGS);

    if ((obj_field_int32_get(hero, OBJ_F_SPELL_FLAGS) & OSF_STONED) != 0) {
        return "You're turned to stone";
    }
    if (critter_is_unconscious(hero)) {
        return "You're knocked out";
    }
    if ((flags & OCF_PARALYZED) != 0) {
        return "You're paralyzed";
    }
    if ((flags & OCF_STUNNED) != 0) {
        return "You're stunned";
    }

    // Until they lie there. After that, whatever they do begins with getting up.
    return critter_is_prone(hero) && flip_is_busy(hero) ? "You're knocked down" : NULL;
}

// True if the player should think again.
static bool warns(void)
{
    if (was_warned || !flip_fight_is_tired()) {
        return false;
    }

    was_warned = true;
    flip_notice_add(flip_color_poor, "So tired that the next blow could knock you out. Y again ends the turn.");
    return true;
}

void flip_fight_end_turn(void)
{
    if (!flip_fight_is_our_turn() || warns()) {
        return;
    }

    flip_walk_stop();
    end_turn_for = WAIT_SECONDS;
    end_turn_when_ready(0.0f);
}

// ----- What the engine asks us -----

bool flip_runs_in_turns(int64_t obj)
{
    return flip_enabled()
        && combat_turn_based_is_active()
        && player_is_local_pc_obj(obj)
        && critter_encumbrance_level_get(obj) < ENCUMBRANCE_LEVEL_SIGNIFICANT
        && critter_fatigue_current(obj) > 0;
}

int flip_pace(const AnimRunInfo* run_info, int milliseconds)
{
    int64_t obj = run_info->anim_obj;

    // A spell on the hero keeps its own time, whatever they do meanwhile.
    if (flip_enabled() && obj == flip_hero()) {
        flip_step_goes_on(run_info);
        return flip_step_is_pace(run_info) ? flip_walk_delay(milliseconds, SHORTEST_MS) : milliseconds;
    }

    if (!flip_enabled()
        || !combat_turn_based_is_active()
        || flip_fight_is_our_turn()
        || !flip_is_critter(obj)) {
        return milliseconds;
    }

    return SDL_max((int)((float)milliseconds * THEIR_PACE), SHORTEST_MS);
}

// ----- Prices -----

int flip_fight_step_cost(void)
{
    int64_t hero = flip_hero();

    // As `anim_spend_move_cost` charges.
    return (flip_runs_in_turns(hero) ? 1 : 2) * crit_effects_move_multiplier(hero);
}

int flip_fight_get_up_price(void)
{
    int64_t hero = flip_hero();

    return critter_is_prone(hero) ? combat_get_up_cost(hero) : 0;
}

static int attack_price(void)
{
    return flip_shot_is_throw() ? combat_throw_cost(flip_hero()) : combat_attack_cost(flip_hero());
}

static bool is_ranged(int64_t weapon)
{
    return weapon != OBJ_HANDLE_NULL && item_weapon_range(weapon, flip_hero()) > 1;
}

// The same sum as in the original's bar.
static int chance_of(SkillInvocation* invocation, int64_t obj)
{
    int64_t hero = flip_hero();
    int skill = invocation->skill;
    int chance;

    object_ref_init(hero, &(invocation->source));
    if (obj != OBJ_HANDLE_NULL) {
        object_ref_init(obj, &(invocation->target));
    }

    chance = IS_TECH_SKILL(skill)
        ? tech_skill_effectiveness(hero, GET_TECH_SKILL(skill), obj)
        : basic_skill_effectiveness(hero, GET_BASIC_SKILL(skill), obj);
    return chance - skill_invocation_difficulty(invocation);
}

int flip_fight_throw_chance(int64_t item, int64_t obj, int64_t loc)
{
    SkillInvocation invocation;

    skill_invocation_init(&invocation);
    object_ref_init(item, &(invocation.item));
    invocation.skill = BASIC_SKILL_THROWING;
    invocation.target_loc = loc;
    return SDL_clamp(chance_of(&invocation, obj), 0, 100);
}

int flip_fight_chance(int64_t obj, int aimed_at, const char** trouble)
{
    int64_t weapon = item_wield_get(flip_hero(), ITEM_INV_LOC_WEAPON);
    SkillInvocation invocation;
    int chance;

    skill_invocation_init(&invocation);
    if (combat_preview_wielded_throw(weapon)) {
        // The attack uses a matching spare before the equipped dagger.
        int64_t spare = item_find_first_matching_prototype(flip_hero(), weapon);
        if (spare != OBJ_HANDLE_NULL) {
            weapon = spare;
        }
        invocation.skill = BASIC_SKILL_THROWING;
    } else {
        invocation.skill = item_weapon_skill(weapon);
    }
    object_ref_init(weapon, &(invocation.item));
    if (aimed_at != HIT_LOC_TORSO) {
        invocation.flags |= SKILL_INVOCATION_AIM;
        invocation.hit_loc = aimed_at;
    }
    chance = chance_of(&invocation, obj);

    *trouble = NULL;
    // With a sword in hand the hero walks up first.
    if (is_ranged(weapon)) {
        if ((invocation.flags & SKILL_INVOCATION_BLOCKED_SHOT) != 0) {
            *trouble = "No clear shot";
        } else if ((invocation.flags & SKILL_INVOCATION_PENALTY_RANGE) != 0) {
            *trouble = "Too far";
        }
    }

    return *trouble != NULL ? 0 : SDL_clamp(chance, 0, 100);
}

bool flip_fight_must_reload(void)
{
    int64_t hero = flip_hero();

    return (reload_wielded_is_empty(hero) && !reload_wielded_out_of_ammo(hero))
        || reload_wielded_is_jammed(hero);
}

static int reload_price(void)
{
    int64_t hero = flip_hero();
    int64_t weapon = item_wield_get(hero, ITEM_INV_LOC_WEAPON);

    return reload_wielded_is_jammed(hero)
        ? combat_jam_clear_cost(hero, weapon) - reload_clear_progress_get(weapon)
        : combat_reload_cost(hero, weapon) - reload_progress_get(weapon);
}

// What it costs once the hero is there.
static int action_price(const FlipTarget* target)
{
    int64_t hero = flip_hero();

    switch (target->verb) {
    case FLIP_VERB_ATTACK:
        return flip_fight_must_reload() ? reload_price() : attack_price();
    case FLIP_VERB_TAKE:
        return combat_pickup_cost(hero, target->obj);
    case FLIP_VERB_ENTER:
    case FLIP_VERB_LOOK:
        return 0;
    case FLIP_VERB_PICK:
        return flip_lock_price();
    case FLIP_VERB_BASH:
        return attack_price();
    default:
        return combat_use_object_cost(hero, target->obj);
    }
}

// How many steps it takes to get to where it can be done. `add_attack` counts
// those to an attack.
static int steps_to(const FlipTarget* target)
{
    int64_t hero = flip_hero();

    if (target->verb == FLIP_VERB_ATTACK || target->verb == FLIP_VERB_LOOK) {
        return 0;
    }

    if (target->verb == FLIP_VERB_BASH && anim_target_in_weapon_range_of(hero, target->obj)) {
        return 0;
    }

    if (target->verb == FLIP_VERB_TAKE || target->verb == FLIP_VERB_ENTER) {
        return target->distance == 0 ? 0 : anim_path_length_to_tile(hero, target->loc);
    }

    return target->distance <= 1 ? 0 : anim_straight_path_length_to_tile(hero, target->loc);
}

// The chance, and the way to where the weapon works.
static void add_attack(const FlipTarget* target, FlipPrice* price)
{
    bool ranged = is_ranged(item_wield_get(flip_hero(), ITEM_INV_LOC_WEAPON));
    const char* trouble;
    FlipShot shot;

    price->chance = flip_fight_chance(target->obj, flip_fight_part(), &trouble);
    if (reload_wielded_out_of_ammo(flip_hero())) {
        price->trouble = "No ammunition";
        return;
    }

    flip_shot_find(target->obj, &shot);
    price->steps = shot.steps;
    price->points = shot.door_points;

    if (shot.kind == FLIP_SHOT_NEVER) {
        // From between two tiles, on the way to a blow, the engine finds none.
        if (flip_is_busy(flip_hero())) {
            return;
        }
        price->trouble = trouble != NULL ? trouble : "No way there";
        price->no_way = true;
    } else if (shot.kind == FLIP_SHOT_AFTER_WALK && ranged) {
        // Only from over there could anyone say how good the chance is.
        price->walks_closer = true;
        price->chance = -1;
        price->place = shot.place;
    }
}

// Loading, throwing, and using what's within reach work from the ground too.
static bool starts_on_feet(const FlipTarget* target, int steps)
{
    if (target->verb == FLIP_VERB_ATTACK) {
        return !flip_fight_must_reload() && !flip_shot_is_throw();
    }
    if (target->verb == FLIP_VERB_BASH) {
        return true;
    }

    return steps > 0;
}

bool flip_fight_price(const FlipTarget* target, FlipPrice* price)
{
    int points = flip_fight_points();
    int again;

    SDL_zerop(price);
    price->chance = -1;
    if (target == NULL) {
        return false;
    }

    if (target->verb == FLIP_VERB_ATTACK && !flip_fight_must_reload()) {
        add_attack(target, price);
    }

    if (!flip_fight_is_our_turn()) {
        return false;
    }

    price->steps += steps_to(target);
    again = action_price(target);
    price->points += again + price->steps * flip_fight_step_cost();
    if (starts_on_feet(target, price->steps)) {
        price->gets_up = flip_fight_get_up_price() > 0;
        price->points += flip_fight_get_up_price();
    }

    price->can_pay = combat_can_pay_action_points(flip_hero(), price->points);
    price->left = SDL_max(points - price->points, 0);
    price->more = again > 0 ? price->left / again : 0;
    price->fatigue = flip_fight_missing_fatigue(price->points);

    if (target->verb == FLIP_VERB_BASH && flip_fight_must_reload()) {
        price->trouble = "Load it first";
    }

    // Loading can be spread over several turns.
    if (target->verb == FLIP_VERB_ATTACK && flip_fight_must_reload()) {
        price->can_pay = points > 0;
        price->more = 0;
    }

    return true;
}

int flip_fight_missing_fatigue(int points)
{
    return combat_can_pay_action_points(flip_hero(), points) && flip_fight_points() < points ? 2 : 0;
}

const char* flip_fight_refusal(const FlipPrice* price)
{
    if (price->trouble != NULL) {
        return price->trouble;
    }

    return price->can_pay ? NULL : "Not enough AP";
}

// ----- Aiming at a body part -----

// From top to bottom.
static const int parts[] = { HIT_LOC_HEAD, HIT_LOC_TORSO, HIT_LOC_ARM, HIT_LOC_LEG };

bool flip_fight_has_parts(void)
{
    return !flip_shot_is_throw() || called_shot_throws_enabled();
}

int flip_fight_part(void)
{
    return flip_fight_has_parts() ? part : HIT_LOC_TORSO;
}

void flip_fight_aim_at(int new_part)
{
    const FlipTarget* target = flip_target();

    part = new_part;
    part_for = target != NULL ? target->obj : OBJ_HANDLE_NULL;
    flip_redraw();
}

void flip_fight_aim_step(int step)
{
    int count = SDL_arraysize(parts);
    int index;

    if (!flip_fight_has_parts()) {
        flip_notice_add(flip_color_gold, "A thrown weapon hits where it hits.");
        return;
    }

    for (index = 0; index < count && parts[index] != part; index++) {
    }

    flip_fight_aim_at(parts[SDL_clamp(index + step, 0, count - 1)]);
}

const char* flip_fight_part_name(int which)
{
    switch (which) {
    case HIT_LOC_HEAD:
        return "Head";
    case HIT_LOC_ARM:
        return "Arms";
    case HIT_LOC_LEG:
        return "Legs";
    default:
        return "Anywhere";
    }
}

// Aiming at somebody's head doesn't carry over to the next one.
static void keep_part(void)
{
    const FlipTarget* target = flip_target();

    if (part != HIT_LOC_TORSO && (target == NULL || target->obj != part_for)) {
        part = HIT_LOC_TORSO;
        flip_redraw();
    }
}

// ----- The tiles the hero can still get to -----

// A map of the steps to every tile around the hero, -1 where there's no way.
typedef struct Reach {
    int64_t middle;
    int steps[REACH_SIZE][REACH_SIZE];
    int most;
    int count;
} Reach;

static Reach shown;
static Reach growing;

// The tiles whose neighbors haven't been looked at, in the order they were found.
static SDL_Point queue[REACH_SIZE * REACH_SIZE];
static int queue_start;
static int queue_end;

static bool is_growing;
static bool has_reach;
static float reach_seconds;

static int64_t tile_at(const Reach* reach, int column, int row)
{
    return LOCATION_MAKE(LOCATION_GET_X(reach->middle) + column - REACH, LOCATION_GET_Y(reach->middle) + row - REACH);
}

// What's left for steps, once the hero is on their feet.
static int points_on_feet(void)
{
    return SDL_max(flip_fight_points() - flip_fight_get_up_price(), 0);
}

int flip_fight_steps_left(void)
{
    return points_on_feet() / flip_fight_step_cost();
}

static void add_tile(int column, int row, int steps)
{
    growing.steps[row][column] = steps;
    growing.count++;
    queue[queue_end++] = (SDL_Point) { column, row };
}

static void start_growing(void)
{
    SDL_memset(growing.steps, -1, sizeof(growing.steps));
    growing.middle = flip_place_of(flip_hero());
    growing.most = SDL_min(flip_fight_steps_left(), REACH);
    growing.count = 0;

    queue_start = 0;
    queue_end = 0;
    add_tile(REACH, REACH, 0);
    is_growing = true;
}

static void look_beyond(SDL_Point tile)
{
    int64_t from = tile_at(&growing, tile.x, tile.y);
    int steps = growing.steps[tile.y][tile.x] + 1;
    int direction;

    if (steps > growing.most) {
        return;
    }

    for (direction = 0; direction < 8; direction++) {
        int64_t next;
        int column;
        int row;

        if (!location_in_dir(from, direction, &next)) {
            continue;
        }

        column = (int)(LOCATION_GET_X(next) - LOCATION_GET_X(growing.middle)) + REACH;
        row = (int)(LOCATION_GET_Y(next) - LOCATION_GET_Y(growing.middle)) + REACH;
        if (column < 0 || row < 0 || column >= REACH_SIZE || row >= REACH_SIZE || growing.steps[row][column] >= 0) {
            continue;
        }

        if (flip_can_step(from, direction)) {
            add_tile(column, row, steps);
        }
    }
}

static void grow(void)
{
    int budget = TILES_PER_FRAME;

    while (queue_start < queue_end && budget > 0) {
        look_beyond(queue[queue_start++]);
        budget--;
    }

    if (queue_start == queue_end) {
        is_growing = false;
        shown = growing;
        has_reach = true;
        flip_redraw();
    }
}

void flip_fight_show_reach(void)
{
    if (reach_seconds <= 0.0f) {
        has_reach = false;
        is_growing = false;
        growing.middle = 0;
    }
    reach_seconds = REACH_SECONDS;
}

static bool is_up_to_date(void)
{
    return growing.middle == flip_place_of(flip_hero())
        && growing.most == SDL_min(flip_fight_steps_left(), REACH);
}

static void tick_reach(float seconds)
{
    if (reach_seconds <= 0.0f) {
        return;
    }

    reach_seconds -= seconds;
    if (reach_seconds <= 0.0f || !flip_fight_is_our_turn()) {
        reach_seconds = 0.0f;
        flip_redraw();
        return;
    }

    if (!is_up_to_date()) {
        start_growing();
    }
    if (is_growing) {
        grow();
    }
}

static int steps_at(int column, int row)
{
    if (column < 0 || row < 0 || column >= REACH_SIZE || row >= REACH_SIZE) {
        return -1;
    }

    return shown.steps[row][column];
}

static void draw_edges(int column, int row, SDL_Color color)
{
    // Neighbors in the four directions that share a side.
    static const SDL_Point sides[4] = { { -1, 0 }, { 0, 1 }, { 1, 0 }, { 0, -1 } };
    int side;

    for (side = 0; side < 4; side++) {
        if (steps_at(column + sides[side].x, row + sides[side].y) < 0) {
            flip_tile_edge(tile_at(&shown, column, row), side * 2 + 1, color);
        }
    }
}

void flip_fight_draw_reach(void)
{
    static const SDL_Color with_attack = { 226, 184, 94, 44 };
    static const SDL_Color without = { 226, 184, 94, 14 };
    static const SDL_Color edge = { 226, 184, 94, 150 };
    int points;
    int step;
    int attack;
    int row;
    int column;

    if (reach_seconds <= 0.0f || !has_reach) {
        return;
    }

    points = points_on_feet();
    step = flip_fight_step_cost();
    attack = attack_price();

    for (row = 0; row < REACH_SIZE; row++) {
        for (column = 0; column < REACH_SIZE; column++) {
            int steps = shown.steps[row][column];

            if (steps < 0) {
                continue;
            }

            // Brighter where there's still enough left for an attack.
            flip_tile_fill(tile_at(&shown, column, row),
                points - steps * step >= attack ? with_attack : without);
            draw_edges(column, row, edge);
        }
    }
}

int flip_fight_reach_count(void)
{
    return reach_seconds > 0.0f && has_reach ? shown.count : 0;
}

// ----- Every frame -----

// ----- When it's over -----

static bool enemy_is_near(void)
{
    static FlipThing things[FLIP_MAX_THINGS];
    int count = flip_things_around(things, FLIP_MAX_THINGS);
    int index;

    for (index = 0; index < count; index++) {
        if (flip_is_enemy(things[index].obj)) {
            return true;
        }
    }

    return false;
}

// As the original allows it with a right click. The engine alone would let a hero
// who's out cold leave the fight, in the middle of someone else's turn.
bool flip_fight_can_leave(void)
{
    int64_t hero = flip_hero();

    return flip_in_combat()
        && critter_is_active(hero)
        && !critter_is_prone(hero)
        && (!flip_fight_is_on() || flip_fight_is_our_turn())
        && combat_can_exit_combat_mode(hero);
}

// After a fight, action points would only be in the way of looting. A fight the
// player just started is left alone: nobody has fought back yet.
static void put_weapon_away_when_over(float seconds)
{
    int64_t hero = flip_hero();

    if (hero == OBJ_HANDLE_NULL || !combat_critter_is_combat_mode_active(hero)) {
        was_fought = false;
        was_warned = false;
        return;
    }

    until_peace_look -= seconds;
    if (until_peace_look > 0.0f) {
        return;
    }
    until_peace_look = PEACE_LOOK_SECONDS;

    if (!combat_can_exit_combat_mode(hero)) {
        was_fought = true;
        peace_for = 0.0f;
        return;
    }

    if (!was_fought
        || flip_is_busy(hero)
        || !flip_fight_can_leave()
        || enemy_is_near()) {
        peace_for = 0.0f;
        return;
    }

    peace_for += PEACE_LOOK_SECONDS;
    if (peace_for >= PEACE_SECONDS) {
        combat_critter_deactivate_combat_mode(hero);
        flip_notice_add(flip_color_text, "The fight is over");
    }
}

void flip_fight_tick(float seconds)
{
    put_weapon_away_when_over(seconds);
    keep_part();
    end_turn_when_ready(seconds);
    tick_reach(seconds);
}

void flip_fight_reset(void)
{
    actor = OBJ_HANDLE_NULL;
    part = HIT_LOC_TORSO;
    end_turn_for = 0.0f;
    was_fought = false;
    was_warned = false;
    reach_seconds = 0.0f;
    has_reach = false;
}
