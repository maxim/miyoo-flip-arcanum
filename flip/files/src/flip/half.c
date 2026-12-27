#include "flip/half.h"

#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/legs.h"
#include "flip/step.h"
#include "flip/things.h"
#include "game/anim.h"
#include "game/critter.h"
#include "game/gsound.h"
#include "game/location.h"
#include "game/map.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/sfx.h"
#include "game/tile.h"

// Half of a straight step, with a tile as far down as it's across.
#define HALF 40.0f

// How long a pixel takes at the usual pace, where nobody has said so.
#define PIXEL_MS 10.0f

// The engine's hero never walks faster than twice the usual pace.
#define FASTEST 0.5f

// Who is further away than this was put there, and the picture doesn't walk after them.
#define FAR_AWAY 100

// What stands up, or lies as large as a person. Small things on the ground may be there.
#define LARGE (OBJ_TM_WALL | OBJ_TM_PORTAL | OBJ_TM_CONTAINER | OBJ_TM_SCENERY | OBJ_TM_CRITTER)

// The tile on which the engine's hero stands, or from which they walk, or 0 if the picture
// is where they are. And on which map that is, and who they are.
static int64_t tile;
static int map;
static int64_t whose;

// Which way the half is, and whether the picture is on its way back.
static int side;
static bool goes_back;

// The picture's way, seen from the middle of that tile, and which part of it is done.
static SDL_FPoint from;
static SDL_FPoint to;
static float part;

// While the engine's hero stands: how much of the way is done in a second.
static float speed;

// While they walk: to which tile, or 0, how much of that is done, how much of the picture's
// way goes with all of theirs, at which pace they are, and at which one they'd be if the
// picture walked as ever.
static int64_t leaves_for;
static float walked;
static float rate;
static float pace;
static float usual_pace;

// The legs of the picture. When both have met in the middle of a walk, ours are so many
// pictures ahead, and stay so until the hero stops.
static int frame;
static int frames_ahead;

// ----- Where -----

static SDL_FPoint half_of(int towards)
{
    static const SDL_FPoint halves[4] = { { 0.0f, -20.0f }, { 40.0f, 0.0f }, { 0.0f, 20.0f }, { -40.0f, 0.0f } };

    return halves[towards / 2];
}

static float length(SDL_FPoint way)
{
    return flip_ground_distance(way.x, way.y);
}

static SDL_FPoint between(SDL_FPoint start, SDL_FPoint end)
{
    return (SDL_FPoint) { end.x - start.x, end.y - start.y };
}

static SDL_FPoint place_now(void)
{
    SDL_FPoint way = between(from, to);

    return (SDL_FPoint) { from.x + way.x * part, from.y + way.y * part };
}

// The engine's direction for this way on the screen.
static int direction_of(SDL_FPoint way)
{
    float eighths = SDL_atan2f(way.x, -2.0f * way.y) * 4.0f / SDL_PI_F;

    return ((int)SDL_roundf(eighths) + 8) % 8;
}

// Where the engine has the hero, seen from the middle of this tile.
static SDL_FPoint engines_place(int64_t hero, int64_t middle)
{
    SDL_Point point = flip_engine_point_of(hero);
    SDL_Point zero = flip_map_point(middle);

    return (SDL_FPoint) { (float)(point.x - zero.x), (float)(point.y - zero.y) };
}

// ----- Whether -----

bool flip_half_is_allowed(void)
{
    int64_t hero = flip_hero();

    return hero != OBJ_HANDLE_NULL && critter_is_active(hero)
        && !flip_in_combat() && !critter_is_concealed(hero);
}

// Bodies are flat too, and still in the way.
static bool is_seen(int64_t obj)
{
    unsigned int hidden = flip_is_critter(obj) ? OF_OFF | OF_DONTDRAW : OF_OFF | OF_DONTDRAW | OF_FLAT;

    return (obj_field_int32_get(obj, OBJ_F_FLAGS) & hidden) == 0;
}

