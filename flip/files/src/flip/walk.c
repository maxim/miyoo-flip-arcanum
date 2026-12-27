#include "flip/walk.h"

#include <math.h>

#include "flip/cross.h"
#include "flip/detour.h"
#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/half.h"
#include "flip/legs.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/step.h"
#include "flip/things.h"
#include "game/anim.h"
#include "game/critter.h"
#include "game/location.h"
#include "game/map.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/tile.h"
#include "game/trap.h"

// The hero always has this many tiles ahead, so they don't halt at each one.
#define TILES_AHEAD 2

// This much further than its border before the direction changes.
#define KEEP_DEGREES 8.0f

// The hero finishes the last step at this pace, so nobody waits for it.
#define LAST_STEP_PACE 0.5f

// And at this one if they've got too far by tapping. The engine takes the first picture of
// each new walk at once, so they win a little with every tap.
#define SLOWEST_PACE 1.5f

// How long a friend gets to make room, before they're asked again.
#define PATIENCE_SECONDS 0.5f

// Where something is in the way, how long until we look around again. People move.
#define LOOK_AGAIN_SECONDS 0.25f

// How far a spell throws somebody, see AG_KNOCKBACK in magictech.c.
#define BLOW_TILES 4

// A wall this long isn't something small, so the hero goes along it, unless the
// way around is as short as this.
#define LONG_WALL 5
#define SHORT_DETOUR 35

static bool walking;
static int direction = -1;
static int64_t goal;

// A door that didn't open. It isn't tried again until the stick is let go.
static int64_t stuck_door;

// One that didn't open the first time. Something else may have stopped the hero
// there, such as a blow, so it gets a second try.
static int64_t tried_door;

// Which way we last went around something, so the hero doesn't dither.
static int side = 1;

// The way around something small, and how far along the hero is. It's kept to
// the end, or they'd turn round in the middle of it whenever another way looks
// shorter.
static FlipDetour detour;
static int detour_step;
static int64_t detour_place; // where that step begins
static int detour_wanted = -1; // which way the stick points meanwhile, or -1

// Where something was in the way, which way the stick pointed, and which way we
// chose, or -1. Looking for a way takes too long to do it every frame.
static int64_t looked_from;
static int looked_wanted;
static int looked_towards;
static float look_again;

static float patience;

static bool is_in_doorway;

static bool was_held;

// The stick was let go, and the hero finishes the last step, which ends here.
static bool is_ending;
static int64_t ending_at;
static float pace = LAST_STEP_PACE;

// How far they're ahead of somebody who had walked all along, in milliseconds, and never more
// than one step. Standing brings it back to 0.
static float ahead_ms;

// The pace of the picture while the engine's hero stands (half.h).
static float picture_pace = 1.0f;

// The push that turned them back while they left a half, or -1. It does nothing more until the
// picture has arrived, or one short push would send them back and then off to a third tile.
static int spent = -1;

// Whose all of this is, and where they were a frame ago.
static int64_t whose;
static int64_t place;
static int map;

// How long a pixel takes them at the ordinary pace, and how long this frame is.
static float pixel_ms;
static float frame_ms;

// ----- Directions -----

// Walls and streets run at 27 degrees on the screen, and that's where the thumb
// pushes to follow them. With eight equal parts, that would be on the border
// between sideways and slanted. So sideways gets less, and up and down more.
typedef struct Sector {
    float middle; // in degrees from up, clockwise
    float half;
} Sector;

static const Sector sectors[8] = {
    { 0.0f, 27.0f },
    { 49.5f, 22.5f },
    { 90.0f, 18.0f },
    { 130.5f, 22.5f },
    { 180.0f, 27.0f },
    { 229.5f, 22.5f },
    { 270.0f, 18.0f },
    { 310.5f, 22.5f },
};

static bool is_in_sector(float degrees, int direction, float more)
{
    float away = remainderf(degrees - sectors[direction].middle, 360.0f);

    return fabsf(away) <= sectors[direction].half + more;
}

int flip_direction_of(FlipStick stick, int last)
{
    float degrees = atan2f(stick.x, -stick.y) * 180.0f / SDL_PI_F;
    int direction;

    if (last >= 0 && is_in_sector(degrees, last, KEEP_DEGREES)) {
        return last;
    }

    for (direction = 0; direction < 7; direction++) {
        if (is_in_sector(degrees, direction, 0.0f)) {
            break;
        }
    }

    return direction;
}

