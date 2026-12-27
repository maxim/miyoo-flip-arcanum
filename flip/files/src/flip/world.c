#include <math.h>
#include <stdio.h>

#include "flip/aim.h"
#include "flip/battery.h"
#include "flip/camera.h"
#include "flip/errand.h"
#include "flip/fight.h"
#include "flip/fightlog.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/journey.h"
#include "flip/lastsave.h"
#include "flip/names.h"
#include "flip/notice.h"
#include "flip/opening.h"
#include "flip/page.h"
#include "flip/paint.h"
#include "flip/panels.h"
#include "flip/parts.h"
#include "flip/pointer.h"
#include "flip/strip.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/view.h"
#include "flip/walk.h"
#include "flip/weapons.h"
#include "game/combat.h"
#include "game/uap.h"
#include "ui/wmap_ui.h"

// Playing in the world: which button does what. What it does is in files of
// its own.

// Pushed further than this, the stick makes the hero run.
#define RUN 0.85f

// How long the tiles in reach and the body parts stay on the screen.
#define PARTS_SECONDS 2.0f

// A push from before the fight or from the turn before doesn't count until the stick
// has been let go: in turns every step costs. Neither does one from a page that has
// closed, where it moved something else.
static bool push_is_old;
static bool was_our_turn;
static bool was_in_turns;

// How long Y does nothing. It's "take all" in a body and "End turn" in a fight, and
// thumbs are quicker than eyes.
#define Y_REST_SECONDS 1.0f
static float y_rests;

// Whoever presses A through a fight isn't done pressing when it ends, and would begin
// to talk to somebody or to search a body. Not so if the player ended it.
#define A_REST_SECONDS 0.6f
static float a_rests;
static bool we_left;

// Y went down with nobody to fight. Holding it gets ready all the same.
static bool y_asks;
static bool was_in_combat;

// Whether R2 is held for aiming at a body part.
static bool r2_aims;

// Whether the player just comes from choosing a target, and not from a panel.
static bool was_aiming;

static bool in_game(void)
{
    return flip_hero() != OBJ_HANDLE_NULL;
}

// In real time the D-pad walks, so it only chooses a body part together with R2.
static bool could_aim_with_r2(void)
{
    return flip_in_combat() && !flip_fight_is_on();
}

// ----- Buttons -----

// With Select held, some buttons are shortcuts.
static bool press_with_select(FlipButton button)
{
    if (!flip_pad.held[FLIP_SELECT]) {
        return false;
    }

    switch (button) {
    case FLIP_L1:
        wmap_ui_open();
        break;
    case FLIP_R2:
        flip_quick_save();
        break;
    case FLIP_L2:
        flip_last_save_load();
        break;
    default:
        return false;
    }

    flip_button_used(FLIP_SELECT);
    flip_button_used(button);
    return true;
}

// What the player chose with L1 since then is meant, however soon.
static bool is_from_fight(void)
{
    bool just_ended = was_in_combat && !flip_in_combat() && !we_left;

    return (just_ended || a_rests > 0.0f) && !flip_target_was_picked();
}

// Whom the question is about.
static int64_t asked_about;

static void attack_bystander(void)
{
    if (flip_target_pick(asked_about)) {
        flip_target_act();
    }
}

// Attacking somebody who only stands by may turn a whole town against the hero.
static bool asks_first(void)
{
    const FlipTarget* target = flip_target();
    char title[96];

    if (target == NULL || !flip_is_bystander(target) || flip_fight_must_reload()
        || (flip_fight_is_on() && !flip_fight_is_our_turn())) {
        return false;
    }

    asked_about = target->obj;
    SDL_snprintf(title, sizeof(title), "Attack %s?", target->name);
    flip_ask(title, "They aren't fighting you. Whoever sees it may turn on you.", "Leave them alone", "Attack", attack_bystander);
    return true;
}

static void act(void)
{
    if (is_from_fight() || asks_first()) {
        return;
    }

    if (flip_target() != NULL || !flip_pointer_is_shown()) {
        flip_target_act();
    } else {
        // On the ground: the hero goes there.
        flip_usual_press(FLIP_A);
    }
}

static void put_weapon_away(void)
{
    if (flip_fight_can_leave()) {
        combat_critter_deactivate_combat_mode(flip_hero());
        we_left = true;
    }
}

// One thing at a time, from what was started last to the weapon in hand.
static void step_back(void)
{
    if (flip_pointer_is_shown() || flip_camera_is_away()) {
        flip_pointer_hide();
        flip_camera_return();
        return;
    }

    if (flip_target_is_waiting() || flip_is_busy(flip_hero())) {
        flip_target_let_go();
        flip_hero_stop();
        return;
    }

    if (flip_target_was_picked() && !flip_in_combat()) {
        flip_target_let_go();
        return;
    }

    put_weapon_away();
}