static bool holds_something_large(int64_t tile)
{
    ObjectList things;
    ObjectNode* node;
    bool found = false;

    object_list_location(tile, LARGE, &things);
    for (node = things.head; node != NULL; node = node->next) {
        found = found || (node->obj != flip_hero() && is_seen(node->obj));
    }
    object_list_destroy(&things);

    return found;
}

static bool is_clear(int64_t tile)
{
    return !tile_is_blocking(tile, false) && !holds_something_large(tile);
}

// One that hasn't gone off when they arrived, as under Body of Air.
static bool holds_trap(int64_t tile)
{
    ObjectList traps;
    bool found;

    object_list_location(tile, OBJ_TM_TRAP, &traps);
    found = traps.head != NULL;
    object_list_destroy(&traps);

    return found;
}

// Whoever comes back to such a tile may set off the trap or slip and fall. Only the engine's own
// steps see to that, and after a half the hero is just put back (flip_step_send_home).
static bool is_harmless(int64_t tile)
{
    return !holds_trap(tile) && !tile_is_slippery(tile);
}

// The four tiles that meet there. On the hero's own there may be a door.
bool flip_half_has_room(int64_t tile, int towards)
{
    int turn;

    if (!is_clear(tile) || !is_harmless(tile)) {
        return false;
    }

    for (turn = -1; turn <= 1; turn++) {
        int64_t beside;

        if (!location_in_dir(tile, (towards + turn + 8) % 8, &beside) || !is_clear(beside)) {
            return false;
        }
    }

    return true;
}

// ----- The picture's way -----

static void show(int64_t hero)
{
    int now = flip_legs_at(obj_field_int32_get(hero, OBJ_F_CURRENT_AID), part);

    if (now != frame && flip_legs_are_heard(now)) {
        gsound_play_sfx_on_obj(sfx_critter_sound(hero, CRITTER_SOUND_FOOTSTEPS), 1, hero);
    }
    frame = now;
}

static float way_left(void)
{
    return length(between(from, to)) * (1.0f - part);
}

static void set_speed(float pixel_ms)
{
    float ms = way_left() * pixel_ms;

    speed = ms > 0.0f ? 1000.0f / ms : 1000.0f;
}

static void go(int64_t hero, SDL_FPoint there)
{
    from = place_now();
    to = there;
    part = 0.0f;
    flip_legs_go(obj_field_int32_get(hero, OBJ_F_CURRENT_AID), frame, way_left());
}

static void go_back(int64_t hero)
{
    goes_back = true;
    go(hero, (SDL_FPoint) { 0.0f, 0.0f });
    set_speed(PIXEL_MS);
}

// ----- Together with the engine's walk -----

static SDL_FPoint to_tile(void)
{
    SDL_Point start = flip_map_point(tile);
    SDL_Point end = flip_map_point(leaves_for);

    return (SDL_FPoint) { (float)(end.x - start.x), (float)(end.y - start.y) };
}

static void hurry(float wanted)
{
    float theirs = length(to_tile()) * (1.0f - walked);
    float share;

    usual_pace = theirs > 0.0f ? way_left() / theirs : 0.0f;
    share = usual_pace * wanted;

    // If the engine's hero can't be that fast, the picture is there first, and waits.
    pace = SDL_clamp(share, FASTEST, 1.0f);
    rate = share > 0.0f && walked < 1.0f ? (1.0f - part) / (1.0f - walked) * SDL_max(pace / share, 1.0f) : 0.0f;
}

static void leave_for(int64_t hero, int64_t there)
{
    leaves_for = there;
    walked = 0.0f;
    go(hero, to_tile());
    hurry(1.0f);
}

static void go_with_engine(int64_t hero)
{
    float now = SDL_min(length(engines_place(hero, tile)) / length(to_tile()), 1.0f);

    part = SDL_min(part + SDL_max(now - walked, 0.0f) * rate, 1.0f);
    walked = SDL_max(now, walked);
}

