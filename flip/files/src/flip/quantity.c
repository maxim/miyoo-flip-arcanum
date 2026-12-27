#include <stdio.h>

#include "flip/describe.h"
#include "flip/flip.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/items.h"
#include "flip/page.h"
#include "flip/view.h"
#include "game/item.h"
#include "game/player.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"

// How many, when money or ammunition changes hands.

#define PANEL_WIDTH 420
#define PANEL_HEIGHT 230

// After this many steps without letting go, they get bigger.
#define STEPS_UNTIL_FASTER 12
#define STEP_GAP_MS 160

static int quantity;

// Nothing has been chosen yet.
static bool is_new;

void flip_quantity_asked(void)
{
    is_new = true;
}

static bool is_active(void)
{
    return intgame_mode_get() == INTGAME_MODE_QUANTITY;
}

// What each one costs, or 0.
static int cost(void)
{
    return SDL_max(inven_ui_pending_cost_get(), 0);
}

static bool hero_pays(void)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;

    item_parent(inven_ui_pending_item_obj_get(), &owner_obj);
    return cost() > 0 && owner_obj != player_get_local_pc_obj();
}

// As many as there are, as can be paid for, and as can be carried.
static int most(void)
{
    return inven_ui_pending_most();
}

// Nobody waits for the answer. A shop gets new goods, for instance.
static void tick(float seconds)
{
    static char gone[] = "It isn't there any more.";

    (void)seconds;
    if (!inven_ui_pending_is_there()) {
        intgame_quantity_answer(0);
        flip_message_str(gone);
        return;
    }

    if (quantity > most()) {
        quantity = most();
        flip_redraw();
    }
}

static void enter(void)
{
    // Back from the guide, it's still what was chosen.
    if (!is_new) {
        return;
    }

    is_new = false;
    quantity = hero_pays() ? SDL_min(1, most()) : most();
}

static bool press(FlipButton button)
{
    if (button == FLIP_A) {
        intgame_quantity_answer(quantity);
    } else if (button == FLIP_B) {
        intgame_quantity_answer(0);
    } else if (button == FLIP_Y) {
        quantity = quantity == most() ? SDL_min(1, most()) : most();
    }

    flip_redraw();
    return true;
}

// Left and right by one, up and down by ten, and more after a while.
static void step(int dx, int dy)
{
    static Uint64 last;
    static int steps;
    Uint64 now = SDL_GetTicks();
    int by = dx != 0 ? dx : -10 * dy;

    // On a slow frame, a held button takes longer from step to step.
    steps = flip_step_is_repeat() || now - last < STEP_GAP_MS ? steps + 1 : 0;
    last = now;
    if (steps > STEPS_UNTIL_FASTER) {
        by *= 10;
    }

    quantity = SDL_clamp(quantity + by, 0, most());
    flip_redraw();
}

static void draw_centered(int y, int size, SDL_Color color, const char* text)
{
    flip_text((FLIP_SCREEN_WIDTH - flip_text_width(size, text)) / 2, y, size, color, text);
}

static void draw(void)
{
    SDL_Rect panel = {
        (FLIP_SCREEN_WIDTH - PANEL_WIDTH) / 2,
        (FLIP_SCREEN_HEIGHT - PANEL_HEIGHT) / 2 - 10,
        PANEL_WIDTH,
        PANEL_HEIGHT,
    };
    SDL_Rect number = { panel.x + 110, panel.y + 62, panel.w - 220, 44 };
    SDL_Rect bar = { panel.x + 40, panel.y + 120, panel.w - 80, 10 };
    char text[120];

    flip_dim();
    flip_panel(&panel);

    flip_describe_name(inven_ui_pending_item_obj_get(), text, sizeof(text));
    draw_centered(panel.y + 18, FLIP_TEXT_TITLE, flip_color_gold, text);

    flip_focus(&number);
    snprintf(text, sizeof(text), "\x8B  %d  \x9B", quantity);
    draw_centered(number.y + 7, FLIP_TEXT_TITLE, flip_color_text, text);
    flip_bar(&bar, most() > 0 ? (float)quantity / (float)most() : 0.0f, flip_color_gold);

    snprintf(text, sizeof(text), "of %d", intgame_quantity_max());
    draw_centered(panel.y + 140, FLIP_TEXT_READ, flip_color_muted, text);
    if (cost() > 0) {
        if (hero_pays()) {
            snprintf(text, sizeof(text), "%d of your %d gold for all of them", quantity * cost(), item_gold_get(player_get_local_pc_obj()));
        } else {
            snprintf(text, sizeof(text), "%d gold for all of them", quantity * cost());
        }
        draw_centered(panel.y + 168, FLIP_TEXT_READ, flip_color_text, text);
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_LEFT, "By 1" },
        { FLIP_UP, "By 10" },
        { FLIP_Y, "Most" },
        { FLIP_A, "OK" },
        { FLIP_B, "Cancel" },
        { 0, NULL },
    });
}

static void guide(void)
{
    flip_guide_dpad("By 1, or by 10");
    flip_guide_button(FLIP_Y, "The most, or one", NULL);
    flip_guide_button(FLIP_A, "OK", NULL);
    flip_guide_button(FLIP_B, "Cancel", NULL);
}

static void describe(char* text, size_t size)
{
    SDL_snprintf(text, size, "quantity=%d most=%d cost=%d", quantity, most(), cost());
}

const FlipLayer flip_quantity_layer = {
    .name = "quantity",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_active,
    .view = FLIP_VIEW_SAME,
    .stick_steps = true,
    .enter = enter,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
