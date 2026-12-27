#include "flip/layer.h"

#include <math.h>

#include <tig/tig.h>

#include "flip/guide.h"
#include "flip/notice.h"
#include "flip/pointer.h"
#include "flip/view.h"

#define MAX_OPEN 8

// How long a button has to be down to count as held.
#define HOLD_SECONDS 0.24f

// Two presses within this time are one double press.
#define DOUBLE_SECONDS 0.4f

#define REPEAT_DELAY_SECONDS 0.32f
#define REPEAT_SECONDS 0.09f

// How far the stick has to be pushed to count as a step, and how far it has to
// come back before that's over.
#define STICK_STEP 0.55f
#define STICK_STEP_OVER 0.35f

// On a diagonal, the stick keeps stepping the way it did, unless the other way
// is this much stronger.
#define STICK_TURN 1.4f

typedef struct OpenLayer {
    const FlipLayer* layer;

    // What it was opened on.
    const FlipLayer* ground;
} OpenLayer;

typedef struct ButtonState {
    // The layer that took the press. It alone hears about the rest.
    const FlipLayer* owner;
    float seconds;
    bool is_hold;
} ButtonState;

static OpenLayer open_layers[MAX_OPEN];
static int open_count;

// The one that was told it's on top.
static const FlipLayer* current;

static ButtonState buttons[FLIP_BUTTON_COUNT];

// The step that repeats, if any.
static int step_x;
static int step_y;
static float step_wait;
static bool step_from_stick;
static bool step_is_repeat;

// The stick was already pushed when this layer came up, perhaps for walking.
// It counts again once it's been let go.
static bool stick_waits;

// How long Select has been held for the guide, or less than 0 if it isn't.
static float guide_seconds = -1.0f;

// Which layer got A last, and how long ago.
static const FlipLayer* a_went_to;
static float since_a;

static bool needs_redraw = true;

void flip_redraw(void)
{
    needs_redraw = true;
}

bool flip_layer_take_redraw(void)
{
    bool redraw = needs_redraw;

    needs_redraw = false;
    return redraw;
}

// ----- Which layer is on top -----

const FlipLayer* flip_layer_ground(void)
{
    int index = 0;

    while (flip_grounds[index + 1] != NULL && !flip_grounds[index]->active()) {
        index++;
    }

    return flip_grounds[index];
}

const FlipLayer* flip_layer_scene(void)
{
    int index = 0;

    while (flip_grounds[index + 1] != NULL
        && (flip_grounds[index]->view == FLIP_VIEW_SAME || !flip_grounds[index]->active())) {
        index++;
    }

    return flip_grounds[index];
}

const FlipLayer* flip_layer_top(void)
{
    const FlipLayer* ground = flip_layer_ground();
    int index;

    for (index = open_count - 1; index >= 0; index--) {
        if (open_layers[index].ground == ground) {
            return open_layers[index].layer;
        }
    }

    return ground;
}

FlipStill flip_layer_still(void)
{
    const FlipLayer* ground = flip_layer_ground();
    FlipStill still = ground->still;
    int index;

    for (index = 0; index < open_count; index++) {
        if (open_layers[index].ground == ground) {
            still = SDL_max(still, open_layers[index].layer->still);
        }
    }

    return still;
}

static void let_go_of_buttons(void)
{
    int index;

    for (index = 0; index < FLIP_BUTTON_COUNT; index++) {
        buttons[index].owner = NULL;
    }

    step_x = 0;
    step_y = 0;
    step_from_stick = false;
    stick_waits = true;
    guide_seconds = -1.0f;
}

// Tells the layers when another one is on top.
static void follow_top(void)
{
    const FlipLayer* top = flip_layer_top();
    const FlipLayer* previous = current;

    if (top == previous) {
        return;
    }

    current = top;
    let_go_of_buttons();
    flip_redraw();

    if (previous != NULL && previous->leave != NULL) {
        previous->leave();
    }

    if (top->pointer) {
        flip_pointer_show();
    } else {
        flip_pointer_hide();
    }

    if (top->enter != NULL) {
        top->enter();
    }
}

bool flip_layer_is_open(const FlipLayer* layer)
{
    int index;

    for (index = 0; index < open_count; index++) {
        if (open_layers[index].layer == layer) {
            return true;
        }
    }

    return false;
}

void flip_layer_open(const FlipLayer* layer)
{
    if (flip_layer_is_open(layer)) {
        return;
    }

    if (open_count == MAX_OPEN) {
        tig_debug_printf("Flip: too many layers to open %s\n", layer->name);
        return;
    }

    // It would cover the panel's head. What comes from now on has to do with
    // the panel, and is worth it.
    flip_notice_clear();

    open_layers[open_count].layer = layer;
    open_layers[open_count].ground = flip_layer_ground();
    open_count++;
    follow_top();
}

