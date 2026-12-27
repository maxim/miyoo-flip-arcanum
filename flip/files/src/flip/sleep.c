#include <stdio.h>

#include "flip/fight.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/log.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/party.h"
#include "flip/view.h"
#include "game/critter.h"
#include "game/object.h"
#include "game/player.h"
#include "game/timeevent.h"
#include "ui/sleep_ui.h"

// How long to sleep, or to wait where sleeping isn't allowed. The panel shows
// how everyone is, because that's usually the reason to sleep.

#define PANEL_WIDTH 420
#define PADDING 18
#define ROW_HEIGHT 32

static FlipList list;

static int health_of(int64_t obj)
{
    return 100 * object_hp_current(obj) / SDL_max(object_hp_max(obj), 1);
}

// The one who's worst off.
static int lowest_health(void)
{
    int64_t members[FLIP_PARTY_MAX];
    int count = flip_party(members);
    int lowest = 100;
    int index;

    for (index = 0; index < count; index++) {
        lowest = SDL_min(lowest, health_of(members[index]));
    }

    return lowest;
}

// Whether they've slept or waited, so that something can be said about it.
static bool has_slept;

// Whether the page was closed since, and not only covered by the guide.
static bool is_fresh = true;

static void enter(void)
{
    if (!is_fresh) {
        list.selected = SDL_min(list.selected, sleep_ui_option_count() - 1);
        return;
    }

    is_fresh = false;
    list = (FlipList) { 0 };
    has_slept = false;

    // "Until healed" is the last one, and what one usually wants.
    if (!sleep_ui_is_waiting() && lowest_health() < 100) {
        list.selected = sleep_ui_option_count() - 1;
    }
}

// The engine only asks when the page opens. A fight can begin after that.
static bool close_for_fight(void)
{
    if (!flip_in_combat()) {
        return false;
    }

    sleep_ui_close();
    flip_notice_add_important(flip_color_poor,
        has_slept ? "A fight wakes you up." : "You can't rest during a fight.");
    return true;
}

// ----- Buttons -----

static bool press(FlipButton button)
{
    if (close_for_fight() || sleep_ui_is_asleep()) {
        return true;
    }

    if (button == FLIP_A) {
        sleep_ui_option_choose(list.selected);
    } else if (button == FLIP_B || button == FLIP_START) {
        sleep_ui_close();
    }
    flip_redraw();

    return true;
}

static void step(int dx, int dy)
{
    if (dx == 0 && !sleep_ui_is_asleep()) {
        flip_list_step(&list, sleep_ui_option_count(), dy);
    }
}

// The hours pass, and everyone gets better.
static void tick(float seconds)
{
    static int hour;

    (void)seconds;
    has_slept = has_slept || sleep_ui_is_asleep();
    if (close_for_fight()) {
        return;
    }

    if (sleep_ui_is_asleep() && datetime_current_hour() != hour) {
        hour = datetime_current_hour();
        flip_redraw();
    }
}

// ----- Drawing -----

static void write_time(char* text, size_t size)
{
    DateTime now = timeevent_current_datetime();

    flip_time_text(&now, text, size);
}

static void write_health(char* text, size_t size)
{
    int64_t hero_obj = player_get_local_pc_obj();
    int lowest = lowest_health();

    size_t length;

    snprintf(text,
        size,
        "Health %d of %d, fatigue %d of %d",
        object_hp_current(hero_obj),
        object_hp_max(hero_obj),
        critter_fatigue_current(hero_obj),
        critter_fatigue_max(hero_obj));
    if (lowest < health_of(hero_obj)) {
        length = SDL_strlen(text);
        snprintf(text + length, size - length, ". The weakest of you has %d%% of their health.", lowest);
    }
}

// What came of it: how late it is, and how everyone is now.
static void leave(void)
{
    char time[40];
    char health[120];
    char text[200];

    is_fresh = !sleep_ui_is_active();
    if (!is_fresh || !has_slept) {
        return;
    }

    has_slept = false;
    write_time(time, sizeof(time));
    write_health(health, sizeof(health));
    snprintf(text, sizeof(text), "It's %s. %s", time, health);
    flip_log_message(text);
    flip_notice_add(flip_color_text, text);
}

static void draw_centered(int y, int size, SDL_Color color, const char* text)
{
    flip_text((FLIP_SCREEN_WIDTH - flip_text_width(size, text)) / 2, y, size, color, text);
}

static void draw_asleep(void)
{
    char text[120];

    write_time(text, sizeof(text));
    draw_centered(200, FLIP_TEXT_TITLE, flip_color_gold, text);
    write_health(text, sizeof(text));
    draw_centered(236, FLIP_TEXT_READ, flip_color_text, text);
}

static void draw(void)
{
    int count = sleep_ui_option_count();
    int text_width = PANEL_WIDTH - 2 * PADDING;
    int height;
    SDL_Rect panel;
    char time[40];
    char health[120];
    int index;
    int y;

    if (sleep_ui_is_asleep()) {
        draw_asleep();
        return;
    }

    write_time(time, sizeof(time));
    write_health(health, sizeof(health));
    height = flip_text_block_height(text_width, FLIP_TEXT_READ, health);

    panel = (SDL_Rect) { (FLIP_SCREEN_WIDTH - PANEL_WIDTH) / 2, 0, PANEL_WIDTH, 2 * PADDING + 34 + height + 8 + count * ROW_HEIGHT };
    panel.y = (FLIP_PAGE_BOTTOM - panel.h) / 2;
    flip_panel(&panel);

    y = panel.y + PADDING - 2;
    flip_text(panel.x + PADDING, y, FLIP_TEXT_TITLE, flip_color_gold, sleep_ui_is_waiting() ? "Wait" : "Sleep");
    flip_text(panel.x + panel.w - PADDING - flip_text_width(FLIP_TEXT_READ, time), y + 3, FLIP_TEXT_READ, flip_color_text, time);
    y += 34;
    y += flip_text_block(panel.x + PADDING, y, text_width, FLIP_TEXT_READ, flip_color_muted, health) + 8;

    for (index = 0; index < count; index++) {
        SDL_Rect row = { panel.x + 10, y, panel.w - 20, ROW_HEIGHT };

        if (index == list.selected) {
            flip_focus(&row);
        }
        flip_text_fitted(row.x + 10, row.y + 4, row.w - 16, FLIP_TEXT_READ, flip_color_text, sleep_ui_option_name(index));
        y += ROW_HEIGHT;
    }

    flip_page_hints((FlipHint[]) { { FLIP_A, sleep_ui_is_waiting() ? "Wait" : "Sleep" }, { FLIP_B, "Close" }, { 0, NULL } });
}

static void guide(void)
{
    flip_guide_dpad("How long");
    flip_guide_button(FLIP_A, sleep_ui_is_waiting() ? "Wait" : "Sleep", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    char time[40];

    write_time(time, sizeof(time));
    SDL_snprintf(text,
        size,
        "asleep=%d time=%s health=%d fatigue=%d focus=%s",
        sleep_ui_is_asleep(),
        time,
        object_hp_current(player_get_local_pc_obj()),
        critter_fatigue_current(player_get_local_pc_obj()),
        sleep_ui_option_name(list.selected));
}

const FlipLayer flip_sleep_layer = {
    .name = "sleep",
    .still = FLIP_STILL_IN_FIGHT,
    .active = sleep_ui_is_active,
    .view = FLIP_VIEW_WORLD,
    .stick_steps = true,
    .enter = enter,
    .leave = leave,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
