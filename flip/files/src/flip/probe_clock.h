#ifndef ARCANUM_FLIP_PROBE_CLOCK_H_
#define ARCANUM_FLIP_PROBE_CLOCK_H_

#include <stdbool.h>

#include <SDL3/SDL.h>

// Fast virtual clock for play-tests. Off unless both ARC_FLIP_PROBE and
// ARC_FLIP_FAST=1 are set and the process supplies the flip_qa_clock_* hooks.
// Without those, every function below does nothing.

void flip_probe_clock_init(void);
bool flip_probe_clock_enabled(void);

// Virtual clock in nanoseconds for flip.c's real_time_ns().
bool flip_probe_clock_ns(Uint64* out);

// Replaces flip.c's wait_for_frame(). Advances the virtual clock without
// sleeping while a `wait` is running, and wakes early on new probe
// questions while idle. Also keeps static loops (like slide_ui) ticking once
// the probe is open.
bool flip_probe_clock_wait_frame(int ask_fd, bool flipped);

// Simulates `slow` and `freeze` on the virtual clock instead of
// sleeping in real time.
void flip_probe_clock_set_slow(int slow_ms, int hitch_ms);
bool flip_probe_clock_freeze(int ms);

// For `wait MS`: steps frames as fast as the CPU can until MS virtual
// milliseconds have passed, then lets that final frame render before replying.
void flip_probe_clock_begin_wait(int ms);
bool flip_probe_clock_is_waiting(void);
// Whether a movie has just ended the wait. True only once.
bool flip_probe_clock_interrupted(void);
bool flip_probe_clock_wait_done(void);
bool flip_probe_clock_take_finish(void);

// Current clock in milliseconds (virtual when fast mode is on, else SDL_GetTicks).
Uint64 flip_probe_clock_ms(void);

#endif /* ARCANUM_FLIP_PROBE_CLOCK_H_ */