static void start_fight(void)
{
    flip_opening_is_ours();
    combat_critter_activate_combat_mode(flip_hero());
    flip_target_fight_begins();
}

static bool enemy_is_near(void)
{
    const FlipTarget* target;
    int index;

    for (index = 0; (target = flip_target_at(index)) != NULL; index++) {
        if (target->enemy && target->seen) {
            return true;
        }
    }

    return false;
}

static void fight_or_end_turn(void)
{
    y_asks = false;
    if (y_rests > 0.0f) {
        return;
    }

    if (flip_fight_is_on()) {
        flip_target_stop_waiting();
        flip_parts_hide();
        flip_fight_end_turn();
    } else if (!flip_in_combat()) {
        // With nobody to fight, it takes holding Y.
        y_asks = !enemy_is_near();
        if (!y_asks) {
            start_fight();
        }
    } else {
        put_weapon_away();
    }
}

// Looking for somebody else or from further away starts nothing.
static bool only_looks(FlipButton button)
{
    return button == FLIP_L1 || button == FLIP_L3 || button == FLIP_R3;
}

static bool press(FlipButton button)
{
    // "Any button stops you", so that's all A does then.
    bool stops_walk = button == FLIP_A && flip_journey_is_on();

    if (flip_opening_refuses(button)) {
        flip_button_used(button);
        return true;
    }
    flip_opening_go_on();

    if (!only_looks(button)) {
        flip_errand_forget();
    }

    if (press_with_select(button)) {
        return true;
    }

    switch (button) {
    case FLIP_A:
        // Or the last word of a conversation would start the next one.
        if (!stops_walk && !flip_layer_is_double_a()) {
            act();
        }
        return true;
    case FLIP_B:
        step_back();
        return true;
    case FLIP_X:
        flip_key(SDL_SCANCODE_I);
        return true;
    case FLIP_Y:
        fight_or_end_turn();
        return true;
    case FLIP_L1:
        flip_camera_show_target();
        flip_target_next(1);
        return true;
    case FLIP_L3:
        flip_view_zoom(-1);
        return true;
    case FLIP_R3:
        flip_view_zoom(1);
        return true;
    case FLIP_R1:
    case FLIP_L2:
    case FLIP_R2:
    case FLIP_SELECT:
        // These also do something when they're held.
        return true;
    default:
        return false;
    }
}

static void tap(FlipButton button)
{
    // These only do something now, and A may have come in between.
    if (button != FLIP_A && !only_looks(button)) {
        flip_errand_forget();
    }

    switch (button) {
    case FLIP_R1:
        flip_actions_open();
        break;
    case FLIP_L2:
        flip_quick_action();
        break;
    case FLIP_R2:
        flip_weapon_tap();
        break;
    case FLIP_SELECT:
        flip_quick_panels_open();
        break;
    case FLIP_Y:
        if (y_asks && !flip_in_combat()) {
            flip_notice_add(flip_color_text, "No enemy here. Hold Y to get ready to fight.");
        }
        break;
    default:
        break;
    }
}

static void hold(FlipButton button)
{
    switch (button) {
    case FLIP_L1:
        // Only the names were wanted, and not the next target.
        flip_target_undo_next();
        flip_names_show(true);
        break;
    case FLIP_L2:
        flip_quick_action_choose();
        break;
    case FLIP_R2:
        // In a fight in real time the D-pad may still follow, for a body part. So
        // there it's letting go that counts.
        if (!could_aim_with_r2()) {
            flip_next_weapon();
        }
        break;
    case FLIP_Y:
        if (y_asks && !flip_in_combat()) {
            start_fight();
        }
        break;
    case FLIP_SELECT:
        flip_guide_open();
        break;
    default:
        break;
    }
}

static void release(FlipButton button)
{
    switch (button) {
    case FLIP_L1:
        flip_names_show(false);
        break;
    case FLIP_R1:
        // Held for a slower pointer, which then didn't move. `point_slowly` hears of
        // it otherwise.
        flip_actions_open();
        break;
    case FLIP_R2:
        if (could_aim_with_r2()) {
            flip_next_weapon();
        }
        break;
    default:
        break;
    }
}

// In a fight the D-pad chooses whom to attack, and where. Otherwise it walks,
// which `walk` does.
static void step(int dx, int dy)
{
    // Whoever was walking already just goes on.
    if (flip_pad.held[FLIP_R2] && could_aim_with_r2() && !flip_step_is_repeat()) {
        r2_aims = true;
        flip_button_used(FLIP_R2);
    }

    // Held for walking, until the fight began.
    if (!(flip_fight_is_on() || r2_aims) || (push_is_old && flip_step_is_repeat())) {
        return;
    }
    flip_opening_go_on();

    if (dx != 0) {
        flip_camera_show_target();
        flip_target_beside(dx);
    } else {
        flip_fight_aim_step(dy);
        flip_parts_show(PARTS_SECONDS);
    }
}

