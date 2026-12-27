#include <stdio.h>

#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/page.h"
#include "flip/view.h"
#include "game/fate.h"
#include "game/obj.h"
#include "game/stat.h"
#include "ui/fate_ui.h"

// Spending fate points: each makes one thing go right, once.

#define PANEL_WIDTH 470
#define PADDING 18
#define ROW_HEIGHT 29

static FlipList list;

static int points(void)
{
    return stat_level_get(fate_ui_obj_get(), STAT_FATE_POINTS);
}

static bool is_on(int fate)
{
    return fate_is_activated(fate_ui_obj_get(), fate);
}

static void heal(int agreed)
{
    if (agreed) {
        fate_ui_choose(FATE_FULL_HEAL, true);
    }
    flip_redraw();
}

// All the others wait for their moment, and can be taken back until then.
static void ask_to_heal(void)
{
    flip_choice_begin("Heal now? The point is gone then.");
    flip_choice_add(true, "Heal for one fate point");
    flip_choice_add(false, "Keep the point");
    flip_choice_open(heal);
}

static void choose(void)
{
    if (list.selected != FATE_FULL_HEAL) {
        fate_ui_choose(list.selected, !is_on(list.selected));
    } else if (points() > 0) {
        ask_to_heal();
    }
}

static const char* hint(void)
{
    if (is_on(list.selected)) {
        return "Take the point back";
    }
    if (points() == 0) {
        return "";
    }

    return list.selected == FATE_FULL_HEAL ? "Heal now..." : "Spend a point";
}

static bool press(FlipButton button)
{
    if (button == FLIP_A) {
        choose();
    } else if (button == FLIP_B || button == FLIP_START) {
        fate_ui_close();
    }
    flip_redraw();

    return true;
}

static void step(int dx, int dy)
{
    if (dx == 0) {
        flip_list_step(&list, FATE_COUNT, dy);
    }
}

static void draw(void)
{
    SDL_Rect panel = { (FLIP_SCREEN_WIDTH - PANEL_WIDTH) / 2, 0, PANEL_WIDTH, 2 * PADDING + 34 + FATE_COUNT * ROW_HEIGHT };
    char text[40];
    int fate;
    int y;

    panel.y = (FLIP_PAGE_BOTTOM - panel.h) / 2;
    flip_panel(&panel);

    y = panel.y + PADDING - 2;
    flip_text(panel.x + PADDING, y, FLIP_TEXT_TITLE, flip_color_gold, "Fate");
    snprintf(text, sizeof(text), points() == 1 ? "%d point left" : "%d points left", points());
    flip_text(panel.x + panel.w - PADDING - flip_text_width(FLIP_TEXT_READ, text),
        y + 3,
        FLIP_TEXT_READ,
        points() > 0 ? flip_color_text : flip_color_poor,
        text);
    y += 34;

    for (fate = 0; fate < FATE_COUNT; fate++) {
        SDL_Rect row = { panel.x + 10, y, panel.w - 20, ROW_HEIGHT };

        if (fate == list.selected) {
            flip_focus(&row);
        }
        flip_text_fitted(row.x + 10,
            row.y + 2,
            row.w - 80,
            FLIP_TEXT_READ,
            points() > 0 || is_on(fate) ? flip_color_text : flip_color_muted,
            fate_ui_name(fate));
        if (is_on(fate)) {
            flip_text(row.x + row.w - 10 - flip_text_width(FLIP_TEXT_READ, "ready"), row.y + 2, FLIP_TEXT_READ, flip_color_good, "ready");
        }
        y += ROW_HEIGHT;
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_A, hint() },
        { FLIP_B, "Close" },
        { 0, NULL },
    });
}

static void guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, "Spend a point, or take it back", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    SDL_snprintf(text, size, "points=%d on=%d focus=%s", points(), is_on(list.selected), fate_ui_name(list.selected));
}

const FlipLayer flip_fate_layer = {
    .name = "fate",
    .still = FLIP_STILL_IN_FIGHT,
    .active = fate_ui_is_open,
    .view = FLIP_VIEW_WORLD,
    .stick_steps = true,
    .press = press,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
