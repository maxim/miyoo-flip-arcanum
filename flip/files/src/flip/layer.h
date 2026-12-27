#ifndef ARCANUM_FLIP_LAYER_H_
#define ARCANUM_FLIP_LAYER_H_

#include <stdbool.h>
#include <stddef.h>

#include "flip/pad.h"

// Who gets the buttons and the screen. README.md shows how to write one.
//
// At the bottom is always one *ground*: the world, a window of the game, a
// conversation, a movie. It follows what the game does by itself (grounds.c).
// On top of it we can *open* layers of our own, such as a panel. The topmost
// layer gets all the input. Closing it gives the input back to the one below.
//
// If the game puts another ground on top, for instance a question that needs an
// answer, our open layers wait with their own ground until it's back. If their
// ground closes, they're closed too.

typedef enum FlipViewKind {
    // Whatever is shown beneath this layer.
    FLIP_VIEW_SAME,

    // The world, as near as the player zoomed it with L3 and R3.
    FLIP_VIEW_WORLD,

    // All of the game's picture.
    FLIP_VIEW_WHOLE,
} FlipViewKind;

// Whether the world holds still while a layer is open, on top or not (still.c).
typedef enum FlipStill {
    FLIP_STILL_NEVER,

    // Only in a fight in real time, where every second counts. In a fight in
    // turns the others wait anyway. Outside of a fight the game's clock goes
    // on, so nobody can sit out a poison, or get more out of a spell.
    FLIP_STILL_IN_FIGHT,

    // For something that waits until the player is there.
    FLIP_STILL_ALWAYS,
} FlipStill;

// Leave out what you don't need.
typedef struct FlipLayer {
    const char* name;

    // For a ground: whether the game has this open now, on top or not.
    bool (*active)(void);

    // For a ground: once it's on top, whatever was opened on another one closes. It
    // would come back at the end, just where the next press goes.
    bool takes_over;

    // For a ground: what the screen shows. Without `bars`, only the world and
    // questions are shown, not the game's own bars and other windows.
    FlipViewKind view;
    bool bars;

    // The engine's messages appear as notices. They always do without `bars`,
    // because the original shows them there.
    bool notices;

    // The right stick moves the game's pointer, and buttons that `press`
    // doesn't take do what's in `flip_usual_press`.
    bool pointer;

    // Whether the world waits while this is open.
    FlipStill still;

    // The left stick works like the D-pad, through `step`.
    bool stick_steps;

    // It's on top now, or it isn't any more. One we opened also gets `closed`
    // when it closes. A ground can ask its own `active` in `leave`.
    void (*enter)(void);
    void (*leave)(void);
    void (*closed)(void);

    // A button goes down. Return true if you take it.
    bool (*press)(FlipButton button);

    // For a button you took: it was let go quickly, or it's still held after a
    // moment (once), or it's let go after that.
    void (*tap)(FlipButton button);
    void (*hold)(FlipButton button);
    void (*release)(FlipButton button);

    // The D-pad: once when pressed, then again and again while it's held.
    // One of dx and dy is -1 or 1.
    void (*step)(int dx, int dy);

    // Every frame while it's on top. `flip_pad` has the sticks.
    void (*tick)(float seconds);

    // Draws with paint.h. Called only when something changed, so call
    // `flip_redraw` whenever it should look different.
    void (*draw)(void);

    // Says what the buttons do right now, with guide.h. Holding Select shows it.
    void (*guide)(void);

    // For play-tests: writes what it shows as words, such as "focus=Talk".
    void (*describe)(char* text, size_t size);
} FlipLayer;

// The grounds from top to bottom, ending with NULL (grounds.c). The first one
// that's active counts. The last one always is.
extern const FlipLayer* const flip_grounds[];

// Opens a layer on top of everything, or closes one, wherever it is.
void flip_layer_open(const FlipLayer* layer);
void flip_layer_close(const FlipLayer* layer);
bool flip_layer_is_open(const FlipLayer* layer);

// Closes everything we've opened.
void flip_layer_close_all(void);

// The layer that gets the input now.
const FlipLayer* flip_layer_top(void);

// The ground now, and the one that decides the view.
const FlipLayer* flip_layer_ground(void);
const FlipLayer* flip_layer_scene(void);

// The strongest wish for the world to hold still, of all that's on the screen.
FlipStill flip_layer_still(void);

// The next frame has to be drawn again.
void flip_redraw(void);

// In `step`: whether it comes from holding the D-pad or the stick.
bool flip_step_is_repeat(void);

// For a button that has just been part of something bigger, such as Select in
// Select + L1: it gets no tap or hold any more.
void flip_button_used(FlipButton button);

// What a button does while a layer with a pointer has no use for it: A and B
// are the mouse's buttons, Start is Escape.
bool flip_usual_press(FlipButton button);

// Whether A was just pressed on another layer already. Fingers press twice
// easily, and the second one isn't meant for whatever has come up since.
bool flip_layer_is_double_a(void);

// The rest is for flip.c.

// Each frame in this order: the time that passed, what was pressed since, and what
// comes of both.
void flip_layer_pass_time(float seconds);
void flip_layer_press(FlipPress press);
void flip_layer_tick(float seconds);

void flip_layer_draw(void);

// Whether anything has to be drawn since the last time this was asked.
bool flip_layer_take_redraw(void);

#endif /* ARCANUM_FLIP_LAYER_H_ */