// ----- Whether it's still true -----

void flip_half_forget(void)
{
    tile = 0;
    leaves_for = 0;
    part = 0.0f;
    from = (SDL_FPoint) { 0.0f, 0.0f };
    to = from;
    frames_ahead = 0;
}

// The engine has the hero somewhere else than we thought, or they do something else than
// walk. The picture slides there, unless that's far away.
static void let_engine_have_it(int64_t hero)
{
    SDL_FPoint place = place_now();
    SDL_FPoint theirs = engines_place(hero, tile);
    SDL_Point off = { (int)(place.x - theirs.x), (int)(place.y - theirs.y) };
    int ahead = flip_step_is_on(hero) ? frame - tig_art_id_frame_get(obj_field_int32_get(hero, OBJ_F_CURRENT_AID)) : 0;

    flip_half_forget();
    frames_ahead = ahead;
    if (SDL_abs(off.x) <= FAR_AWAY && SDL_abs(off.y) <= FAR_AWAY) {
        flip_glide_carry(hero, off.x, off.y);
    }
}

static void look_on_tile(int64_t hero)
{
    int64_t next = flip_step_place(hero);

    if (flip_step_is_on(hero)) {
        // Until the engine has begun the step, that's their own tile.
        if (next != tile && next != leaves_for) {
            leave_for(hero, next);
        }
    } else if (flip_is_busy(hero) || !critter_is_active(hero)) {
        let_engine_have_it(hero);
    } else if (leaves_for != 0) {
        leaves_for = 0;
        go_back(hero);
    }
}

// Whatever asks for the picture or changes it goes through here first. The engine may have
// done something since the last time: begun a step, ended it, begun the next one, or put the
// hero somewhere else. An old picture must never decide where the hero goes.
static bool is_on(void)
{
    int64_t hero = flip_hero();

    if (tile == 0) {
        return false;
    }

    if (hero == OBJ_HANDLE_NULL || hero != whose || map != map_current_map()) {
        flip_half_forget();
    } else if (flip_place_of(hero) == tile) {
        look_on_tile(hero);
    } else if (leaves_for == 0 || flip_step_place(hero) != leaves_for || !flip_step_is_on(hero)) {
        let_engine_have_it(hero);
    }

    return tile != 0;
}

bool flip_half_is_on(void)
{
    return is_on();
}

bool flip_half_is_leaving(void)
{
    return is_on() && leaves_for != 0;
}

int flip_half_towards(void)
{
    return is_on() && leaves_for == 0 && !goes_back ? side : -1;
}

bool flip_half_point(int64_t obj, SDL_Point* point)
{
    SDL_FPoint place;

    if (obj != flip_hero() || !is_on()) {
        return false;
    }

    place = place_now();
    *point = flip_map_point(tile);
    point->x += (int)SDL_roundf(place.x);
    point->y += (int)SDL_roundf(place.y);
    return true;
}

float flip_half_left(void)
{
    return is_on() ? way_left() : 0.0f;
}

float flip_half_ahead(int64_t hero)
{
    SDL_FPoint place = is_on() ? place_now() : engines_place(hero, flip_place_of(hero));

    return HALF - length(place);
}

float flip_half_pace(void)
{
    return pace;
}

float flip_half_usual_pace(void)
{
    return usual_pace;
}

int flip_half_heading(void)
{
    return is_on() ? direction_of(between(from, to)) : -1;
}

int flip_half_way_to(int64_t loc)
{
    SDL_FPoint drawn = flip_glide_place();
    SDL_Point there = flip_map_point(loc);

    return direction_of((SDL_FPoint) { (float)there.x - drawn.x, (float)there.y - drawn.y });
}

// ----- What it does -----