static void close_at(int index)
{
    const FlipLayer* layer = open_layers[index].layer;

    open_count--;
    for (; index < open_count; index++) {
        open_layers[index] = open_layers[index + 1];
    }

    flip_redraw();
    follow_top();

    if (layer->closed != NULL) {
        layer->closed();
    }
}

void flip_layer_close(const FlipLayer* layer)
{
    int index;

    for (index = 0; index < open_count; index++) {
        if (open_layers[index].layer == layer) {
            close_at(index);
            return;
        }
    }
}

void flip_layer_close_all(void)
{
    while (open_count > 0) {
        close_at(open_count - 1);
    }
}

// A panel makes no sense without what it was opened on.
static bool is_orphan(const OpenLayer* open)
{
    const FlipLayer* now = flip_layer_ground();

    return open->ground != now && (now->takes_over || !open->ground->active());
}

static void close_orphans(void)
{
    int index = open_count - 1;

    while (index >= 0) {
        if (is_orphan(&(open_layers[index]))) {
            close_at(index);

            // Closing one may have closed others.
            index = open_count;
        }
        index--;
    }
}

// ----- Buttons -----

static bool is_direction(FlipButton button, int* dx, int* dy)
{
    *dx = (button == FLIP_RIGHT) - (button == FLIP_LEFT);
    *dy = (button == FLIP_DOWN) - (button == FLIP_UP);
    return *dx != 0 || *dy != 0;
}

static void start_steps(int dx, int dy, bool from_stick)
{
    step_x = dx;
    step_y = dy;
    step_from_stick = from_stick;
    step_wait = REPEAT_DELAY_SECONDS;
    current->step(dx, dy);
}

static void stop_steps(void)
{
    step_x = 0;
    step_y = 0;
    step_from_stick = false;
}

bool flip_step_is_repeat(void)
{
    return step_is_repeat;
}

void flip_button_used(FlipButton button)
{
    buttons[button].owner = NULL;
    if (button == FLIP_SELECT) {
        guide_seconds = -1.0f;
    }
}

bool flip_usual_press(FlipButton button)
{
    switch (button) {
    case FLIP_A:
        flip_pointer_press(TIG_MOUSE_BUTTON_LEFT, button);
        return true;
    case FLIP_B:
        flip_pointer_press(TIG_MOUSE_BUTTON_RIGHT, button);
        return true;
    case FLIP_START:
        flip_key(SDL_SCANCODE_ESCAPE);
        return true;
    default:
        return false;
    }
}

bool flip_layer_is_double_a(void)
{
    return a_went_to != NULL && a_went_to != current && since_a < DOUBLE_SECONDS;
}

static void button_down(FlipButton button)
{
    const FlipLayer* layer = current;
    int dx;
    int dy;

    if (layer->step != NULL && is_direction(button, &dx, &dy)) {
        start_steps(dx, dy, false);
        return;
    }

    if (button == FLIP_SELECT) {
        guide_seconds = 0.0f;
    }

    // Set before the press, because that may open another layer.
    buttons[button].owner = layer;
    buttons[button].seconds = 0.0f;
    buttons[button].is_hold = false;

    if (layer->press != NULL && layer->press(button)) {
        return;
    }

    if (buttons[button].owner == layer) {
        buttons[button].owner = NULL;
    }

    if (layer->pointer && layer == current) {
        flip_usual_press(button);
    }
}

static void button_up(FlipButton button)
{
    ButtonState state = buttons[button];
    int dx;
    int dy;

    flip_button_used(button);
    flip_pointer_release(button);

    if (is_direction(button, &dx, &dy) && !step_from_stick && dx == step_x && dy == step_y) {
        stop_steps();
    }

    if (state.owner == NULL) {
        return;
    }

    if (state.is_hold) {
        if (state.owner->release != NULL) {
            state.owner->release(button);
        }
    } else if (state.owner->tap != NULL) {
        state.owner->tap(button);
    }
}

void flip_layer_press(FlipPress press)
{
    const FlipLayer* layer;

    close_orphans();
    follow_top();
    layer = current;

    if (press.down) {
        button_down(press.button);
        if (press.button == FLIP_A) {
            a_went_to = layer;
            since_a = 0.0f;
        }
    } else {
        button_up(press.button);
    }

    close_orphans();
    follow_top();
}