FlipStick flip_walk_heading(void)
{
    // On the screen a tile is twice as wide as it's tall.
    static const FlipStick headings[8] = {
        { 0.0f, -1.0f },
        { 0.894f, -0.447f },
        { 1.0f, 0.0f },
        { 0.894f, 0.447f },
        { 0.0f, 1.0f },
        { -0.894f, 0.447f },
        { -1.0f, 0.0f },
        { -0.894f, -0.447f },
    };

    return walking && direction >= 0 ? headings[direction] : (FlipStick) { 0.0f, 0.0f };
}

// ----- What's in the way -----

// Also the one the hero may cross now: the stick still has to push against it.
static bool is_known_trap(int64_t loc)
{
    return trap_known_at(flip_hero(), loc) || flip_crosses_trap(flip_hero(), loc);
}

// The same tests as the engine's own `anim_tile_is_blocked`, except that nobody
// climbs through a window just because the stick points there.
static unsigned int obstacles(int64_t hero)
{
    unsigned int flags = OBJ_TRAVERSAL_WINDOW_BLOCKS;

    if (!critter_can_open_portals(hero)
        || (obj_field_int32_get(hero, OBJ_F_SPELL_FLAGS) & OSF_POLYMORPHED) != 0) {
        flags |= OBJ_TRAVERSAL_PORTAL_BLOCKS;
    }

    return flags;
}

// Whether nothing solid is in the way of this step.
static bool is_open(int64_t from, int towards)
{
    int64_t hero = flip_hero();
    int64_t next;

    return location_in_dir(from, towards, &next)
        && !tile_is_blocking(next, false)
        && !object_traversal_is_blocked(hero, from, towards, obstacles(hero), NULL);
}

bool flip_can_step(int64_t from, int towards)
{
    int64_t next;

    return is_open(from, towards)
        && location_in_dir(from, towards, &next)
        && !is_known_trap(next);
}

static int64_t door_between(int64_t from, int towards)
{
    int64_t door = OBJ_HANDLE_NULL;

    if (!object_traversal_check_blocking_door(flip_hero(), from, towards, 0, &door)) {
        return OBJ_HANDLE_NULL;
    }

    return door;
}

// A door we've tried already, or one the hero knows to be trapped.
static bool is_shut_for_us(int64_t from, int towards)
{
    int64_t door = door_between(from, towards);

    return door != OBJ_HANDLE_NULL
        && (door == stuck_door || (obj_field_int32_get(door, OBJ_F_FLAGS) & OF_TRAP_SPOTTED) != 0);
}

static bool is_clear(int64_t from, int towards)
{
    return flip_can_step(from, towards) && !is_shut_for_us(from, towards);
}

// Who lives and stands on this tile, ours or not.
static int64_t someone_at(int64_t loc, bool ours)
{
    ObjectList critters;
    ObjectNode* node;
    int64_t found = OBJ_HANDLE_NULL;

    object_list_location(loc, OBJ_TM_CRITTER, &critters);
    for (node = critters.head; node != NULL; node = node->next) {
        if (flip_is_ours(node->obj) == ours && node->obj != flip_hero() && !critter_is_dead(node->obj)) {
            found = node->obj;
        }
    }
    object_list_destroy(&critters);

    return found;
}

// One of our own people, if it's only them in the way of this step. At a slant,
// a step also takes some room of the tiles to its left and right.
static int64_t friend_in_way(int64_t from, int towards)
{
    int64_t hero = flip_hero();
    int64_t friend = OBJ_HANDLE_NULL;
    int reach = towards % 2 == 0 ? 1 : 0;
    int turn;

    if (flip_fight_is_on() || is_shut_for_us(from, towards)
        || object_traversal_is_blocked(hero, from, towards, obstacles(hero) | OBJ_TRAVERSAL_IGNORE_CRITTERS, NULL)) {
        return OBJ_HANDLE_NULL;
    }

    for (turn = -reach; turn <= reach; turn++) {
        int64_t loc;

        if (!location_in_dir(from, (towards + turn + 8) % 8, &loc) || someone_at(loc, false) != OBJ_HANDLE_NULL
            || (turn == 0 && (tile_is_blocking(loc, false) || is_known_trap(loc)))) {
            return OBJ_HANDLE_NULL;
        }
        if (friend == OBJ_HANDLE_NULL) {
            friend = someone_at(loc, true);
        }
    }

    return friend;
}

