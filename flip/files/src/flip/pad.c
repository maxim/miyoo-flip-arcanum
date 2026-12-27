#include "flip/pad.h"

#include <math.h>
#include <string.h>

// The numbers the driver of the Flip's pad gives its buttons and axes.
#define AXIS_LEFT_X 0
#define AXIS_LEFT_Y 1
#define AXIS_L2 2
#define AXIS_RIGHT_X 3
#define AXIS_RIGHT_Y 4
#define AXIS_R2 5
#define AXIS_COUNT 6

#define AXIS_MAX 32767.0f

// Worn sticks rest a little off center, so this much counts as not pushed.
#define DEAD_ZONE 0.22f

// The triggers are axes too, resting at -32768. One counts as pressed from
// halfway, and as released only a good bit further back, so it can't flutter.
#define TRIGGER_DOWN 0
#define TRIGGER_UP -12000

// What's down when a pad appears was pressed before, for something else. Its
// first events tell, a moment later.
#define APPEARING_MS 200

#define QUEUE_SIZE 32

// In the order of the driver's numbers. -1 is spruce's Menu button.
static const int raw_buttons[] = {
    FLIP_B,
    FLIP_A,
    FLIP_Y,
    FLIP_X,
    FLIP_L1,
    FLIP_R1,
    FLIP_SELECT,
    FLIP_START,
    -1,
    FLIP_L3,
    FLIP_R3,
};

FlipPad flip_pad;

static SDL_Joystick* joystick;
static Uint64 appeared_ms;
static int axes[AXIS_COUNT];

// Held since before `flip_pad_forget`: they don't count until released.
static bool ignored[FLIP_BUTTON_COUNT];

static FlipPress queue[QUEUE_SIZE];
static int queue_start;
static int queue_length;

static void set_button(int button, bool down)
{
    if (button < 0) {
        return;
    }

    if (ignored[button]) {
        ignored[button] = down;
        return;
    }

    if (flip_pad.held[button] == down) {
        return;
    }

    if (down && SDL_GetTicks() - appeared_ms < APPEARING_MS) {
        ignored[button] = true;
        return;
    }

    // Leave a held button for the next frame rather than lose its press.
    if (queue_length == QUEUE_SIZE) {
        return;
    }

    flip_pad.held[button] = down;
    queue[(queue_start + queue_length) % QUEUE_SIZE] = (FlipPress) { (FlipButton)button, down };
    queue_length++;
}

static void set_raw_button(int raw, bool down)
{
    if (raw >= 0 && raw < (int)SDL_arraysize(raw_buttons)) {
        set_button(raw_buttons[raw], down);
    }
}

static void set_hat(int hat)
{
    set_button(FLIP_UP, (hat & SDL_HAT_UP) != 0);
    set_button(FLIP_DOWN, (hat & SDL_HAT_DOWN) != 0);
    set_button(FLIP_LEFT, (hat & SDL_HAT_LEFT) != 0);
    set_button(FLIP_RIGHT, (hat & SDL_HAT_RIGHT) != 0);
}

static void set_trigger(FlipButton button, int value)
{
    if (value > TRIGGER_DOWN) {
        set_button(button, true);
    } else if (value < TRIGGER_UP) {
        set_button(button, false);
    }
}

static void set_axis(int axis, int value)
{
    if (axis < 0 || axis >= AXIS_COUNT) {
        return;
    }

    axes[axis] = value;

    if (axis == AXIS_L2) {
        set_trigger(FLIP_L2, value);
    } else if (axis == AXIS_R2) {
        set_trigger(FLIP_R2, value);
    }
}

FlipStick flip_stick_from_raw(int x, int y)
{
    FlipStick stick = { 0.0f, 0.0f };
    float dx = (float)x / AXIS_MAX;
    float dy = (float)y / AXIS_MAX;
    float length = sqrtf(dx * dx + dy * dy);
    float pushed;

    if (length <= DEAD_ZONE) {
        return stick;
    }

    // Starts from 0 at the edge of the dead zone, so there's no jump there.
    pushed = SDL_min((length - DEAD_ZONE) / (1.0f - DEAD_ZONE), 1.0f);
    stick.x = dx / length * pushed;
    stick.y = dy / length * pushed;
    return stick;
}

