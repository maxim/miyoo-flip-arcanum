#include "flip/camera.h"

#include <math.h>

#include "flip/aim.h"
#include "flip/fight.h"
#include "flip/glide.h"
#include "flip/half.h"
#include "flip/layer.h"
#include "flip/pad.h"
#include "flip/pointer.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/view.h"
#include "flip/walk.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/scroll.h"

// Distances on the screen are in the Flip's pixels, so they're as large at every zoom.

// How far ahead of a walking hero it looks.
#define LEAD_X 70.0f
#define LEAD_Y 45.0f

// Roughly how long it takes to get there.
#define SETTLE_SECONDS 0.22f

// From somebody's feet to the top of their head, in the picture.
#define HEAD 75.0f

// How far somebody keeps from the edges of the screen: their feet from the sides and the
// bottom, and their head from the top.
typedef struct Margins {
    float side;
    float top;
    float bottom;
} Margins;

// A target has room for its name and the prompt.
static const Margins for_target = { 90.0f, 15.0f, 110.0f };
static const Margins for_hero = { 60.0f, 5.0f, 100.0f };

// With less than this, one doesn't see who it is.
static const Margins at_least = { 50.0f, 0.0f, 50.0f };

// Further than this it doesn't travel, it's just there.
#define FAR_AWAY 900.0f

// How far the picture moves at a time, so that it doesn't have to be drawn all the
// time. Zoomed in there'd be room for more, but then more is drawn at once, and that
// takes longer than at 1:1.
#define SCROLL_X 80
#define SCROLL_Y 60

#define LOOK_SPEED 420.0f

// Nobody can be chosen, and nobody can look, further from the hero than this. If it's further,
// the hero has been put somewhere else since. Nearly every place of the game is on one map.
#define OUT_OF_REACH 5000.0f

// One direction of the camera: how far it is from whoever it follows.
typedef struct Axis {
    float distance;
    float speed;

    // What's used, in whole pixels. While someone walks, their distance on the
    // screen has to stay the same to the pixel, or they'd shimmer. So small
    // differences don't count.
    int pixels;
} Axis;

static Axis across;
static Axis down;

static int64_t followed;
static SDL_Point center; // on the map

// See `flip_camera_show_target`.
static bool target_first;

static bool is_away;
static SDL_FPoint away;

// ----- Moving smoothly -----

// Speeds up and slows down gently, and never overshoots.
static void settle(Axis* axis, float wanted, float seconds)
{
    float strength = 2.0f / SETTLE_SECONDS;
    float step = strength * seconds;
    float keep = 1.0f / (1.0f + step + 0.48f * step * step + 0.235f * step * step * step);
    float change = axis->distance - wanted;
    float push = (axis->speed + strength * change) * seconds;

    axis->speed = (axis->speed - strength * push) * keep;
    axis->distance = wanted + (change + push) * keep;

    if (fabsf(axis->distance - (float)axis->pixels) > 0.75f) {
        axis->pixels = (int)lroundf(axis->distance);
    }
}

static void put(Axis* axis, float distance)
{
    axis->distance = distance;
    axis->speed = 0.0f;
    axis->pixels = (int)lroundf(distance);
}

// ----- What to look at -----

// Zoomed in, somebody who stands in the middle with their feet would have the head at
// the top of the screen. So the middle of their body stays where it is at 1:1.
static float above_feet(void)
{
    return HEAD / 2.0f * (1.0f - 1.0f / SDL_max(flip_view_scale(), 1.0f));
}

static bool is_out_of_reach(float x, float y)
{
    return fabsf(x) > OUT_OF_REACH || fabsf(y) > OUT_OF_REACH;
}

// Where somebody's feet can be, seen from the hero's place at the middle of the screen.
static SDL_FRect room_for(const Margins* margins)
{
    SDL_FPoint size = flip_view_world_size();
    float scale = flip_view_scale();
    SDL_FRect room;

    room.x = margins->side / scale - size.x / 2.0f;
    room.y = HEAD + margins->top / scale - size.y / 2.0f - above_feet();
    room.w = size.x - 2.0f * margins->side / scale;
    room.h = size.y - HEAD - (margins->top + margins->bottom) / scale;
    return room;
}

// How far to move over, so that something this far away gets into the room.
static SDL_FPoint move_into(const SDL_FRect* room, SDL_FPoint distance)
{
    return (SDL_FPoint) {
        distance.x - SDL_clamp(distance.x, room->x, room->x + room->w),
        distance.y - SDL_clamp(distance.y, room->y, room->y + room->h),
    };
}

// The same, but only so far that the hero stays on the screen as well.
static SDL_FPoint keep_hero(SDL_FPoint move)
{
    SDL_FRect room = room_for(&for_hero);

    return (SDL_FPoint) {
        SDL_clamp(move.x, -room.x - room.w, -room.x),
        SDL_clamp(move.y, -room.y - room.h, -room.y),
    };
}