// Our own people make room.
static void ask_friend(int64_t hero, int64_t friend)
{
    if (friend != OBJ_HANDLE_NULL && patience <= 0.0f) {
        patience = PATIENCE_SECONDS;
        anim_goal_please_move(hero, friend);
    }
}

bool flip_walk_ask_room(int64_t loc)
{
    int64_t friend = someone_at(loc, true);
    int64_t beside;
    int towards;

    for (towards = 0; towards < 8 && friend == OBJ_HANDLE_NULL; towards++) {
        if (location_in_dir(loc, towards, &beside)) {
            friend = someone_at(beside, true);
        }
    }

    ask_friend(flip_hero(), friend);
    return friend != OBJ_HANDLE_NULL;
}

// Boxed in, the hero needs whoever stands in the only way out to step aside,
// wherever the stick points.
static void ask_who_boxes_in(int64_t hero, int64_t here)
{
    int64_t friend = OBJ_HANDLE_NULL;
    int towards;

    for (towards = 0; towards < 8; towards++) {
        if (is_clear(here, towards)) {
            return;
        }
        if (friend == OBJ_HANDLE_NULL) {
            friend = friend_in_way(here, towards);
        }
    }

    ask_friend(hero, friend);
}

// ----- Finding a way -----

// How many tiles are clear in this direction, up to `most`.
static int clear_tiles(int64_t from, int towards, int most)
{
    int count = 0;

    while (count < most && is_clear(from, towards)) {
        // Beyond a door is far enough: it has to open first.
        bool door = door_between(from, towards) != OBJ_HANDLE_NULL;

        location_in_dir(from, towards, &from);
        count++;
        if (door) {
            break;
        }
    }

    return count;
}

static bool has_door(int64_t loc)
{
    ObjectList doors;
    bool found;

    object_list_location(loc, OBJ_TM_PORTAL, &doors);
    found = doors.head != NULL;
    object_list_destroy(&doors);

    return found;
}

// Nobody goes through a door just to get around something. But if the hero is in
// a doorway already, the other half of the door may be the one that's free.
static FlipWay way_there(int64_t from, int towards)
{
    if (is_clear(from, towards)) {
        return door_between(from, towards) == OBJ_HANDLE_NULL || is_in_doorway ? FLIP_WAY_FREE : FLIP_WAY_SHUT;
    }

    return friend_in_way(from, towards) != OBJ_HANDLE_NULL ? FLIP_WAY_FRIEND : FLIP_WAY_SHUT;
}

static void remember_side(int wanted, int towards)
{
    int turn = (towards - wanted + 12) % 8 - 4;

    if (turn != 0 && turn != -4) {
        side = turn > 0 ? 1 : -1;
    }
}

// Half to one side, along a wall. Gives the direction, or -1.
static int slide(int64_t here, int wanted, int most, int* tiles)
{
    int near = (wanted + side + 8) % 8;
    int other = (wanted - side + 8) % 8;
    int near_tiles = clear_tiles(here, near, most);
    int other_tiles = clear_tiles(here, other, most);

    *tiles = SDL_max(near_tiles, other_tiles);
    if (*tiles == 0) {
        return -1;
    }

    return near_tiles >= other_tiles ? near : other;
}

// Straight on if that's possible, then around what's in the way, or along the
// wall. Gives the direction and for how many tiles, or -1. If that's a way around,
// `around` has all of it.
static int find_way(int64_t here, int wanted, int most, int* tiles, FlipDetour* around)
{
    int along;

    around->count = 0;
    *tiles = clear_tiles(here, wanted, most);
    if (*tiles > 0) {
        return wanted;
    }

    is_in_doorway = has_door(here);
    along = slide(here, wanted, LONG_WALL, tiles);
    if (flip_detour_find(here, wanted, side, way_there, around)
        && (*tiles < LONG_WALL || around->cost <= SHORT_DETOUR)) {
        *tiles = 1;
        return around->steps[0];
    }

    around->count = 0;
    *tiles = SDL_min(*tiles, most);
    return along;
}

// ----- Going around something -----

static void forget_detour(void)
{
    detour_wanted = -1;
}

