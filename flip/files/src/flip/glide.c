#include "flip/glide.h"

#include <tig/tig.h>

#include "flip/flip.h"
#include "flip/half.h"
#include "game/gamelib.h"
#include "game/light.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"

// The engine's jumps while walking come this often. Something else is no walk.
#define SHORTEST_JUMP 0.025f
#define LONGEST_JUMP 0.14f

// Someone who jumps further than this was put there, and didn't walk.
#define FAR_JUMP 64

static int64_t followed;

// Where the engine has them, and since when.
static SDL_Point real;
static float since_jump;

// From where to where we draw them now, and how long that takes.
static SDL_FPoint start;
static SDL_FPoint place;
static float jump_seconds;

// How far the hero was put off their way, when a step was cut short. They're
// still drawn there, and this shrinks to nothing within a moment.
#define CARRY_SECONDS 0.3f
static SDL_FPoint carried;
static float carry_left;

// The one the engine has, while we draw another.
static tig_art_id_t engines_picture;
static bool is_other_picture;

// What's added while the engine draws, and what that covered on the map.
static SDL_Point shift;
static bool is_shifted;
static TigRect covered;
static tig_art_id_t covered_by;
static bool has_covered;

SDL_Point flip_map_point(int64_t loc)
{
    int64_t x = LOCATION_GET_X(loc);
    int64_t y = LOCATION_GET_Y(loc);

    // As `location_xy` has it with its origin at 0.
    return (SDL_Point) { (int)(40 * (y - x)), (int)(20 * (x + y)) + 20 };
}

SDL_Point flip_engine_point_of(int64_t obj)
{
    SDL_Point point = flip_map_point(obj_field_int64_get(obj, OBJ_F_LOCATION));

    point.x += obj_field_int32_get(obj, OBJ_F_OFFSET_X);
    point.y += obj_field_int32_get(obj, OBJ_F_OFFSET_Y);
    return point;
}

SDL_Point flip_map_point_of(int64_t obj)
{
    SDL_Point point;

    return flip_half_point(obj, &point) ? point : flip_engine_point_of(obj);
}

static void stand_at(SDL_Point point)
{
    real = point;
    start = (SDL_FPoint) { (float)point.x, (float)point.y };
    place = start;
    since_jump = LONGEST_JUMP;
    jump_seconds = LONGEST_JUMP;
    carry_left = 0.0f;
}

static void begin_jump(SDL_Point point)
{
    if (SDL_abs(point.x - real.x) > FAR_JUMP || SDL_abs(point.y - real.y) > FAR_JUMP) {
        stand_at(point);
        return;
    }

    // The next one will probably take as long as the last one did.
    jump_seconds = SDL_clamp(since_jump, SHORTEST_JUMP, LONGEST_JUMP);
    since_jump = 0.0f;
    start = place;
    real = point;
}

// What's left of the way we still draw them off.
static SDL_FPoint carry_now(void)
{
    float part = carry_left / CARRY_SECONDS;

    return (SDL_FPoint) { carried.x * part, carried.y * part };
}

void flip_glide_carry(int64_t obj, int x, int y)
{
    SDL_FPoint now = carry_now();

    if (obj != followed) {
        return;
    }

    carried = (SDL_FPoint) { now.x + (float)x, now.y + (float)y };
    carry_left = CARRY_SECONDS;

    // The jump itself is no part of the walk.
    real.x -= x;
    real.y -= y;
    start.x -= (float)x;
    start.y -= (float)y;
    place.x -= (float)x;
    place.y -= (float)y;
}

static void go_along_jump(void)
{
    float part = SDL_min(since_jump / jump_seconds, 1.0f);

    place.x = start.x + ((float)real.x - start.x) * part;
    place.y = start.y + ((float)real.y - start.y) * part;
}

void flip_glide_tick(int64_t obj, float seconds)
{
    SDL_Point point = flip_map_point_of(obj);

    if (obj != followed) {
        followed = obj;
        stand_at(point);
        return;
    }

    since_jump += seconds;
    carry_left = SDL_max(carry_left - seconds, 0.0f);

    // First the way until now. With slow frames there's a jump in every one of them, and
    // whoever only began the next would never get anywhere.
    go_along_jump();
    if (point.x != real.x || point.y != real.y) {
        begin_jump(point);
    }
}

