#define _GNU_SOURCE
#include "flip/probe_clock.h"

#include <dlfcn.h>
#include <poll.h>
#include <time.h>

#include <tig/tig.h>

// Normal virtual frame step (matches flip.c's FRAME_NS and determinism.c).
#define FAST_STEP_MS 16

// Base frame work added to `slow` so slow frames match real container timing.
#define SLOW_WORK_MS 5

// Matches probe.c's HITCH_EVERY.
#define HITCH_EVERY 40

static bool fast_on;
static Uint64 (*qa_clock_ns)(void);
static void (*qa_clock_advance_ns)(Uint64 delta_ns);
static bool (*qa_clock_took_movie)(void);

static int slow_ms;
static int hitch_ms;
static int step_count;

static bool waiting;
static bool finish_wait;
static Uint64 wait_until_ns;
static bool skip_intro_movies;

static Uint64 idle_last_ns;
static Uint64 idle_due_ns;

static Uint64 monotonic_ns(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (Uint64)now.tv_sec * SDL_NS_PER_SECOND + (Uint64)now.tv_nsec;
}

static void disable_vsync_once(void)
{
    static bool done;
    SDL_Renderer* renderer;

    if (done) {
        return;
    }

    if (tig_video_renderer_get(&renderer) == TIG_OK && renderer != NULL) {
        SDL_SetRenderVSync(renderer, 0);
        done = true;
    }
}

void flip_probe_clock_init(void)
{
    const char* fast = SDL_getenv("ARC_FLIP_FAST");
    void (*enable_clock)(bool (*)(void));

    if (SDL_getenv("ARC_FLIP_PROBE") == NULL || fast == NULL || fast[0] != '1') {
        return;
    }

    qa_clock_ns = (Uint64 (*)(void))dlsym(RTLD_DEFAULT, "flip_qa_clock_ns");
    qa_clock_advance_ns = (void (*)(Uint64))dlsym(RTLD_DEFAULT, "flip_qa_clock_advance_ns");
    qa_clock_took_movie = (bool (*)(void))dlsym(RTLD_DEFAULT, "flip_qa_clock_took_movie");
    enable_clock = (void (*)(bool (*)(void)))dlsym(RTLD_DEFAULT, "flip_qa_clock_enable");
    if (qa_clock_ns != NULL && qa_clock_advance_ns != NULL && enable_clock != NULL) {
        enable_clock(tig_movie_is_playing);
        fast_on = true;
    }
}

bool flip_probe_clock_enabled(void)
{
    return fast_on;
}

bool flip_probe_clock_ns(Uint64* out)
{
    if (!fast_on) {
        return false;
    }

    *out = qa_clock_ns();
    return true;
}

Uint64 flip_probe_clock_ms(void)
{
    return fast_on ? qa_clock_ns() / SDL_NS_PER_MS : SDL_GetTicks();
}

static Uint64 next_step_ns(void)
{
    int ms = FAST_STEP_MS;

    step_count++;
    if (slow_ms > 0) {
        ms = (hitch_ms > 0 && step_count % HITCH_EVERY == 0 ? hitch_ms : slow_ms) + SLOW_WORK_MS;
    }
    return (Uint64)ms * SDL_NS_PER_MS;
}

bool flip_probe_clock_wait_frame(int ask_fd, bool flipped)
{
    Uint64 now;
    Uint64 target_step;

    if (!fast_on) {
        return false;
    }

    // Movies use real time. Startup loading before the probe opens
    // shouldn't be slowed down by idle pacing.
    if (tig_movie_is_playing() || (!flipped && ask_fd < 0)) {
        return true;
    }

    disable_vsync_once();

    // Unthrottled stepping during `wait MS`, except in unflipped static loops
    // like `slide_ui`, whose voiceover plays on the audio thread in real time.
    if (waiting && flipped) {
        qa_clock_advance_ns(next_step_ns());
        idle_last_ns = 0;
        idle_due_ns = 0;
        return true;
    }

    // Replying on the frame right after the wait's final frame finished presenting.
    if (finish_wait) {
        idle_last_ns = 0;
        idle_due_ns = 0;
        return true;
    }

    // Idle between commands: pace at real time so screenshots and bash work
    // don't race the game clock, but wake immediately when a new `ask` arrives.
    now = monotonic_ns();
    target_step = next_step_ns();
    if (idle_last_ns == 0) {
        idle_last_ns = now;
        idle_due_ns = now + target_step;
        qa_clock_advance_ns(target_step);
        return true;
    }

    if (now < idle_due_ns) {
        int remain_ms = (int)((idle_due_ns - now + SDL_NS_PER_MS - 1) / SDL_NS_PER_MS);
        struct pollfd pfd = { .fd = ask_fd, .events = POLLIN };

        if (ask_fd >= 0) {
            poll(&pfd, 1, remain_ms);
        } else {
            SDL_Delay((Uint32)remain_ms);
        }
        now = monotonic_ns();
    }

    // Advance a full frame step even when `poll()` woke early for an `ask`, so
    // consecutive queries don't see delta < 5 ms and freeze timeevent_ping().
    qa_clock_advance_ns(target_step);
    idle_due_ns = now >= idle_due_ns ? SDL_max(idle_due_ns + target_step, now) : now + target_step;
    idle_last_ns = now;
    return true;
}

void flip_probe_clock_set_slow(int new_slow_ms, int new_hitch_ms)
{
    slow_ms = new_slow_ms;
    hitch_ms = new_hitch_ms;
}

bool flip_probe_clock_freeze(int ms)
{
    if (!fast_on) {
        return false;
    }

    if (ms > 0) {
        qa_clock_advance_ns((Uint64)ms * SDL_NS_PER_MS);
    }
    return true;
}

void flip_probe_clock_begin_wait(int ms)
{
    Uint64 now = fast_on ? qa_clock_ns() : SDL_GetTicksNS();

    if (qa_clock_took_movie != NULL) {
        (void)qa_clock_took_movie();
    }
    wait_until_ns = now + (Uint64)(ms > 0 ? ms : 0) * SDL_NS_PER_MS;
    waiting = true;
    finish_wait = false;
}

bool flip_probe_clock_is_waiting(void)
{
    return waiting;
}

bool flip_probe_clock_interrupted(void)
{
    if (!waiting || qa_clock_took_movie == NULL || !qa_clock_took_movie()) {
        return false;
    }

    waiting = false;
    return true;
}

bool flip_probe_clock_wait_done(void)
{
    Uint64 now;

    if (!waiting) {
        return false;
    }

    now = fast_on ? qa_clock_ns() : SDL_GetTicksNS();
    if (now < wait_until_ns) {
        return false;
    }

    waiting = false;
    finish_wait = true;
    return true;
}

bool flip_probe_clock_take_finish(void)
{
    if (!finish_wait) {
        return false;
    }

    finish_wait = false;
    return true;
}

void flip_probe_note_newgame(void)
{
    skip_intro_movies = true;
}

bool flip_probe_skip_intro(void)
{
    if (!fast_on || !skip_intro_movies) {
        return false;
    }

    // Only the initial ShopMap -> Crash Site teleport's two intro movies.
    skip_intro_movies = false;
    return true;
}