// Whether the hero is on it, and where. They may be a step further by now.
static bool is_on_detour(int64_t here, int wanted)
{
    if (detour_wanted != wanted) {
        forget_detour();
        return false;
    }

    while (detour_step < detour.count && detour_place != here) {
        location_in_dir(detour_place, detour.steps[detour_step], &detour_place);
        detour_step++;
    }

    if (detour_step == detour.count || way_there(here, detour.steps[detour_step]) == FLIP_WAY_SHUT) {
        forget_detour();
        return false;
    }

    return true;
}

// The next steps that lead the same way, if they're free. Otherwise a friend is
// in the way.
static int next_of_detour(int64_t here, int most, int* tiles)
{
    int towards = detour.steps[detour_step];
    int same = 1;

    while (detour_step + same < detour.count && detour.steps[detour_step + same] == towards) {
        same++;
    }

    *tiles = clear_tiles(here, towards, SDL_min(same, most));
    return towards;
}

// From a moment ago, if nothing has changed.
static bool knows_way(int64_t here, int wanted, int most, int* tiles, int* towards)
{
    if (here != looked_from || wanted != looked_wanted || look_again <= 0.0f || is_clear(here, wanted)) {
        return false;
    }

    *towards = looked_towards;
    *tiles = looked_towards >= 0 ? clear_tiles(here, looked_towards, most) : 0;
    return looked_towards < 0 || *tiles > 0;
}

// As `find_way`, but it keeps to the way around once the hero is on it.
static int keep_to_way(int64_t here, int wanted, int most, int* tiles)
{
    FlipDetour around;
    int towards;

    if (is_on_detour(here, wanted)) {
        return next_of_detour(here, most, tiles);
    }

    if (knows_way(here, wanted, most, tiles, &towards)) {
        return towards;
    }

    towards = find_way(here, wanted, most, tiles, &around);
    if (around.count > 0) {
        detour = around;
        detour_step = 0;
        detour_place = here;
        detour_wanted = wanted;
        towards = next_of_detour(here, most, tiles);
    } else {
        looked_from = here;
        looked_wanted = wanted;
        looked_towards = towards;
        look_again = LOOK_AGAIN_SECONDS;
    }

    if (towards >= 0) {
        remember_side(wanted, towards);
    }
    return towards;
}

// ----- Moving -----

static void go(int64_t hero, int towards, int tiles, bool run)
{
    int64_t end = flip_step_go(hero, towards, tiles, run);

    if (end == 0) {
        return;
    }

    goal = end;
    walking = true;
    is_ending = false;
}

// ----- The last step -----

// All of a straight step.
#define STEP 80.0f

// Every moment that's won by letting go is counted here once, and what's lost again. Holding the
// stick wins nothing, however long the frames are, so an ordinary walk doesn't count at all.
// Whatever may be wrong in here, a step or two pay it back.
static void win(float ms)
{
    if (!flip_fight_is_on()) {
        ahead_ms = SDL_clamp(ahead_ms + ms, 0.0f, STEP * pixel_ms);
    }
}

// At the end of a frame in which the engine's hero stands. If they still walked when it began,
// that time was part of the walk.
static void count_standing(int64_t hero, bool walked)
{
    float left_ms = flip_half_left() * pixel_ms * picture_pace;
    float walks_ms = flip_step_is_on(hero) ? 0.0f : SDL_min(left_ms, frame_ms);

    win(walks_ms / picture_pace - (walked ? 0.0f : frame_ms));
}

// Whoever taps in a row would get further than by walking, if each step ended so fast.
// So all of them together save no more time than the last step of a walk may,
// and pay back what's more.
static float pace_for(float way)
{
    float left = way * pixel_ms;
    float saves = left * (1.0f - LAST_STEP_PACE);
    float most = STEP * pixel_ms * (1.0f - LAST_STEP_PACE) - ahead_ms;

    // In turns only the points count.
    if (flip_fight_is_on() || left <= 0.0f) {
        return LAST_STEP_PACE;
    }

    return SDL_min(1.0f - SDL_min(saves, most) / left, SLOWEST_PACE);
}

float flip_walk_ahead(void)
{
    return ahead_ms > 0.0f ? ahead_ms / (STEP * pixel_ms) : 0.0f;
}

float flip_walk_pace(void)
{
    if (flip_half_is_leaving()) {
        return flip_half_pace();
    }

    return flip_walk_is_ending() ? pace : 1.0f;
}

