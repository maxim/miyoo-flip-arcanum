#ifndef ARCANUM_FLIP_PAD_H_
#define ARCANUM_FLIP_PAD_H_

#include <stdbool.h>

#include <SDL3/SDL.h>

// The Flip's own buttons and sticks.

// Named as printed on the Flip. The Menu button belongs to spruceOS.
typedef enum FlipButton {
    FLIP_A,
    FLIP_B,
    FLIP_X,
    FLIP_Y,
    FLIP_L1,
    FLIP_R1,
    FLIP_L2,
    FLIP_R2,
    FLIP_L3,
    FLIP_R3,
    FLIP_SELECT,
    FLIP_START,
    FLIP_UP,
    FLIP_DOWN,
    FLIP_LEFT,
    FLIP_RIGHT,
    FLIP_BUTTON_COUNT,
} FlipButton;

// How far a stick is pushed: right and down are positive, all the way is a
// length of 1. Inside the dead zone it's exactly 0, 0.
typedef struct FlipStick {
    float x;
    float y;
} FlipStick;

typedef struct FlipPad {
    bool held[FLIP_BUTTON_COUNT];
    FlipStick left;
    FlipStick right;
} FlipPad;

typedef struct FlipPress {
    FlipButton button;
    bool down;
} FlipPress;

// The pad as it is right now.
extern FlipPad flip_pad;

void flip_pad_init(void);

// Takes the pad's events. Returns true if this was one.
bool flip_pad_event(const SDL_Event* event);

// Once per frame, after the events: catches up with whatever they didn't tell.
void flip_pad_update(void);

// The next press or release, in the order they happened.
bool flip_pad_next(FlipPress* press);

// Lets go of everything. Buttons that are still held count again only after
// they've been released.
void flip_pad_forget(void);

// Where a stick at these raw values points, without its dead zone.
FlipStick flip_stick_from_raw(int x, int y);

#endif /* ARCANUM_FLIP_PAD_H_ */