SDL_FPoint flip_glide_place(void)
{
    SDL_FPoint carry = carry_now();

    return (SDL_FPoint) { place.x + carry.x, place.y + carry.y };
}

void flip_glide_reset(void)
{
    followed = OBJ_HANDLE_NULL;
    has_covered = false;
    flip_half_forget();
}

// ----- While the engine draws -----

static void add_to_offset(int x, int y)
{
    obj_field_int32_set(followed, OBJ_F_OFFSET_X, obj_field_int32_get(followed, OBJ_F_OFFSET_X) + x);
    obj_field_int32_set(followed, OBJ_F_OFFSET_Y, obj_field_int32_get(followed, OBJ_F_OFFSET_Y) + y);
}

// Both what they covered in the last picture and what they cover now has to be
// drawn again. Halfway to the next tile, they may stand like that for long.
static void mark_dirty(void)
{
    tig_art_id_t art_id = obj_field_int32_get(followed, OBJ_F_CURRENT_AID);
    TigRect rect;
    TigRect now;
    int64_t origin_x;
    int64_t origin_y;

    location_origin_get(&origin_x, &origin_y);
    object_get_rect(followed, 0x7, &now);
    rect = now;
    rect.x -= (int)origin_x;
    rect.y -= (int)origin_y;
    if (has_covered && art_id == covered_by && SDL_memcmp(&rect, &covered, sizeof(rect)) == 0) {
        return;
    }

    gamelib_invalidate_rect(&now);
    if (has_covered) {
        covered.x += (int)origin_x;
        covered.y += (int)origin_y;
        gamelib_invalidate_rect(&covered);
    }

    covered = rect;
    covered_by = art_id;
    has_covered = shift.x != 0 || shift.y != 0;
}

SDL_Point flip_glide_offset(int64_t obj)
{
    SDL_Point engines = flip_engine_point_of(obj);
    SDL_Point picture = flip_map_point_of(obj);

    // Or they've been put somewhere else since the last tick.
    if (obj != followed || SDL_fabsf(place.x - (float)picture.x) > FAR_JUMP || SDL_fabsf(place.y - (float)picture.y) > FAR_JUMP) {
        return (SDL_Point) { 0, 0 };
    }

    return (SDL_Point) {
        (int)SDL_floorf(flip_glide_place().x) - engines.x,
        (int)SDL_floorf(flip_glide_place().y) - engines.y,
    };
}

static void draw_as(tig_art_id_t art_id)
{
    engines_picture = obj_field_int32_get(followed, OBJ_F_CURRENT_AID);
    is_other_picture = art_id != engines_picture;
    if (is_other_picture) {
        obj_field_int32_set(followed, OBJ_F_CURRENT_AID, art_id);
    }
}

void flip_before_draw(void)
{
    if (followed == OBJ_HANDLE_NULL || !obj_handle_is_valid(followed)) {
        followed = OBJ_HANDLE_NULL;
        return;
    }

    // The engine keeps the light on somebody until it changes, and whoever is afraid of the
    // dark goes by that. So it has to be worked out before they're anywhere else.
    light_obj_grayscale_get(followed);

    draw_as(flip_half_picture(followed, obj_field_int32_get(followed, OBJ_F_CURRENT_AID)));
    shift = flip_glide_offset(followed);
    if (shift.x == 0 && shift.y == 0 && !has_covered) {
        return;
    }

    add_to_offset(shift.x, shift.y);
    is_shifted = true;
    mark_dirty();
}

void flip_after_draw(void)
{
    if (is_other_picture) {
        is_other_picture = false;
        obj_field_int32_set(followed, OBJ_F_CURRENT_AID, engines_picture);
    }
    if (is_shifted) {
        is_shifted = false;
        add_to_offset(-shift.x, -shift.y);
    }
}