int flip_walk_delay(int milliseconds, int least)
{
    float usual = flip_half_is_leaving() ? flip_half_usual_pace() : 1.0f;
    int delay = SDL_max((int)((float)milliseconds * flip_walk_pace()), least);

    // The first of these is what the same bit of the way takes the picture at the usual pace.
    float won = flip_real_delay(milliseconds, frame_ms) * usual - flip_real_delay(delay, frame_ms);

    if (flip_step_is_ours(flip_hero())) {
        flip_step_add_time(won);
        win(won);
    }
    return delay;
}

static void end_at(int64_t hero, int64_t tile)
{
    is_ending = true;
    ending_at = tile;
    pace = pace_for(flip_half_is_leaving() ? flip_half_left() : flip_step_left(hero));
    flip_half_hurry(pace);
}

// The picture walks alone, at this pace.
static void set_picture_pace(float wanted)
{
    picture_pace = wanted;
    flip_half_set_speed(pixel_ms * wanted);
}

static void go_back(float wanted)
{
    flip_half_back();
    set_picture_pace(wanted);
}

// ----- Halfway (half.h) -----

// The four tiles there are all beside the hero's own, or it. This is the engine's way to the
// one that's straight this way from there, or -1 if that's their own.
static int way_to_tile(int towards)
{
    int turn = (towards - flip_half_towards() + 12) % 8 - 4;

    return turn == -4 ? -1 : (flip_half_towards() + turn / 2 + 8) % 8;
}

static bool can_set_out(int64_t here, int way)
{
    return is_clear(here, way) && door_between(here, way) == OBJ_HANDLE_NULL;
}

static bool can_leave_by(int64_t hero, int towards)
{
    int way = way_to_tile(towards);

    return way < 0 || can_set_out(flip_place_of(hero), way);
}

// How far apart two directions are, in eighths: 4 is right back.
static int turn_between(int one, int other)
{
    return SDL_abs((one - other + 12) % 8 - 4);
}

static int back_from_half(void)
{
    return (flip_half_towards() + 4) % 8;
}

// If the way the stick points is slanted, one of the two straight ones beside it comes
// first: on if possible, and back only if there's nothing else.
static int way_from_half(int64_t hero, int wanted)
{
    int one = (wanted + 1) % 8;
    int other = (wanted + 7) % 8;
    int first = one == flip_half_towards() || other == back_from_half() ? one : other;

    if (wanted % 2 == 0) {
        first = wanted;
    }

    return can_leave_by(hero, first) ? first : back_from_half();
}

// The engine begins an ordinary walk of one step this way, and the picture goes with it.
// `pushed` and `seen` are as in `FlipDeparture`.
static void set_out(int64_t hero, int way, bool run, int pushed, int seen)
{
    int64_t next;

    if (!location_in_dir(flip_place_of(hero), way, &next) || !flip_step_set_out(hero, next, run, pushed, seen)) {
        return;
    }

    walking = true;
    is_ending = false;
    goal = next;
}

// Whether the picture and the engine's hero are on their way together because of the stick.
static bool is_leaving(int64_t hero)
{
    return flip_half_is_leaving() && flip_step_is_ours(hero);
}

// How far the stick has turned since the step began, in eighths. If the picture went another way
// than the stick, nearly back from either of them is back: there may be a trap ahead, and the
// player has seen reason to turn around.
static int turn_since(const FlipDeparture* departure, int wanted)
{
    int pushed = turn_between(wanted, departure->pushed);
    int seen = turn_between(wanted, departure->seen);

    return SDL_max(pushed, seen) > 2 ? 4 : SDL_min(pushed, seen);
}

// Turned back after leaving a half. The engine's hero is back on their tile at once, and the
// picture walks there by itself. There's no way back in the engine that could be turned, cut,
// blocked or saved.
static bool turn_back(int64_t hero, int wanted)
{
    const FlipDeparture* departure = flip_step_departure(hero);

    return departure != NULL && turn_since(departure, wanted) == 4 && flip_half_send_home(hero);
}

static void walk_picture_back(int64_t hero, float won, int pushed_back)
{
    win(won);
    spent = pushed_back;
    set_picture_pace(1.0f);
    walking = true;
    is_ending = false;
    goal = flip_place_of(hero);
}

