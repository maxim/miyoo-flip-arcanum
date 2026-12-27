#include "flip/view.h"

#include "game/gamelib.h"
#include "game/settings.h"

// L3 and R3 set the scale in percent. At 80 the whole picture fits.
// Above 100, a narrower view makes the characters easier to see.
static const int zoom_steps[] = { 80, 100, 150, 200, 250 };

#define FIRST_ZOOM 100
#define ZOOM_KEY "flip zoom"

#define TRAVEL_SECONDS 0.14f

SDL_FRect flip_view = { 0.0f, 0.0f, FLIP_GAME_WIDTH, FLIP_GAME_HEIGHT };

static SDL_FRect start = { 0.0f, 0.0f, FLIP_GAME_WIDTH, FLIP_GAME_HEIGHT };
static SDL_FRect target = { 0.0f, 0.0f, FLIP_GAME_WIDTH, FLIP_GAME_HEIGHT };

SDL_Point flip_view_pan;

static SDL_FRect looked_at;
static bool looks_at_part;

// From 0 at the start to 1 at the target.
static float progress = 1.0f;

void flip_view_go(const SDL_FRect* rect)
{
    if (SDL_RectsEqualFloat(&target, rect)) {
        return;
    }

    start = flip_view;
    target = *rect;
    progress = 0.0f;
}

void flip_view_jump(const SDL_FRect* rect)
{
    target = *rect;
    flip_view = target;
    progress = 1.0f;
}

void flip_view_follow(const SDL_FRect* rect)
{
    target = *rect;
    if (progress >= 1.0f) {
        flip_view = target;
    }
}

void flip_view_shift(float dx, float dy)
{
    start.x += dx;
    start.y += dy;
    flip_view.x += dx;
    flip_view.y += dy;
}

const SDL_FRect* flip_view_target(void)
{
    return &target;
}

static float between(float from, float to, float part)
{
    return from + (to - from) * part;
}

bool flip_view_update(float seconds)
{
    float left;
    float eased;

    if (progress >= 1.0f) {
        return false;
    }

    progress += seconds / TRAVEL_SECONDS;
    if (progress >= 1.0f) {
        flip_view_jump(&target);
        return true;
    }

    // Leaves fast and arrives gently, so it feels quick.
    left = 1.0f - progress;
    eased = 1.0f - left * left * left;

    flip_view.x = between(start.x, target.x, eased);
    flip_view.y = between(start.y, target.y, eased);
    flip_view.w = between(start.w, target.w, eased);
    flip_view.h = between(start.h, target.h, eased);

    // The camera may have moved the start out of the picture.
    flip_view.x = SDL_clamp(flip_view.x, 0.0f, FLIP_GAME_WIDTH - flip_view.w);
    flip_view.y = SDL_clamp(flip_view.y, 0.0f, FLIP_GAME_HEIGHT - flip_view.h);
    return true;
}

SDL_FPoint flip_view_to_game(float x, float y)
{
    SDL_FPoint point;

    point.x = flip_view.x + x * flip_view.w / FLIP_SCREEN_WIDTH;
    point.y = flip_view.y + y * flip_view.h / FLIP_SCREEN_HEIGHT;
    return point;
}

SDL_FPoint flip_view_to_screen(float x, float y)
{
    SDL_FPoint point;

    point.x = (x - flip_view.x) * FLIP_SCREEN_WIDTH / flip_view.w;
    point.y = (y - flip_view.y) * FLIP_SCREEN_HEIGHT / flip_view.h;
    return point;
}

// ----- Zoom -----

// The step that's nearest to what's in the options, which may be from another version.
static int zoom_step(void)
{
    int percent = settings_get_value(&settings, ZOOM_KEY);
    int nearest = 0;
    int index;

    if (percent <= 0) {
        percent = FIRST_ZOOM;
    }

    for (index = 1; index < (int)SDL_arraysize(zoom_steps); index++) {
        if (SDL_abs(zoom_steps[index] - percent) < SDL_abs(zoom_steps[nearest] - percent)) {
            nearest = index;
        }
    }

    return nearest;
}

void flip_view_zoom(int direction)
{
    int step = zoom_step() + direction;

    if (step >= 0 && step < (int)SDL_arraysize(zoom_steps)) {
        settings_set_value(&settings, ZOOM_KEY, zoom_steps[step]);
    }
}

float flip_view_scale(void)
{
    return (float)zoom_steps[zoom_step()] / 100.0f;
}

static SDL_FPoint size_at(float scale)
{
    return (SDL_FPoint) { FLIP_SCREEN_WIDTH / scale, FLIP_SCREEN_HEIGHT / scale };
}

SDL_FPoint flip_view_world_size(void)
{
    return size_at(flip_view_scale());
}

SDL_FRect flip_view_wide(void)
{
    SDL_FRect wide = flip_view;

    wide.w = SDL_max(flip_view.w, FLIP_SCREEN_WIDTH);
    wide.h = SDL_max(flip_view.h, FLIP_SCREEN_HEIGHT);
    wide.x -= (wide.w - flip_view.w) / 2.0f;
    wide.y -= (wide.h - flip_view.h) / 2.0f;
    return wide;
}

SDL_Point flip_view_most_pan(void)
{
    SDL_FPoint size = flip_view_world_size();

    return (SDL_Point) {
        (int)((FLIP_GAME_WIDTH - size.x) / 2.0f),
        (int)((FLIP_GAME_HEIGHT - size.y) / 2.0f),
    };
}

// ----- Where the view belongs -----

// With this part of the picture in the middle, as far as the picture's edges allow.
static SDL_FRect view_around(const SDL_FRect* part, float scale)
{
    SDL_FPoint size = size_at(scale);
    SDL_FRect view = { 0.0f, 0.0f, size.x, size.y };

    view.x = SDL_floorf(part->x + (part->w - view.w) / 2.0f);
    view.y = SDL_floorf(part->y + (part->h - view.h) / 2.0f);
    view.x = SDL_clamp(view.x, 0.0f, FLIP_GAME_WIDTH - view.w);
    view.y = SDL_clamp(view.y, 0.0f, FLIP_GAME_HEIGHT - view.h);
    return view;
}

static SDL_FRect view_of_world(void)
{
    SDL_FPoint size = flip_view_world_size();

    return (SDL_FRect) {
        (FLIP_GAME_WIDTH - size.x) / 2.0f + (float)flip_view_pan.x,
        (FLIP_GAME_HEIGHT - size.y) / 2.0f + (float)flip_view_pan.y,
        size.x,
        size.y,
    };
}

void flip_view_look_at(const SDL_FRect* part)
{
    looks_at_part = part != NULL;
    if (part != NULL) {
        looked_at = *part;
    }
}

bool flip_view_looks_at_part(void)
{
    return looks_at_part;
}

SDL_FRect flip_view_wanted(bool in_world)
{
    if (looks_at_part) {
        return view_around(&looked_at, in_world ? SDL_max(flip_view_scale(), 1.0f) : 1.0f);
    }

    return in_world
        ? view_of_world()
        : (SDL_FRect) { 0.0f, 0.0f, FLIP_GAME_WIDTH, FLIP_GAME_HEIGHT };
}
