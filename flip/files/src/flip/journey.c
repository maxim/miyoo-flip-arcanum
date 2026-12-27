#include "flip/journey.h"

#include <SDL3/SDL.h>
#include <tig/tig.h>

#include "flip/fight.h"
#include "flip/glide.h"
#include "flip/grounds.h"
#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/pad.h"
#include "flip/paint.h"
#include "flip/route.h"
#include "flip/step.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/anim.h"
#include "game/critter.h"
#include "game/location.h"
#include "game/map.h"

// The route is walked in stretches that the engine's own search can cover, so
// it goes around whoever stands in the way. The next one comes before the end of
// this one, or the hero would halt each time.
#define STRETCH 12
#define EARLY 4

// A longer way around isn't what somebody meant who only wanted to open a chest.
#define AROUND_TILES 60

// How far off the route the hero may get while going around somebody.
#define ASTRAY 6

// Looking for the way may take this much of each frame. The hero stands still
// meanwhile, so nobody sees the steps in between.
#define SEARCH_MS 20

// Standing for this long means that something is in the way.
#define STUCK_MS 900

// After this many tiles, whoever was in the way is far behind.
#define PAST_TILES 8

typedef enum State {
    STATE_OFF,
    STATE_SEARCHING,
    STATE_WALKING,
} State;

static State state;
static int64_t goal; // or 0 for the end of the town
static bool (*leads_on)(int64_t sector);
static void (*when_arrived)(void);
static int map;

// How many tiles of the route are done, and to where the hero was sent.
static int done;
static int sent_to;
static int64_t sent_tile; // or 0

static int64_t last_place;
static SDL_Point last_point; // between two tiles as well
static Uint64 moved_at;
static bool has_tried_again;
static int tiles_since; // then

// A button was pressed since the hero set out.
static bool was_pressed;

// The stick was pushed already then, so it has to be let go first.
static bool stick_is_old;

static Uint64 searched_for;

// How long the way may be, or 0. And whether the last one ended because there's no way.
static int most_tiles;
static bool has_failed;

static void say(const char* text)
{
    flip_notice_clear();
    flip_notice_add_important(flip_color_text, text);
}

static bool is_stick_pushed(void)
{
    return flip_pad.left.x != 0.0f || flip_pad.left.y != 0.0f;
}

static void search(void)
{
    int64_t here = flip_place_of(flip_hero());

    if (goal != 0) {
        flip_route_begin(here, goal);
    } else {
        flip_route_begin_out_of_town(here, leads_on);
    }
    state = STATE_SEARCHING;
    searched_for = 0;
}

// Returns true once it's done.
static bool go_on_searching(void)
{
    Uint64 start = SDL_GetTicks();
    bool is_done = flip_route_search(SEARCH_MS);

    searched_for += SDL_GetTicks() - start;
    if (is_done) {
        tig_debug_printf("Flip: a way of %d tiles, found in %d ms\n", flip_route_length(), (int)searched_for);
    }

    return is_done;
}

static void begin(int64_t loc)
{
    if (flip_in_combat()) {
        say("Not with your weapon drawn.");
        return;
    }

    goal = loc;
    map = map_current_map();
    has_tried_again = false;
    was_pressed = false;
    stick_is_old = is_stick_pushed();
    has_failed = false;
    sent_tile = 0;
    search();
    say("Looking for the way...");
}

void flip_journey_start(int64_t loc)
{
    when_arrived = NULL;
    most_tiles = 0;
    begin(loc);
}

void flip_journey_go_around(int64_t loc)
{
    when_arrived = NULL;
    most_tiles = AROUND_TILES;
    begin(loc);
}

bool flip_journey_failed(void)
{
    return has_failed;
}

void flip_journey_leave_town(bool (*leads_there)(int64_t sector), void (*arrived)(void))
{
    leads_on = leads_there;
    when_arrived = arrived;
    most_tiles = 0;
    begin(0);
}

bool flip_journey_is_on(void)
{
    return state != STATE_OFF;
}

void flip_journey_forget(void)
{
    state = STATE_OFF;
    flip_route_forget();
}

// ----- What stops it -----

// Each press counts, however short: in a slow frame a button may be let go again
// before we get to look at it.
void flip_journey_pressed(void)
{
    was_pressed = true;
}

static bool is_stopped_by_hand(void)
{
    stick_is_old = stick_is_old && is_stick_pushed();

    return was_pressed || (is_stick_pushed() && !stick_is_old);
}

