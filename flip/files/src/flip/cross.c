#include "flip/cross.h"

#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/step.h"
#include "flip/things.h"
#include "game/location.h"
#include "game/obj.h"

// How long the stick has to push until we say something, and then until the
// hero goes. Together that's much longer than anyone runs against a wall by
// accident, and the second part is long enough to read the notice.
#define ASK_MS 800
#define CROSS_MS 1500

// Without a push for this long, it starts over. Letting go of the stick says so by
// itself, so this may be longer than any slow frame on the Flip.
#define PAUSE_MS 500

// The hero has to have set out by then.
#define SET_OUT_MS 600

static int64_t pushed_at; // the trap's tile, or 0
static Uint64 push_began;
static Uint64 last_push;
static bool has_asked;

// The tile with the trap that the hero is stepping on now, or 0.
static int64_t crossing;
static Uint64 crossing_began;

static void ask(void)
{
    flip_notice_add(flip_color_gold, "There's a trap in the way. Keep pushing to walk over it.");
    has_asked = true;
}

// The permission lasts for this one step, and only counts beside the trap. The
// followers need none: a trap is gone once it has gone off, so they just come
// after.
static bool hero_is_crossing(int64_t hero)
{
    if (crossing == 0) {
        return false;
    }

    if (flip_place_of(hero) == crossing
        || location_dist(flip_place_of(hero), crossing) > 1
        || (!flip_is_busy(hero) && SDL_GetTicks() - crossing_began > SET_OUT_MS)) {
        crossing = 0;
    }

    return crossing != 0;
}

bool flip_cross_push(int64_t loc)
{
    Uint64 now = SDL_GetTicks();

    // Already on the way. There may be a door to open first.
    if (loc == crossing && hero_is_crossing(flip_hero())) {
        return true;
    }

    if (loc != pushed_at || now - last_push > PAUSE_MS) {
        pushed_at = loc;
        push_began = now;
        has_asked = false;
    }
    last_push = now;

    if (!has_asked && now - push_began >= ASK_MS) {
        ask();
    }

    if (now - push_began < ASK_MS + CROSS_MS) {
        return false;
    }

    pushed_at = 0;
    crossing = loc;
    crossing_began = now;
    return true;
}

// A step that has begun ends on the trap, as any other step does. Before that,
// letting go or turning away takes the permission back.
void flip_cross_let_go(void)
{
    pushed_at = 0;
    if (crossing != 0 && flip_step_place(flip_hero()) != crossing) {
        crossing = 0;
    }
}

void flip_cross_reset(void)
{
    pushed_at = 0;
    crossing = 0;
}

bool flip_crosses_trap(int64_t obj, int64_t loc)
{
    if (!flip_enabled() || obj == OBJ_HANDLE_NULL || loc != crossing) {
        return false;
    }

    return obj == flip_hero() && hero_is_crossing(obj);
}