static bool is_shown_after(SDL_FPoint move, SDL_FPoint distance)
{
    SDL_FRect room = room_for(&at_least);
    SDL_FPoint place = { distance.x - move.x, distance.y - move.y };

    return SDL_PointInRectFloat(&place, &room);
}

// Zoomed in, there isn't always room for both. Whoever the player has just chosen is
// shown without the hero then, or nobody would know who's meant. What offers itself
// doesn't take the hero off the screen.
static SDL_FPoint towards(SDL_FPoint place, bool goes_first)
{
    SDL_FPoint hero = flip_glide_place();
    SDL_FPoint distance = { place.x - hero.x, place.y - hero.y };
    SDL_FRect room = room_for(&for_target);
    SDL_FPoint move = move_into(&room, distance);
    SDL_FPoint with_hero = keep_hero(move);

    // They'll be forgotten in a moment.
    if (is_out_of_reach(distance.x, distance.y)) {
        return (SDL_FPoint) { 0.0f, 0.0f };
    }

    return goes_first && !is_shown_after(with_hero, distance) ? move : with_hero;
}

static SDL_FPoint towards_target(void)
{
    const FlipTarget* target = flip_target();
    SDL_Point there;

    // Not yet: L1 may turn out to be held for the names.
    if (flip_pad.held[FLIP_L1]) {
        return (SDL_FPoint) { 0.0f, 0.0f };
    }

    // What offers itself is on the screen already.
    if (!flip_target_was_picked() && !flip_fight_is_on()) {
        return (SDL_FPoint) { 0.0f, 0.0f };
    }

    if (target == NULL || target->obj == OBJ_HANDLE_NULL || !obj_handle_is_valid(target->obj)) {
        return (SDL_FPoint) { 0.0f, 0.0f };
    }

    there = flip_map_point_of(target->obj);
    return towards((SDL_FPoint) { (float)there.x, (float)there.y }, target_first && flip_target_was_picked());
}

// While aiming, that's what the pointer was put on. Once a stick moves it, the camera
// stays where it is.
static SDL_FPoint towards_aim(void)
{
    SDL_Point there;

    if (!flip_aim_spot(&there)) {
        return (SDL_FPoint) { across.distance, down.distance };
    }

    return towards((SDL_FPoint) { (float)there.x, (float)there.y }, true);
}

static SDL_FPoint ahead(void)
{
    FlipStick heading = flip_walk_heading();
    float scale = flip_view_scale();

    return (SDL_FPoint) { heading.x * LEAD_X / scale, heading.y * LEAD_Y / scale };
}

static SDL_FPoint wanted_distance(void)
{
    if (flip_is_walking()) {
        target_first = false;
    }

    if (followed != flip_hero() || flip_is_walking()) {
        return ahead();
    }

    return flip_aim_is_on() ? towards_aim() : towards_target();
}

// ----- Moving the picture -----

// The engine doesn't scroll past the edge of the map, not even in the other
// direction. So each one is tried alone. Returns whether it moved at all.
static bool scroll_picture(int dx, int dy)
{
    int64_t before_x;
    int64_t before_y;
    int64_t after_x;
    int64_t after_y;

    location_origin_get(&before_x, &before_y);
    scroll_by(dx, dy);
    location_origin_get(&after_x, &after_y);

    if (after_x == before_x && after_y == before_y && dx != 0 && dy != 0) {
        scroll_by(dx, 0);
        scroll_by(0, dy);
        location_origin_get(&after_x, &after_y);
    }

    flip_view_shift((float)(after_x - before_x), (float)(after_y - before_y));
    return after_x != before_x || after_y != before_y;
}

// How far the view has to move within the picture to have `center` in its
// middle.
static SDL_Point pan_to_center(void)
{
    int64_t x;
    int64_t y;

    location_origin_get(&x, &y);
    return (SDL_Point) {
        (int)(x + center.x) - FLIP_GAME_WIDTH / 2,
        (int)(y + center.y - (int)above_feet()) - FLIP_GAME_HEIGHT / 2,
    };
}

// Moving the view costs nothing, but there's only so much picture around it.
// Then the picture moves by enough to last for a while. At the edge of the map it
// can't, and the view goes as far as there's picture.
static void show_center(void)
{
    SDL_Point pan = pan_to_center();
    SDL_Point before = flip_view_pan;
    SDL_Point most = flip_view_most_pan();
    int dx = SDL_abs(pan.x) > SDL_min(most.x, SCROLL_X) ? -pan.x : 0;
    int dy = SDL_abs(pan.y) > SDL_min(most.y, SCROLL_Y) ? -pan.y : 0;

    if ((dx != 0 || dy != 0) && scroll_picture(dx, dy)) {
        pan = pan_to_center();
        flip_redraw();
    }

    flip_view_pan.x = SDL_clamp(pan.x, -most.x, most.x);
    flip_view_pan.y = SDL_clamp(pan.y, -most.y, most.y);
    if (flip_view_pan.x != before.x || flip_view_pan.y != before.y) {
        flip_redraw();
    }
}

