#include "flip/pointer.h"

#include <math.h>

#include <tig/tig.h>

#include "flip/view.h"

// Pixels on the Flip's screen per second. It starts slowly, to land on small
// things, and gets faster while the stick stays pushed, to cross the screen.
#define SPEED_START 170.0f
#define SPEED_TOP 520.0f
#define SPEED_FINE 70.0f
#define SPEEDUP_SECONDS 0.6f

// Where the game finds a hidden pointer: far from everything.
#define AWAY -10000

#define NOBODY -1

static SDL_FPoint position = { FLIP_GAME_WIDTH / 2.0f, FLIP_GAME_HEIGHT / 2.0f };
static bool shown = true;

// How long the stick has been pushed.
static float pushed_seconds;

static int edge_x;
static int edge_y;

// Which pad button holds each mouse button down.
static int holders[TIG_MOUSE_BUTTON_COUNT] = { NOBODY, NOBODY, NOBODY };

static void tell_game(void)
{
    tig_mouse_set_position((int)position.x, (int)position.y);
}

void flip_pointer_move(float x, float y)
{
    position.x = SDL_clamp(x, 0.0f, FLIP_GAME_WIDTH - 1.0f);
    position.y = SDL_clamp(y, 0.0f, FLIP_GAME_HEIGHT - 1.0f);
    shown = true;
    tell_game();
}

SDL_FPoint flip_pointer_position(void)
{
    return position;
}

void flip_pointer_show(void)
{
    if (!shown) {
        shown = true;
        tell_game();
    }
}

void flip_pointer_hide(void)
{
    if (shown) {
        shown = false;
        tig_mouse_set_position(AWAY, AWAY);
    }
}

bool flip_pointer_is_shown(void)
{
    return shown;
}

// Moves a position into the view. Returns which side it was past.
static int keep_between(float* value, float low, float high)
{
    if (*value < low) {
        *value = low;
        return -1;
    }

    if (*value > high) {
        *value = high;
        return 1;
    }

    return 0;
}

static void clamp_to_view(int* side_x, int* side_y)
{
    const SDL_FRect* view = flip_view_target();

    *side_x = keep_between(&position.x, view->x, view->x + view->w - 1.0f);
    *side_y = keep_between(&position.y, view->y, view->y + view->h - 1.0f);
}

void flip_pointer_keep_in_view(void)
{
    int side_x;
    int side_y;

    clamp_to_view(&side_x, &side_y);
    if (shown && (side_x != 0 || side_y != 0)) {
        tell_game();
    }
}

static float speed(float push, bool fine)
{
    float ramp = SDL_min(pushed_seconds / SPEEDUP_SECONDS, 1.0f);
    float top = SPEED_START + (SPEED_TOP - SPEED_START) * ramp;

    // Squared, so a light push is precise and a full one is fast.
    return (fine ? SPEED_FINE : top) * push * push;
}

void flip_pointer_push(FlipStick stick, bool fine, float seconds)
{
    const SDL_FRect* view = flip_view_target();
    float push = sqrtf(stick.x * stick.x + stick.y * stick.y);
    float distance;

    edge_x = 0;
    edge_y = 0;

    if (push == 0.0f) {
        pushed_seconds = 0.0f;
        return;
    }

    pushed_seconds += seconds;

    // The same speed on the screen, however much of the picture it shows.
    distance = speed(push, fine) * seconds * view->w / FLIP_SCREEN_WIDTH;
    position.x += stick.x / push * distance;
    position.y += stick.y / push * distance;
    clamp_to_view(&edge_x, &edge_y);

    shown = true;
    tell_game();
}

bool flip_pointer_at_edge(int* dx, int* dy)
{
    *dx = edge_x;
    *dy = edge_y;
    return edge_x != 0 || edge_y != 0;
}

void flip_pointer_press(int mouse_button, FlipButton held_by)
{
    if (holders[mouse_button] != NOBODY) {
        return;
    }

    holders[mouse_button] = held_by;
    flip_pointer_show();
    tig_mouse_set_button(mouse_button, true);
}

void flip_pointer_release(FlipButton held_by)
{
    int index;

    for (index = 0; index < TIG_MOUSE_BUTTON_COUNT; index++) {
        if (holders[index] == (int)held_by) {
            holders[index] = NOBODY;
            tig_mouse_set_button(index, false);
        }
    }
}

void flip_pointer_click(int mouse_button)
{
    flip_pointer_show();
    tig_mouse_set_button(mouse_button, true);
    tig_mouse_set_button(mouse_button, false);
}

void flip_key(SDL_Scancode scancode)
{
    SDL_Keycode key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);

    tig_kb_set_key(key, scancode, true);
    tig_kb_set_key(key, scancode, false);
}
