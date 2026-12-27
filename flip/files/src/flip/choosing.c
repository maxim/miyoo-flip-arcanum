#include "flip/choosing.h"

#include <stdio.h>

#include "flip/aim.h"
#include "flip/fight.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/items.h"
#include "flip/layer.h"
#include "flip/page.h"
#include "flip/things.h"
#include "game/obj.h"

// It looks like the inventory, without what one wears on the left: things in a
// list, and more about the one in focus below.

#define LINE_Y (FLIP_PAGE_TOP + 2)
#define TOP (LINE_Y + 30)
#define ROW_HEIGHT 28
#define ROWS_SHOWN 8
#define BAND_Y (TOP + ROWS_SHOWN * ROW_HEIGHT + 6)

static FlipItems items;

static const FlipLayer choosing_layer;

static void refresh(void)
{
    flip_items_fill(&items, flip_hero(), true, flip_aim_fits);
    flip_list_follow(&(items.list), items.count, ROWS_SHOWN);
}

static void call_off(void)
{
    // Otherwise the player goes on aiming in the world.
    if (flip_aim_is_for_pack()) {
        flip_aim_call_off();
    }
    flip_layer_close(&choosing_layer);
}

static void choose(void)
{
    int64_t item_obj = flip_items_focused_obj(&items);
    bool only_here = flip_aim_is_for_pack();

    if (item_obj == OBJ_HANDLE_NULL || !flip_items_are_steady(&items) || !flip_aim_at_carried(item_obj)) {
        return;
    }

    flip_layer_close(&choosing_layer);

    // To see what it did. But a fight goes on.
    if (only_here && !flip_in_combat()) {
        flip_inventory_show(item_obj);
    }
}

static void explain(void)
{
    int64_t item_obj = flip_items_focused_obj(&items);

    if (item_obj != OBJ_HANDLE_NULL) {
        flip_item_open_explanation(item_obj);
    }
}

static bool press(FlipButton button)
{
    refresh();
    flip_redraw();

    switch (button) {
    case FLIP_A:
        choose();
        break;
    case FLIP_X:
        explain();
        break;
    case FLIP_B:
    case FLIP_START:
        call_off();
        break;
    default:
        break;
    }

    return true;
}

static void step(int dx, int dy)
{
    (void)dx;
    refresh();
    flip_items_step(&items, dy);
}

static void draw_rows(void)
{
    SDL_Rect area = { FLIP_PAGE_MARGIN, TOP, FLIP_PAGE_WIDTH, ROWS_SHOWN * ROW_HEIGHT };
    int first = items.list.first;
    int index;

    if (items.count == 0) {
        flip_text(area.x + 8, TOP, FLIP_TEXT_READ, flip_color_muted, "You carry nothing that needs it.");
    }

    for (index = first; index < SDL_min(items.count, first + ROWS_SHOWN); index++) {
        SDL_Rect row = { area.x, TOP + (index - first) * ROW_HEIGHT, area.w - 10, ROW_HEIGHT };

        if (index == items.list.selected) {
            flip_focus(&row);
        }
        flip_item_draw_row(&row, &(items.rows[index]), flip_color_text);
    }
    flip_list_scrollbar(&area, &(items.list), items.count, ROWS_SHOWN);
}

static void draw(void)
{
    const FlipItem* item;
    char title[100];
    char cost[60];

    refresh();
    flip_aim_title(title, sizeof(title), cost, sizeof(cost));
    flip_page_begin(title, cost);
    flip_text(FLIP_PAGE_MARGIN, LINE_Y, FLIP_TEXT_READ, flip_color_gold, "What should it be for?");
    draw_rows();

    item = flip_items_focused(&items);
    if (item != NULL) {
        flip_item_draw_band(BAND_Y, item->obj, item->name, flip_item_kind_name(item->kind));
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_A, item != NULL ? "Choose" : "" },
        { FLIP_X, item != NULL ? "Explain" : "" },
        { FLIP_B, flip_aim_is_for_pack() ? "Cancel" : "Back" },
        { 0, NULL },
    });
}

static void guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, "Choose it", NULL);
    flip_guide_button(FLIP_X, "Explain it", NULL);
    flip_guide_button(FLIP_B, flip_aim_is_for_pack() ? "Call it off" : "Aim in the world instead", NULL);
}

static void describe(char* text, size_t size)
{
    const FlipItem* item;

    refresh();
    item = flip_items_focused(&items);
    snprintf(text, size, "row=%d of=%d worn=%d focus=%s",
        items.list.selected,
        items.count,
        item != NULL && item->state.worn,
        item != NULL ? item->name : "nothing");
}

static const FlipLayer choosing_layer = {
    .name = "choosing",
    .still = FLIP_STILL_IN_FIGHT,
    .stick_steps = true,
    .press = press,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};

void flip_choosing_open(void)
{
    if (!flip_layer_is_open(&choosing_layer)) {
        items = (FlipItems) { 0 };
        flip_layer_open(&choosing_layer);
    }
}