// Turned while leaving. As long as they may stand on their tile, the step just ends, and the
// picture turns around. After that it does so only for a turn back. For any other it gives way,
// and the step is one like any other.
static bool turn_leaving(int64_t hero, int wanted)
{
    const FlipDeparture* departure = flip_step_departure(hero);
    bool is_back = departure != NULL && turn_since(departure, wanted) == 4;
    float won = flip_step_ahead(hero, pixel_ms);

    if (!flip_half_return(hero) && !turn_back(hero, wanted)) {
        flip_half_give_way();
        return true;
    }

    walk_picture_back(hero, won, is_back ? wanted : -1);
    return false;
}

static bool walk_on_leaving(int64_t hero, int wanted)
{
    const FlipDeparture* departure = flip_step_departure(hero);

    if (departure == NULL || turn_between(wanted, departure->seen) > 1) {
        return turn_leaving(hero, wanted);
    }

    // Once the engine's hero has left their tile, it goes on as ever.
    return is_leaving(hero) && flip_step_begun(hero) < 0;
}

// Whether this step of the engine leads to where the stick points, from where they're drawn.
static bool leads_there(int64_t hero, int way, int wanted)
{
    int64_t next;

    return location_in_dir(flip_place_of(hero), way, &next)
        && turn_between(wanted, flip_half_way_to(next)) <= 1;
}

// The picture is on its way to the middle, where the engine's hero stands.
static bool walk_on_way_back(int64_t hero, int wanted, bool run)
{
    int tiles = 0;

    if (flip_half_is_allowed()) {
        // That way they first get there.
        if (turn_between(wanted, flip_half_heading()) <= 1) {
            return false;
        }

        // Further off, that tile may not be where the stick points yet.
        if (can_set_out(flip_place_of(hero), wanted)) {
            if (!leads_there(hero, wanted, wanted)) {
                return false;
            }
            set_out(hero, wanted, run, wanted, wanted);
            return false;
        }

        if (keep_to_way(flip_place_of(hero), wanted, TILES_AHEAD, &tiles) < 0 || tiles == 0) {
            return false;
        }
    }

    // A door or a way around, or a fight has begun.
    flip_half_give_way();
    return true;
}

// Pushed across, or nearly back, they go to a tile beside the half. While the picture is still on
// its way to the half, that tile may not be where the stick points at all. Then it's just back.
static bool is_just_back(int64_t hero, int wanted, int towards)
{
    return turn_between(wanted, flip_half_towards()) >= 2 && !leads_there(hero, way_to_tile(towards), wanted);
}

// Whether that's still the push that turned them back, and the picture is on its way. An eighth
// beside it is the same push.
static bool is_spent(int wanted)
{
    if (spent >= 0 && (turn_between(wanted, spent) > 1 || flip_half_left() <= 0.0f)) {
        spent = -1;
    }

    return spent >= 0;
}

// The stick is pushed. False if the hero isn't ready for an ordinary step.
static bool walk_from_half(int64_t hero, int wanted, bool run)
{
    int towards;

    if (!flip_half_is_on()) {
        spent = -1;
        return true;
    }

    if (flip_step_is_on(hero)) {
        return walk_on_leaving(hero, wanted);
    }

    if (is_spent(wanted)) {
        return false;
    }

    if (flip_half_towards() < 0) {
        return walk_on_way_back(hero, wanted, run);
    }

    towards = way_from_half(hero, wanted);
    if (towards == back_from_half() || is_just_back(hero, wanted, towards)) {
        towards = back_from_half();
        flip_step_face(hero, towards);
        go_back(1.0f);
        walking = true;
        goal = flip_place_of(hero);
        return false;
    }

    // If they've just turned around, they first come back to the half. Let go until then, they
    // stay there.
    if (towards == flip_half_towards() || flip_half_left() <= 0.0f || turn_between(towards, flip_half_heading()) > 1) {
        set_out(hero, way_to_tile(towards), run, wanted, towards);
    }
    return false;
}

// Let go of in the first half of a step.
static bool stop_halfway(int64_t hero)
{
    int towards = flip_step_begun(hero);
    float won = flip_step_ahead(hero, pixel_ms);

    if (towards < 0 || towards % 2 != 0 || !flip_half_is_allowed()
        || !flip_legs_are_known(obj_field_int32_get(hero, OBJ_F_CURRENT_AID))
        || !flip_half_has_room(flip_place_of(hero), towards)) {
        return false;
    }

    if (flip_half_ahead(hero) <= 0.0f || !flip_half_stop(hero, towards)) {
        return false;
    }

    // The engine takes the first picture of a walk at once.
    win(won);
    set_picture_pace(pace_for(flip_half_left()));
    return true;
}