// ----- Looking around -----

// Zoomed in, the middle goes further by what's missing at the sides, so that one can look
// as far as at 1:1.
static float most_away(int tiles, int tile_size, float at_full_size, float shown)
{
    float most = tiles == 0 ? 4000.0f : (float)(tiles * tile_size);

    return most + SDL_max((at_full_size - shown) / 2.0f, 0.0f);
}

static void look(int dx, int dy, float seconds)
{
    SDL_FPoint hero = flip_glide_place();
    SDL_FPoint shown = flip_view_world_size();
    int tiles = scroll_distance_get();
    float far_x = most_away(tiles, 80, FLIP_SCREEN_WIDTH, shown.x);
    float far_y = most_away(tiles, 40, FLIP_SCREEN_HEIGHT, shown.y);
    float distance = LOOK_SPEED * seconds / flip_view_scale();

    if (!is_away) {
        is_away = true;
        away = (SDL_FPoint) { (float)center.x, (float)center.y };
    }

    away.x += (float)dx * distance;
    away.y += (float)dy * distance * 0.75f;
    away.x = SDL_clamp(away.x, hero.x - far_x, hero.x + far_x);
    away.y = SDL_clamp(away.y, hero.y - far_y, hero.y + far_y);
}

void flip_camera_look_with_pointer(float seconds)
{
    int dx;
    int dy;

    if (flip_pointer_is_shown() && flip_pointer_at_edge(&dx, &dy)) {
        look(dx, dy, seconds);
    }
}

void flip_camera_return(void)
{
    if (is_away) {
        is_away = false;
        put(&across, (float)center.x - flip_glide_place().x);
        put(&down, (float)center.y - flip_glide_place().y);
    }
}

void flip_camera_show_target(void)
{
    flip_camera_return();
    target_first = true;
}

bool flip_camera_is_away(void)
{
    return is_away;
}

// ----- Every frame -----

static int64_t whom_to_follow(void)
{
    int64_t actor = flip_fight_actor();

    if (actor != OBJ_HANDLE_NULL) {
        return actor;
    }

    // Between two turns, or while someone acts out of sight, it stays where it is.
    return flip_fight_is_on() && followed != OBJ_HANDLE_NULL && obj_handle_is_valid(followed)
        ? followed
        : flip_hero();
}

// Starts from where the camera is now, unless that's too far away.
static void follow(int64_t obj)
{
    SDL_FPoint place;
    float dx;
    float dy;

    followed = obj;
    is_away = false;
    target_first = false;
    flip_glide_tick(obj, 0.0f);
    place = flip_glide_place();
    dx = (float)center.x - place.x;
    dy = (float)center.y - place.y;

    if (fabsf(dx) > FAR_AWAY || fabsf(dy) > FAR_AWAY) {
        dx = 0.0f;
        dy = 0.0f;
    }
    put(&across, dx);
    put(&down, dy);
}

static void go_along(float seconds)
{
    SDL_FPoint place = flip_glide_place();
    SDL_FPoint wanted = wanted_distance();

    // They were put somewhere else.
    if (fabsf(place.x + across.distance - (float)center.x) > FAR_AWAY
        || fabsf(place.y + down.distance - (float)center.y) > FAR_AWAY) {
        put(&across, 0.0f);
        put(&down, 0.0f);
    }

    settle(&across, wanted.x, seconds);
    settle(&down, wanted.y, seconds);
    center.x = (int)floorf(place.x) + across.pixels;
    center.y = (int)floorf(place.y) + down.pixels;
}

void flip_camera_tick(float seconds)
{
    int64_t obj = whom_to_follow();

    flip_half_tick(seconds);

    if (obj == OBJ_HANDLE_NULL) {
        return;
    }

    if (obj != followed) {
        follow(obj);
    }
    flip_glide_tick(obj, seconds);

    // The hero was put somewhere else while the player looked around.
    is_away = is_away && !is_out_of_reach(away.x - flip_glide_place().x, away.y - flip_glide_place().y);

    if (is_away) {
        center = (SDL_Point) { (int)away.x, (int)away.y };
    } else {
        go_along(seconds);
    }

    show_center();
}

void flip_camera_reset(void)
{
    followed = OBJ_HANDLE_NULL;
    is_away = false;
    flip_glide_reset();
}