// ----- Every frame -----

static FlipStick dpad(void)
{
    FlipStick stick = { 0.0f, 0.0f };

    if (flip_fight_is_on() || r2_aims) {
        return stick;
    }

    stick.x = (float)(flip_pad.held[FLIP_RIGHT] - flip_pad.held[FLIP_LEFT]);
    stick.y = (float)(flip_pad.held[FLIP_DOWN] - flip_pad.held[FLIP_UP]);
    return stick;
}

static bool is_pushed(void)
{
    return flip_pad.left.x != 0.0f || flip_pad.left.y != 0.0f
        || flip_pad.held[FLIP_LEFT] || flip_pad.held[FLIP_RIGHT] || flip_pad.held[FLIP_UP] || flip_pad.held[FLIP_DOWN];
}

static void look_for_old_push(void)
{
    bool in_turns = flip_fight_is_on();
    bool our_turn = flip_fight_is_our_turn();

    if ((in_turns && !was_in_turns) || (was_our_turn && !our_turn) || flip_opening_begins()) {
        push_is_old = true;
    }
    was_in_turns = in_turns;
    was_our_turn = our_turn;

    if (!is_pushed()) {
        push_is_old = false;
    }
}

static void walk(float seconds)
{
    FlipStick stick = flip_pad.left;
    bool run = sqrtf(stick.x * stick.x + stick.y * stick.y) > RUN;

    if (stick.x == 0.0f && stick.y == 0.0f) {
        stick = dpad();
        run = false;
    }

    look_for_old_push();
    if (push_is_old) {
        stick = (FlipStick) { 0.0f, 0.0f };
    }

    if (stick.x != 0.0f || stick.y != 0.0f) {
        flip_opening_go_on();
        flip_pointer_hide();
        flip_camera_return();
        flip_target_stop_waiting();
        flip_fight_show_reach();
    }

    flip_walk(stick, run, seconds);
}

static void rest_buttons(float seconds)
{
    bool in_combat = flip_in_combat();

    a_rests = SDL_max(a_rests - seconds, 0.0f);
    y_rests = SDL_max(y_rests - seconds, 0.0f);
    if (was_in_combat && !in_combat && !we_left) {
        a_rests = A_REST_SECONDS;
    }
    we_left = false;
    if ((was_in_combat && !in_combat) || flip_target_found_nothing()) {
        y_rests = Y_REST_SECONDS;
    }
    was_in_combat = in_combat;
}

// R1 with the stick slows the pointer down, and then it isn't about the actions.
static void point_slowly(void)
{
    if (flip_pad.held[FLIP_R1] && (flip_pad.right.x != 0.0f || flip_pad.right.y != 0.0f)) {
        flip_button_used(FLIP_R1);
    }
}

static void tick(float seconds)
{
    r2_aims = r2_aims && flip_pad.held[FLIP_R2];
    rest_buttons(seconds);
    point_slowly();
    flip_camera_look_with_pointer(seconds);
    walk(seconds);

    flip_fight_tick(seconds);
    flip_target_tick(seconds);
    flip_parts_tick(seconds);
    flip_weapons_tick();
    flip_strip_tick(seconds);
}

static void enter(void)
{
    flip_pointer_hide();
    push_is_old = true;
    if (!was_aiming) {
        y_rests = Y_REST_SECONDS;
    }
}

static void leave(void)
{
    was_aiming = flip_layer_top() == &flip_aim_layer;
    flip_errand_forget();
    flip_walk_stop();
    flip_names_show(false);
    flip_parts_hide();
    flip_target_hide();
}

// ----- On the screen -----

static void draw(void)
{
    int top;

    flip_fight_draw_reach();
    flip_strip_draw_heads();
    flip_names_draw();
    flip_parts_draw();

    top = flip_strip_draw();
    flip_fightlog_draw(top - 6);
    flip_battery_draw();
}

static void describe(char* text, size_t size)
{
    char prompt[256];

    flip_strip_text(prompt, sizeof(prompt));
    snprintf(text, size, "prompt=%s", prompt);
}

const FlipLayer flip_world_layer = {
    .name = "world",
    .active = in_game,
    .view = FLIP_VIEW_WORLD,
    .pointer = true,
    .enter = enter,
    .leave = leave,
    .press = press,
    .tap = tap,
    .hold = hold,
    .release = release,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = flip_guide_world,
    .describe = describe,
};