// They can't stay there in a fight, while sneaking, or if somebody comes. They look the same
// way afterwards, as the engine's hero never looked another way.
static void make_room(int64_t hero)
{
    int towards = flip_half_towards();

    if (towards >= 0 && !flip_step_is_on(hero)
        && !(flip_half_is_allowed() && flip_half_has_room(flip_place_of(hero), towards))) {
        go_back(LAST_STEP_PACE);
    }
}

// The stick was let go. This is called every frame from then on.
static void let_go(int64_t hero)
{
    if (walking && flip_half_is_on() && !flip_step_is_on(hero)) {
        set_picture_pace(pace_for(flip_half_left()));
        walking = false;
    } else if (walking && stop_halfway(hero)) {
        walking = false;
    }

    flip_walk_stop();
}

// The hero stood at the door, but it's still shut: locked, or held.
static void notice_stuck_door(int64_t hero, int64_t here)
{
    int64_t door;

    if (!walking || flip_step_is_on(hero) || goal == here) {
        return;
    }

    door = door_between(here, location_rot(here, goal));
    if (door != OBJ_HANDLE_NULL && door == tried_door) {
        stuck_door = door;
    }
    tried_door = door;
}

// In turns, never further than the action points last: the engine would take
// the last step anyway, and pay for it with fatigue.
static int most_tiles(void)
{
    if (!flip_fight_is_on()) {
        return TILES_AHEAD;
    }

    return SDL_min(TILES_AHEAD, flip_fight_steps_left());
}

// A hero on the ground gets up before the first step. If there's nothing left for a
// step then, they still get up.
static void stand_up(int64_t hero)
{
    if (critter_is_prone(hero) && !flip_is_busy(hero) && flip_fight_points() >= flip_fight_get_up_price()) {
        anim_goal_get_up(hero);
    }
}

// There's no way on. If that's because of a trap, pushing on goes over it.
static void walk_over_trap(int64_t hero, int64_t here)
{
    int64_t next;

    if (!location_in_dir(here, direction, &next) || !is_known_trap(next) || !is_open(here, direction)) {
        flip_cross_let_go();
        flip_walk_stop();
        return;
    }

    if (flip_cross_push(next)) {
        go(hero, direction, 1, false);
    } else {
        flip_walk_stop();
    }
}

// Goes on from the nearer one of the two tiles the hero is between. If the way is
// only free from the other one, then from there, so they don't miss an opening by
// a hair.
static void turn_aside(int64_t hero, const FlipStep* step, int wanted)
{
    int64_t near = step->is_past_half ? step->end : step->start;
    int64_t far = step->is_past_half ? step->start : step->end;
    int64_t place = !is_clear(near, wanted) && is_clear(far, wanted) ? far : near;
    FlipDetour around;
    int tiles;
    int towards = find_way(place, wanted, 1, &tiles, &around);

    if (towards < 0) {
        place = place == near ? far : near;
        towards = find_way(place, wanted, 1, &tiles, &around);
    }

    if (towards >= 0 && towards != step->towards && is_clear(place, towards)) {
        flip_step_cut(hero, place, towards);
    }
}

// Walking, a single step takes more than half a second. That's too long to wait
// for when the stick is turned in the middle of it. True if they're back on the tile they came
// from, and only the picture still walks.
static bool turn_in_step(int64_t hero, int wanted)
{
    const FlipDeparture* departure = flip_step_departure(hero);
    float won = flip_step_ahead(hero, pixel_ms);
    FlipStep step;
    int turn;

    if (!flip_step_get(hero, &step)) {
        return false;
    }

    if (turn_back(hero, wanted)) {
        walk_picture_back(hero, won, wanted);
        return true;
    }

    turn = departure != NULL ? turn_since(departure, wanted) : turn_between(wanted, step.towards);
    if (turn == 4 && departure == NULL) {
        flip_step_turn_back(hero);
    } else if (turn > 1 && turn < 4) {
        turn_aside(hero, &step, wanted);
    }

    // An eighth of a turn is nearly the same way, so the step goes on.
    return false;
}