// Only the walk we sent the hero on. If they've begun something else since, such as an
// attack, that goes on.
static void stop_our_walk(int64_t hero)
{
    if (sent_tile != 0 && flip_step_goes_to(hero, sent_tile)) {
        flip_hero_stop();
    }
}

static void give_up(const char* why)
{
    flip_hero_stop();
    flip_journey_forget();
    has_failed = true;
    say(why);
}

// ----- Walking -----

static void send(int64_t hero)
{
    int next = SDL_min(done + STRETCH, flip_route_length());

    if (next == sent_to) {
        return;
    }

    sent_to = next;
    sent_tile = flip_route_tile(next - 1);
    if (critter_encumbrance_level_get(hero) < ENCUMBRANCE_LEVEL_SIGNIFICANT) {
        anim_goal_run_to_tile(hero, sent_tile);
    } else {
        anim_goal_move_to_tile(hero, sent_tile);
    }
}

// The furthest tile of this stretch that's right here. Going around somebody,
// the hero comes back to the route a bit later.
static void see_how_far(int64_t here)
{
    int nearest = done;
    int64_t distance = ASTRAY;
    int index;

    for (index = done; index < SDL_min(done + STRETCH, flip_route_length()); index++) {
        int64_t away = location_dist(here, flip_route_tile(index));

        if (away <= distance) {
            nearest = index + 1;
            distance = away;
        }
    }

    // Next to a tile isn't on it yet, but it's no use going back for it.
    done = distance <= 1 ? nearest : done;
}

static void arrive(void)
{
    void (*arrived)(void) = when_arrived;
    bool is_there = flip_route_arrives();

    flip_journey_forget();
    if (!is_there) {
        say("This is as near as you can get.");
    } else if (arrived != NULL) {
        // "Leaving the town" isn't true any more.
        flip_notice_clear();
        arrived();
    }
}

static void try_again(void)
{
    if (has_tried_again) {
        give_up("Something is in your way here.");
        return;
    }

    // Followers make room. Others may be gone by the time there's another way.
    flip_walk_ask_room(flip_route_tile(SDL_min(done, flip_route_length() - 1)));
    has_tried_again = true;
    tiles_since = 0;
    search();
}

static void walk(int64_t hero)
{
    int64_t here = flip_place_of(hero);
    SDL_Point point = flip_map_point_of(hero);
    Uint64 now = SDL_GetTicks();

    if (here != last_place) {
        last_place = here;
        see_how_far(here);
        has_tried_again = has_tried_again && ++tiles_since < PAST_TILES;
    }

    // A single step can take this long on the Flip, for somebody who can't run.
    if (point.x != last_point.x || point.y != last_point.y) {
        last_point = point;
        moved_at = now;
    }

    if (here == flip_route_tile(flip_route_length() - 1)) {
        arrive();
    } else if (now - moved_at > STUCK_MS) {
        try_again();
    } else if (sent_to == 0 || (sent_to < flip_route_length() && sent_to - done <= EARLY)) {
        send(hero);
    }
}

static const char* why_not(void)
{
    if (flip_route_arrives()) {
        return "You're there already.";
    }
    if (goal != 0) {
        return "There's no way there from here.";
    }

    return leads_on != NULL
        ? "Nobody gets there from this side of the water or the mountains. Look for a bridge or a pass."
        : "There's no way out of here.";
}

static void set_out(int64_t hero)
{
    if (flip_route_length() == 0) {
        give_up(why_not());
        return;
    }
    if (most_tiles > 0 && (flip_route_length() > most_tiles || !flip_route_arrives())) {
        give_up("You can't get to that.");
        return;
    }

    if (!has_tried_again) {
        say(goal != 0 ? "On your way. Any button stops you." : "Leaving the town. Any button stops you.");
    }

    state = STATE_WALKING;
    done = 0;
    sent_to = 0;
    last_place = flip_place_of(hero);
    moved_at = SDL_GetTicks();
}

void flip_journey_tick(void)
{
    int64_t hero = flip_hero();

    if (state == STATE_OFF) {
        return;
    }

    // Another map means that a door or stairs were on the way. They end the walk.
    if (hero == OBJ_HANDLE_NULL || map_current_map() != map) {
        flip_journey_forget();
        return;
    }

    if (flip_layer_scene() != &flip_world_layer || flip_in_combat() || !critter_is_active(hero)) {
        stop_our_walk(hero);
        flip_journey_forget();
        return;
    }

    if (is_stopped_by_hand()) {
        flip_hero_stop();
        flip_journey_forget();
        flip_notice_clear();
        return;
    }

    if (state == STATE_WALKING) {
        walk(hero);
    } else if (go_on_searching()) {
        set_out(hero);
    }
}
