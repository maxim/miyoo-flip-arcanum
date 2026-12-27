#include "flip/sampler.h"

#include "flip/guide.h"
#include "flip/paint.h"
#include "flip/view.h"

#define ROWS 5
#define ROW_HEIGHT 36
#define LEFT 40
#define TOP 24
#define WIDTH 560
#define HEIGHT 392
#define PADDING 18

// Inventory art of a few things from the first map.
static const int item_art[ROWS] = { 0, 1, 2, 3, 4 };

static const char* const row_names[ROWS] = {
    "Flintlock Pistol",
    "Healing Salve",
    "Tarant Chronicle: \x93" "Zeppelin Falls!\x94",
    "Na\xEFve caf\xE9 \x97 \xC4\xD6\xDC\xDF \x80",
    "Something whose name is much too long to ever fit into one row of a list",
};

static int row;
static int holds;
static int steps;

static void enter(void)
{
    row = 0;
    holds = 0;
    steps = 0;
}

static bool press(FlipButton button)
{
    if (button == FLIP_B) {
        flip_layer_close(&flip_sampler_layer);
    }

    return true;
}

static void hold(FlipButton button)
{
    (void)button;

    holds++;
    flip_redraw();
}

static void step(int dx, int dy)
{
    (void)dx;

    row = (row + dy + ROWS) % ROWS;
    steps++;
    flip_redraw();
}

static void draw_row(int index, int y)
{
    SDL_Rect whole = { LEFT + PADDING - 6, y, WIDTH - 2 * PADDING + 12, ROW_HEIGHT };
    SDL_Rect icon = { LEFT + PADDING, y + 2, ROW_HEIGHT - 4, ROW_HEIGHT - 4 };
    tig_art_id_t art_id;

    if (index == row) {
        flip_focus(&whole);
    }

    tig_art_interface_id_create(item_art[index] + 100, 0, 0, 0, &art_id);
    if (index == ROWS - 1) {
        flip_picture_dimmed(&icon, art_id);
    } else {
        flip_picture(&icon, art_id);
    }

    flip_text_fitted(icon.x + icon.w + 10,
        y + (ROW_HEIGHT - flip_text_line_height(FLIP_TEXT_READ)) / 2,
        360,
        FLIP_TEXT_READ,
        index == ROWS - 1 ? flip_color_muted : flip_color_text,
        row_names[index]);
}

static void draw_buttons(int y)
{
    int x = LEFT + PADDING;
    int button;

    for (button = 0; button < FLIP_BUTTON_COUNT; button++) {
        x = flip_button(x, y, FLIP_TEXT_LABEL, (FlipButton)button) + 6;
    }
}

static void draw(void)
{
    static const SDL_Rect panel = { LEFT, TOP, WIDTH, HEIGHT };
    SDL_Rect health = { LEFT + PADDING, 0, 160, 10 };
    int x = LEFT + PADDING;
    int y = TOP + PADDING - 6;
    int index;

    flip_dim();
    flip_panel(&panel);

    flip_text(x, y, FLIP_TEXT_TITLE, flip_color_gold, "The Sampler \x96 24 px");
    y += flip_text_line_height(FLIP_TEXT_TITLE) + 2;

    y += flip_text_block(x, y, WIDTH - 2 * PADDING, FLIP_TEXT_READ, flip_color_text,
             "At 20 px, this is what anything you read looks like. It\x92s wrapped to the panel\x92s width.")
        + 2;
    flip_text(x, y, FLIP_TEXT_LABEL, flip_color_muted, "At 16 px: labels, 0123456789, 12/34 AP");
    y += flip_text_line_height(FLIP_TEXT_LABEL) + 6;

    for (index = 0; index < ROWS; index++) {
        draw_row(index, y);
        y += ROW_HEIGHT;
    }

    y += 8;
    health.y = y;
    flip_bar(&health, 0.7f, flip_color_good);
    health.x += 180;
    flip_bar(&health, 0.4f, flip_color_fair);
    health.x += 180;
    flip_bar(&health, 0.1f, flip_color_poor);

    y += 18;
    draw_buttons(y);

    // Below the panel, over the world.
    x = flip_hint(LEFT, TOP + HEIGHT + 14, FLIP_TEXT_READ, FLIP_A, "Take") + 20;
    x = flip_hint(x, TOP + HEIGHT + 14, FLIP_TEXT_READ, FLIP_L1, "Next tab") + 20;
    flip_hint(x, TOP + HEIGHT + 14, FLIP_TEXT_READ, FLIP_B, "Close");
}

static void guide(void)
{
    flip_guide_dpad("Move the focus");
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    SDL_snprintf(text, size, "row=%d steps=%d holds=%d", row, steps, holds);
}

const FlipLayer flip_sampler_layer = {
    .name = "sampler",
    .stick_steps = true,
    .enter = enter,
    .press = press,
    .hold = hold,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
