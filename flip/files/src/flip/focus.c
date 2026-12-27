#include "flip/focus.h"

#include "flip/layer.h"
#include "flip/paint.h"
#include "flip/pointer.h"
#include "flip/view.h"

// As many as the engine can have.
#define MAX_BUTTONS 400

// What a target costs for being out of line with where we are, on top of its
// distance.
#define OUT_OF_LINE 80
#define PER_PIXEL_OUT_OF_LINE 3

static tig_button_handle_t focused = TIG_BUTTON_HANDLE_INVALID;

bool flip_focus_button_rect(tig_button_handle_t button_handle, TigRect* rect)
{
    TigButtonState state;
    TigButtonData button;
    TigWindowData window;
    bool hidden;

    if (button_handle == TIG_BUTTON_HANDLE_INVALID
        || tig_button_state_get(button_handle, &state) != TIG_OK
        || tig_button_is_hidden(button_handle, &hidden) != TIG_OK
        || hidden
        || tig_button_data(button_handle, &button) != TIG_OK
        || tig_window_data(button.window_handle, &window) != TIG_OK) {
        return false;
    }

    rect->x = window.rect.x + button.x;
    rect->y = window.rect.y + button.y;
    rect->width = button.width;
    rect->height = button.height;

    // The engine knows which button is on top there.
    return tig_button_get_at_position(rect->x + rect->width / 2, rect->y + rect->height / 2) == button_handle;
}

static bool is_before(const TigRect* a, const TigRect* b)
{
    return a->y < b->y || (a->y == b->y && a->x < b->x);
}

static tig_button_handle_t find_first(void)
{
    tig_button_handle_t first = TIG_BUTTON_HANDLE_INVALID;
    TigRect first_rect;
    TigRect rect;
    int handle;

    for (handle = 0; handle < MAX_BUTTONS; handle++) {
        if (flip_focus_button_rect(handle, &rect)
            && (first == TIG_BUTTON_HANDLE_INVALID || is_before(&rect, &first_rect))) {
            first = handle;
            first_rect = rect;
        }
    }

    return first;
}

tig_button_handle_t flip_focus_button(void)
{
    TigRect rect;

    if (!flip_focus_button_rect(focused, &rect)) {
        focused = find_first();
    }

    return focused;
}

void flip_focus_set(tig_button_handle_t button_handle)
{
    focused = button_handle;
    flip_redraw();
}

// How far apart two spans are, or 0 if they overlap.
static int gap_between(int a, int a_size, int b, int b_size)
{
    return SDL_max(SDL_max(b - (a + a_size), a - (b + b_size)), 0);
}

// What it costs to go from one to the other in this direction, or -1 if it
// isn't there.
static int cost(const TigRect* from, const TigRect* to, int dx, int dy)
{
    int distance_x = to->x + to->width / 2 - (from->x + from->width / 2);
    int distance_y = to->y + to->height / 2 - (from->y + from->height / 2);
    int ahead = dx != 0 ? distance_x * dx : distance_y * dy;
    int across = SDL_abs(dx != 0 ? distance_y : distance_x);
    int gap = dx != 0
        ? gap_between(from->y, from->height, to->y, to->height)
        : gap_between(from->x, from->width, to->x, to->width);
    int most_across = dx != 0 ? ahead : 2 * ahead;

    if (ahead <= 2 || (gap > 0 && across > most_across)) {
        return -1;
    }

    return ahead + across + (gap > 0 ? OUT_OF_LINE + PER_PIXEL_OUT_OF_LINE * gap : 0);
}

bool flip_focus_step(int dx, int dy)
{
    tig_button_handle_t best = TIG_BUTTON_HANDLE_INVALID;
    int best_cost = 0;
    TigRect from;
    TigRect to;
    int handle;

    if (!flip_focus_button_rect(flip_focus_button(), &from)) {
        return false;
    }

    for (handle = 0; handle < MAX_BUTTONS; handle++) {
        int handle_cost;

        if (handle == (int)focused || !flip_focus_button_rect(handle, &to)) {
            continue;
        }

        handle_cost = cost(&from, &to, dx, dy);
        if (handle_cost >= 0 && (best == TIG_BUTTON_HANDLE_INVALID || handle_cost < best_cost)) {
            best = handle;
            best_cost = handle_cost;
        }
    }

    if (best == TIG_BUTTON_HANDLE_INVALID) {
        return false;
    }

    flip_focus_set(best);
    return true;
}