// The first pad is the Flip's own. Its name doesn't tell: the driver calls it
// "MIYOO Player1", but with the numbers of an Xbox pad, and SDL goes by those.
static void open_joystick(SDL_JoystickID id)
{
    if (joystick != NULL) {
        return;
    }

    joystick = SDL_OpenJoystick(id);
    appeared_ms = SDL_GetTicks();
    flip_pad_forget();
}

static void close_joystick(void)
{
    SDL_CloseJoystick(joystick);
    joystick = NULL;

    // Sticks and buttons can't be held on a pad that isn't there.
    flip_pad_forget();
    memset(ignored, 0, sizeof(ignored));
    memset(axes, 0, sizeof(axes));
}

void flip_pad_init(void)
{
    // Without this, a pad only counts while our window has the focus, and the
    // Flip's screen has no window manager to give it one.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
}

static void start_joysticks(void)
{
    static bool started;

    if (!started) {
        started = true;
        SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
    }
}

static bool is_ours(SDL_JoystickID id)
{
    return joystick != NULL && SDL_GetJoystickID(joystick) == id;
}

bool flip_pad_event(const SDL_Event* event)
{
    switch (event->type) {
    case SDL_EVENT_JOYSTICK_ADDED:
        open_joystick(event->jdevice.which);
        return true;
    case SDL_EVENT_JOYSTICK_REMOVED:
        if (is_ours(event->jdevice.which)) {
            close_joystick();
        }
        return true;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
        if (is_ours(event->jbutton.which)) {
            set_raw_button(event->jbutton.button, event->jbutton.down);
        }
        return true;
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
        if (is_ours(event->jhat.which)) {
            set_hat(event->jhat.value);
        }
        return true;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
        if (is_ours(event->jaxis.which)) {
            set_axis(event->jaxis.axis, event->jaxis.value);
        }
        return true;
    default:
        // SDL reports the same pad a second time as a standard gamepad.
        return event->type >= SDL_EVENT_JOYSTICK_AXIS_MOTION
            && event->type <= SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED;
    }
}

// Events can get lost, for instance while the Flip sleeps. A button that isn't
// down any more mustn't stay pressed.
static void check_buttons(void)
{
    int index;

    for (index = 0; index < (int)SDL_arraysize(raw_buttons); index++) {
        set_raw_button(index, SDL_GetJoystickButton(joystick, index));
    }

    set_hat(SDL_GetJoystickHat(joystick, 0));

    for (index = 0; index < AXIS_COUNT; index++) {
        set_axis(index, SDL_GetJoystickAxis(joystick, index));
    }
}

void flip_pad_update(void)
{
    start_joysticks();

    if (joystick != NULL && !SDL_JoystickConnected(joystick)) {
        close_joystick();
    }

    if (joystick != NULL) {
        check_buttons();
    }

    flip_pad.left = flip_stick_from_raw(axes[AXIS_LEFT_X], axes[AXIS_LEFT_Y]);
    flip_pad.right = flip_stick_from_raw(axes[AXIS_RIGHT_X], axes[AXIS_RIGHT_Y]);
}

bool flip_pad_next(FlipPress* press)
{
    if (queue_length == 0) {
        return false;
    }

    *press = queue[queue_start];
    queue_start = (queue_start + 1) % QUEUE_SIZE;
    queue_length--;
    return true;
}

void flip_pad_forget(void)
{
    int index;

    queue_length = 0;

    for (index = 0; index < FLIP_BUTTON_COUNT; index++) {
        ignored[index] = ignored[index] || flip_pad.held[index];
        flip_pad.held[index] = false;
    }

    flip_pad.left = (FlipStick) { 0.0f, 0.0f };
    flip_pad.right = (FlipStick) { 0.0f, 0.0f };
}