static void walk_on(int64_t hero, FlipStick stick, bool run)
{
    int before = direction;
    int64_t here;
    int tiles = 0;
    int towards;

    direction = flip_direction_of(stick, direction);
    if (!walk_from_half(hero, direction, run)) {
        return;
    }
    if (direction != before && !flip_half_is_on() && turn_in_step(hero, direction)) {
        return;
    }

    here = flip_step_place(hero);
    notice_stuck_door(hero, here);

    if (most_tiles() == 0) {
        flip_walk_stop();
        stand_up(hero);
        return;
    }

    ask_friend(hero, friend_in_way(here, direction));

    towards = keep_to_way(here, direction, most_tiles(), &tiles);
    if (towards < 0) {
        ask_who_boxes_in(hero, here);
        flip_step_face(hero, direction);
        walk_over_trap(hero, here);
        return;
    }

    if (tiles == 0) {
        ask_friend(hero, friend_in_way(here, towards));
        flip_step_face(hero, direction);
        flip_walk_stop();
        return;
    }

    flip_cross_let_go();
    go(hero, towards, tiles, run);
}

// Caught in a bear trap, or by a spell. It passes, but nobody could tell from
// the picture why the hero doesn't walk.
static bool is_held(int64_t hero)
{
    if ((obj_field_int32_get(hero, OBJ_F_SPELL_FLAGS) & OSF_ENTANGLED) == 0) {
        was_held = false;
        return false;
    }

    if (!was_held) {
        flip_notice_add(flip_color_gold, "Something holds you. Wait until you get free.");
        was_held = true;
    }
    return true;
}

static void push(int64_t hero, FlipStick stick, bool run)
{
    if ((stick.x == 0.0f && stick.y == 0.0f)
        || !critter_is_active(hero)
        || (flip_fight_is_on() && !flip_fight_is_our_turn())) {
        let_go(hero);
        flip_cross_let_go();
        direction = -1;
        spent = -1;
        stuck_door = OBJ_HANDLE_NULL;
        tried_door = OBJ_HANDLE_NULL;
        forget_detour();
        return;
    }

    if (is_held(hero)) {
        flip_walk_stop();
        return;
    }

    walk_on(hero, stick, run || flip_runs_in_turns(hero));
}

void flip_walk_reset(void)
{
    walking = false;
    goal = 0;
    is_ending = false;
    ahead_ms = 0.0f;
    spent = -1;
    flip_step_forget();
}

// Another hero, or a journey. What isn't further than a blow throws somebody isn't one, and
// we still know then that they haven't walked there.
static void forget_elsewhere(int64_t hero)
{
    int64_t here = flip_place_of(hero);

    if (hero != whose || map != map_current_map() || location_dist(here, place) > BLOW_TILES) {
        flip_walk_reset();
    }

    whose = hero;
    map = map_current_map();
    place = here;
}

void flip_walk(FlipStick stick, bool run, float seconds)
{
    int64_t hero = flip_hero();
    bool walked;
    float now;

    if (hero == OBJ_HANDLE_NULL) {
        return;
    }

    forget_elsewhere(hero);
    walked = flip_step_is_on(hero);
    frame_ms = seconds * 1000.0f;
    now = flip_step_pixel_ms(hero, frame_ms);
    patience = SDL_max(patience - seconds, 0.0f);
    look_again = SDL_max(look_again - seconds, 0.0f);
    pixel_ms = now > 0.0f ? now : pixel_ms;

    flip_step_tick(hero, frame_ms);

    // An old last step says nothing about the next walk to that tile.
    is_ending = flip_walk_is_ending();

    make_room(hero);
    flip_step_put_feet_together(hero);
    push(hero, stick, run);
    count_standing(hero, walked);
}

void flip_walk_stop(void)
{
    int64_t hero = flip_hero();
    const FlipDeparture* departure = hero != OBJ_HANDLE_NULL ? flip_step_departure(hero) : NULL;

    if (walking && hero != OBJ_HANDLE_NULL && flip_step_is_on(hero)) {
        // It ends there by itself.
        if (departure != NULL && flip_step_goes_to(hero, departure->to)) {
            end_at(hero, departure->to);
        } else {
            flip_step_stop(hero);
            end_at(hero, flip_step_place(hero));
        }
    }

    walking = false;
    goal = 0;
}

bool flip_walk_is_ending(void)
{
    is_ending = is_ending && flip_step_goes_to(flip_hero(), ending_at);

    return is_ending;
}

void flip_hero_stop(void)
{
    flip_step_stop(flip_hero());
    walking = false;
    goal = 0;
}

bool flip_is_walking(void)
{
    return walking;
}