// The engine's legs, as long as there are no others.
static int legs_now(int64_t hero)
{
    return is_on() ? frame : tig_art_id_frame_get(obj_field_int32_get(hero, OBJ_F_CURRENT_AID)) + frames_ahead;
}

// The engine's hero stands now, and the picture goes on from here.
static void begin_at(int64_t hero, SDL_Point point, int legs)
{
    SDL_Point middle;

    tile = flip_place_of(hero);
    map = map_current_map();
    whose = hero;
    leaves_for = 0;

    middle = flip_map_point(tile);
    from = (SDL_FPoint) { (float)(point.x - middle.x), (float)(point.y - middle.y) };
    part = 0.0f;
    frame = legs;
}

bool flip_half_stop(int64_t hero, int towards)
{
    SDL_Point point = flip_map_point_of(hero);
    int legs = legs_now(hero);

    if (!flip_step_end(hero)) {
        return false;
    }

    begin_at(hero, point, legs);
    goes_back = false;
    side = towards;
    go(hero, half_of(towards));
    set_speed(PIXEL_MS);
    return true;
}

bool flip_half_return(int64_t hero)
{
    if (!flip_half_is_leaving() || !flip_step_end(hero)) {
        return false;
    }

    leaves_for = 0;
    go(hero, goes_back ? (SDL_FPoint) { 0.0f, 0.0f } : half_of(side));
    set_speed(PIXEL_MS);
    return true;
}

bool flip_half_send_home(int64_t hero)
{
    SDL_Point point = flip_map_point_of(hero);
    int legs = legs_now(hero);

    if (!flip_step_send_home(hero)) {
        return false;
    }

    begin_at(hero, point, legs);
    go_back(hero);
    return true;
}

void flip_half_give_way(void)
{
    if (is_on()) {
        let_engine_have_it(whose);
    }
}

void flip_half_back(void)
{
    if (is_on()) {
        go_back(whose);
    }
}

void flip_half_set_speed(float pixel_ms)
{
    if (is_on()) {
        set_speed(pixel_ms);
    }
}

void flip_half_hurry(float wanted)
{
    if (flip_half_is_leaving()) {
        hurry(wanted);
    }
}

void flip_half_tick(float seconds)
{
    if (!is_on()) {
        return;
    }

    if (leaves_for != 0) {
        go_with_engine(whose);
        show(whose);
    } else if (!flip_step_is_on(whose)) {
        part = SDL_min(part + speed * seconds, 1.0f);
        show(whose);
        if (goes_back && part >= 1.0f) {
            flip_half_forget();
        }
    }
}

// ----- What's drawn -----

static bool shows_walking(tig_art_id_t art_id)
{
    int anim = tig_art_id_anim_get(art_id);

    return anim == TIG_ART_ANIM_WALK || anim == TIG_ART_ANIM_RUN;
}

tig_art_id_t flip_half_picture(int64_t obj, tig_art_id_t art_id)
{
    int anim = TIG_ART_ANIM_WALK;
    int shown = frame;

    if (obj != flip_hero()) {
        return art_id;
    }

    if (!is_on()) {
        if (tig_art_id_anim_get(art_id) != TIG_ART_ANIM_WALK) {
            frames_ahead = 0;
        }
        return frames_ahead == 0 ? art_id
                                 : tig_art_id_frame_set(art_id, (tig_art_id_frame_get(art_id) + frames_ahead + 10) % 10);
    }

    // It's there, and the engine's hero may still be walking.
    if (part >= 1.0f) {
        if (!shows_walking(art_id)) {
            return art_id;
        }
        anim = TIG_ART_ANIM_STAND;
        shown = 0;
    }

    art_id = tig_art_id_frame_set(tig_art_id_anim_set(art_id, anim), shown);
    return length(between(from, to)) > 0.0f ? tig_art_id_rotation_set(art_id, direction_of(between(from, to))) : art_id;
}

bool flip_walks_unheard(int64_t obj)
{
    return obj == flip_hero() && is_on();
}