// The pad can let go of everything at once, for instance when it disappears.
// That isn't a tap, but a hold has to end, and so do steps and clicks.
static void drop_lost_buttons(void)
{
    static const FlipButton directions[] = { FLIP_UP, FLIP_DOWN, FLIP_LEFT, FLIP_RIGHT };
    bool any_direction = false;
    int index;

    for (index = 0; index < 4; index++) {
        any_direction = any_direction || flip_pad.held[directions[index]];
    }
    if (!any_direction && !step_from_stick) {
        stop_steps();
    }

    for (index = 0; index < FLIP_BUTTON_COUNT; index++) {
        ButtonState state = buttons[index];

        if (flip_pad.held[index]) {
            continue;
        }

        flip_button_used((FlipButton)index);
        flip_pointer_release((FlipButton)index);
        if (state.owner != NULL && state.is_hold && state.owner->release != NULL) {
            state.owner->release((FlipButton)index);
        }
    }
}

// ----- Time -----

// Comes before the presses, so that none counts the time before it. In slow frames
// a tap would become a hold otherwise.
void flip_layer_pass_time(float seconds)
{
    int index;

    for (index = 0; index < FLIP_BUTTON_COUNT; index++) {
        buttons[index].seconds += seconds;
    }

    if (guide_seconds >= 0.0f) {
        guide_seconds += seconds;
    }

    step_wait -= seconds;
    since_a += seconds;
}

static void tick_holds(void)
{
    int index;

    for (index = 0; index < FLIP_BUTTON_COUNT; index++) {
        ButtonState* state = &(buttons[index]);

        if (state->owner == NULL || state->is_hold) {
            continue;
        }

        if (state->seconds >= HOLD_SECONDS && state->owner->hold != NULL) {
            state->is_hold = true;
            state->owner->hold((FlipButton)index);
        }
    }
}

// Holding Select shows the guide, whatever the layer does with the button.
static void tick_guide(void)
{
    if (guide_seconds >= HOLD_SECONDS && current->guide != NULL) {
        flip_button_used(FLIP_SELECT);
        flip_guide_open();
    }
}

static void tick_repeat(void)
{
    if (step_x == 0 && step_y == 0) {
        return;
    }

    if (step_wait <= 0.0f) {
        step_wait = REPEAT_SECONDS;
        step_is_repeat = true;
        current->step(step_x, step_y);
        step_is_repeat = false;
    }
}

// Which way the left stick steps: along whichever way it's pushed most.
static void stick_direction(int* dx, int* dy)
{
    FlipStick stick = flip_pad.left;
    float across = fabsf(stick.x);
    float along = fabsf(stick.y);

    if (step_from_stick && step_x != 0) {
        across *= STICK_TURN;
    } else if (step_from_stick && step_y != 0) {
        along *= STICK_TURN;
    }

    *dx = 0;
    *dy = 0;
    if (across > along) {
        *dx = stick.x > 0.0f ? 1 : -1;
    } else {
        *dy = stick.y > 0.0f ? 1 : -1;
    }
}

static void tick_stick_steps(void)
{
    float push = SDL_max(fabsf(flip_pad.left.x), fabsf(flip_pad.left.y));
    int dx;
    int dy;

    if (!current->stick_steps || current->step == NULL) {
        return;
    }

    if (push < STICK_STEP_OVER) {
        if (step_from_stick) {
            stop_steps();
        }
        stick_waits = false;
        return;
    }

    if (push < STICK_STEP || stick_waits) {
        return;
    }

    stick_direction(&dx, &dy);
    if (dx != step_x || dy != step_y) {
        start_steps(dx, dy, true);
    }
}

static void tick_pointer(float seconds)
{
    if (current->pointer) {
        flip_pointer_push(flip_pad.right, flip_pad.held[FLIP_R1], seconds);
    }
}

void flip_layer_tick(float seconds)
{
    close_orphans();
    follow_top();

    drop_lost_buttons();
    tick_guide();
    tick_holds();
    tick_repeat();
    tick_stick_steps();
    tick_pointer(seconds);

    if (current->tick != NULL) {
        current->tick(seconds);
    }

    close_orphans();
    follow_top();
}

// ----- Drawing -----

static void draw_with_panels(const FlipLayer* ground)
{
    int index;

    if (ground->draw != NULL) {
        ground->draw();
    }

    for (index = 0; index < open_count; index++) {
        if (open_layers[index].ground == ground && open_layers[index].layer->draw != NULL) {
            open_layers[index].layer->draw();
        }
    }
}

void flip_layer_draw(void)
{
    const FlipLayer* ground = flip_layer_ground();
    const FlipLayer* scene = flip_layer_scene();

    // A question comes on top of what it was asked about.
    if (scene != ground) {
        draw_with_panels(scene);
    }

    draw_with_panels(ground);
}
