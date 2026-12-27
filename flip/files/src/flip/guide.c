#include "flip/guide.h"

#include "flip/layer.h"
#include "flip/paint.h"
#include "flip/view.h"

#define MAX_LINES 17

#define FRAME_X 12
#define FRAME_WIDTH (FLIP_SCREEN_WIDTH - 2 * FRAME_X)
#define PADDING 20
#define HEAD_HEIGHT 34
#define LINE_HEIGHT 26

// What stays free above and below the longest one together.
#define ROOM_AROUND 14

#define TAP_X (FRAME_X + 176)
#define HOLD_X (FRAME_X + 424)

typedef struct GuideLine {
    FlipButton buttons[2];
    int button_count;

    // For what isn't a button.
    const char* name;

    char tap[48];
    char hold[32];
} GuideLine;

static GuideLine lines[MAX_LINES];
static int line_count;
static bool any_hold;

// The layer it's about.
static const char* about = "";

// ----- What layers say -----

static GuideLine* add_line(const char* tap, const char* hold)
{
    GuideLine* line;

    if (line_count == MAX_LINES) {
        return NULL;
    }

    line = &(lines[line_count++]);
    *line = (GuideLine) { 0 };
    SDL_strlcpy(line->tap, tap != NULL ? tap : "", sizeof(line->tap));
    SDL_strlcpy(line->hold, hold != NULL ? hold : "", sizeof(line->hold));
    any_hold = any_hold || hold != NULL;
    return line;
}

void flip_guide_button(FlipButton button, const char* tap, const char* hold)
{
    GuideLine* line = add_line(tap, hold);

    if (line != NULL) {
        line->buttons[0] = button;
        line->button_count = 1;
    }
}

void flip_guide_pair(FlipButton first, FlipButton second, const char* tap, const char* hold)
{
    GuideLine* line = add_line(tap, hold);

    if (line != NULL) {
        line->buttons[0] = first;
        line->buttons[1] = second;
        line->button_count = 2;
    }
}

void flip_guide_with_select(FlipButton button, const char* does)
{
    flip_guide_pair(FLIP_SELECT, button, does, NULL);
}

static void add_named(const char* name, const char* does)
{
    GuideLine* line = add_line(does, NULL);

    if (line != NULL) {
        line->name = name;
    }
}

void flip_guide_dpad(const char* does)
{
    add_named("D-pad", does);
}

void flip_guide_left_stick(const char* does)
{
    add_named("Left stick", does);
}

void flip_guide_right_stick(const char* does)
{
    add_named("Right stick", does);
}

// ----- The panel -----

static bool press(FlipButton button);
static void draw(void);
static void describe(char* text, size_t size);

static const FlipLayer guide_layer = {
    .name = "guide",
    .still = FLIP_STILL_IN_FIGHT,
    .press = press,
    .draw = draw,
    .describe = describe,
};

void flip_guide_open(void)
{
    const FlipLayer* layer = flip_layer_top();

    if (layer->guide == NULL) {
        return;
    }

    line_count = 0;
    any_hold = false;
    about = layer->name;
    layer->guide();
    flip_layer_open(&guide_layer);
}

static bool press(FlipButton button)
{
    (void)button;

    flip_layer_close(&guide_layer);
    return true;
}

static void draw_line(const GuideLine* line, int y)
{
    int x = FRAME_X + PADDING;
    int tap_end = line->hold[0] != '\0' ? HOLD_X : FRAME_X + FRAME_WIDTH - PADDING;
    int index;

    for (index = 0; index < line->button_count; index++) {
        x = flip_button(x, y, FLIP_TEXT_LABEL, line->buttons[index]) + 6;
    }

    if (line->name != NULL) {
        flip_text(x, y + 2, FLIP_TEXT_LABEL, flip_color_gold, line->name);
    }

    flip_text_fitted(TAP_X, y - 2, tap_end - TAP_X - 8, FLIP_TEXT_READ, flip_color_text, line->tap);
    flip_text_fitted(HOLD_X, y - 2, FRAME_X + FRAME_WIDTH - PADDING - HOLD_X,
        FLIP_TEXT_READ, flip_color_text, line->hold);
}

static void draw(void)
{
    int head = any_hold ? HEAD_HEIGHT : 8;
    int room = FLIP_SCREEN_HEIGHT - ROOM_AROUND - head - PADDING;
    int line_height = SDL_min(LINE_HEIGHT, room / SDL_max(line_count, 1));
    SDL_Rect frame = { FRAME_X, 0, FRAME_WIDTH, head + line_count * line_height + PADDING };
    int y;
    int index;

    frame.y = (FLIP_SCREEN_HEIGHT - frame.h) / 2;
    y = frame.y + 10;

    flip_dim();
    flip_panel(&frame);

    if (any_hold) {
        flip_text(TAP_X, y, FLIP_TEXT_LABEL, flip_color_gold, "Tap");
        flip_text(HOLD_X, y, FLIP_TEXT_LABEL, flip_color_gold, "Hold");
        flip_rule(FRAME_X + PADDING, y + 23, FRAME_WIDTH - 2 * PADDING);
    }
    y = frame.y + head + 4;

    for (index = 0; index < line_count; index++) {
        draw_line(&(lines[index]), y);
        y += line_height;
    }
}

static void describe(char* text, size_t size)
{
    int index;

    SDL_snprintf(text, size, "about=%s lines=%d ", about, line_count);
    for (index = 0; index < line_count; index++) {
        SDL_strlcat(text, lines[index].tap, size);
        SDL_strlcat(text, "|", size);
    }
}
