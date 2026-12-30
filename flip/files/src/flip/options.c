#include <stdlib.h>

#include "flip/flip.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/page.h"
#include "flip/view.h"
#include "game/gamelib.h"
#include "ui/cyclic_ui.h"
#include "ui/mainmenu_ui.h"
#include "ui/options_ui.h"

// The game's options, one under the other, with what they do.

#define TABS_Y (FLIP_PAGE_TOP + 1)
#define LIST_Y (TABS_Y + 40)
#define ROW_HEIGHT 34
#define VALUE_X 330
#define VALUE_WIDTH 260
#define NOTE_Y 390

#define ROW_MAX 8

// The window's fourth button. The first three are the tabs.
#define DONE_BUTTON 3

static const char* const tab_names[OPTIONS_UI_TAB_COUNT] = { "Game", "Picture", "Sound" };

// By tab, and by the option's place in the window.
static const char* const notes[OPTIONS_UI_TAB_COUNT][ROW_MAX] = {
    {
        "Which story to play. It can't be changed during a game.",
        "Easy makes your blows and skills better, and you learn faster. Hard makes them worse, and you learn more slowly.",
        "Leaves out the goriest ways to die.",
        "How fights start: everyone at once, or in turns.",
        "You strike back by yourself when somebody attacks you.",
        "Takes the next best weapon when one breaks, is dropped or has no ammunition.",
        "Runs without being asked to.",
        "Followers use their own skills when they're better than yours.",
    },
    {
        "How bright the picture is.",
        "How long words stay over people's heads.",
        "How much is written over people's heads.",
        "How fast those words rise.",
        "What people shout at each other in a fight.",
        "Shadows that follow the light.",
        "In turns, everyone but you moves at the same time.",
        "",
    },
    {
        "Steps, blows and spells.",
        "People who speak.",
        "Music.",
        "What the voices say in the films and at the end of the story, in writing.",
    },
};

static FlipList lists[OPTIONS_UI_TAB_COUNT];

// What the current tab has: numbers for cyclic_ui.h, and places in the window.
static int ids[ROW_MAX];
static int rows[ROW_MAX];
static int count;

static bool is_active(void)
{
    return mainmenu_ui_is_active() && mainmenu_ui_window_type_get() == MM_WINDOW_OPTIONS;
}

static int tab(void)
{
    return mainmenu_ui_options_tab_get();
}

static FlipList* list(void)
{
    return &(lists[tab()]);
}

static void refresh(void)
{
    count = options_ui_controls_get(ids, rows, ROW_MAX);
    flip_list_follow(list(), count, ROW_MAX);
}

static void turn(bool right)
{
    refresh();
    if (count > 0 && cyclic_ui_control_is_enabled(ids[list()->selected])) {
        cyclic_ui_control_turn(ids[list()->selected], right);
    }
    flip_redraw();
}

// ----- Buttons -----

static bool press(FlipButton button)
{
    switch (button) {
    case FLIP_A:
        turn(true);
        break;
    case FLIP_L1:
    case FLIP_R1:
        mainmenu_ui_press_button((tab() + (button == FLIP_L1 ? OPTIONS_UI_TAB_COUNT - 1 : 1)) % OPTIONS_UI_TAB_COUNT);
        flip_redraw();
        break;
    case FLIP_B:
        mainmenu_ui_back();
        break;
    case FLIP_START:
        mainmenu_ui_press_button(DONE_BUTTON);
        break;
    default:
        break;
    }

    return true;
}

static void step(int dx, int dy)
{
    refresh();
    if (dx != 0) {
        turn(dx > 0);
    } else {
        flip_list_step(list(), count, dy);
    }
}

// ----- Drawing -----

static void draw_value(int id, const SDL_Rect* row, bool focused)
{
    SDL_Color color = focused ? flip_color_gold : flip_color_text;
    int middle = VALUE_X + VALUE_WIDTH / 2;
    int y = row->y + 5;
    const char* text = cyclic_ui_control_text(id);

    if (!cyclic_ui_control_is_enabled(id)) {
        color = flip_color_muted;
    }

    if (focused && cyclic_ui_control_is_enabled(id)) {
        flip_text(VALUE_X - 6, y, FLIP_TEXT_READ, flip_color_gold, "\x8B");
        flip_text(VALUE_X + VALUE_WIDTH, y, FLIP_TEXT_READ, flip_color_gold, "\x9B");
    }

    if (cyclic_ui_control_is_bar(id)) {
        SDL_Rect bar = { VALUE_X + 20, row->y + 11, VALUE_WIDTH - 40, 12 };

        flip_bar(&bar, (float)cyclic_ui_control_get(id) / (float)SDL_max(cyclic_ui_control_max(id), 1), color);
    } else {
        flip_text(middle - flip_text_width(FLIP_TEXT_READ, text) / 2, y, FLIP_TEXT_READ, color, text);
    }
}

static void draw(void)
{
    int index;

    refresh();
    flip_page_begin("Options", NULL);
    flip_page_tabs(TABS_Y, tab_names, OPTIONS_UI_TAB_COUNT, tab());

    for (index = 0; index < count; index++) {
        SDL_Rect row = { FLIP_PAGE_MARGIN, LIST_Y + index * ROW_HEIGHT, FLIP_PAGE_WIDTH, ROW_HEIGHT };
        bool focused = index == list()->selected;

        if (focused) {
            flip_focus(&row);
        }
        flip_text_fitted(row.x + 10,
            row.y + 5,
            VALUE_X - row.x - 24,
            FLIP_TEXT_READ,
            cyclic_ui_control_is_enabled(ids[index]) ? flip_color_text : flip_color_muted,
            cyclic_ui_control_title(ids[index]));
        draw_value(ids[index], &row, focused);
    }

    if (count > 0) {
        flip_text_block(FLIP_PAGE_MARGIN + 10, NOTE_Y, FLIP_PAGE_WIDTH - 20, FLIP_TEXT_READ, flip_color_muted, notes[tab()][rows[list()->selected]]);
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_RIGHT, "Change" },
        { FLIP_R1, tab_names[(tab() + 1) % OPTIONS_UI_TAB_COUNT] },
        { FLIP_B, "Back" },
        { 0, NULL },
    });
}

// The engine only writes them when it's quit, and the Flip is usually just switched off.
// There, the engine's own file is only a copy in memory, and the launcher says where the
// real one is.
void flip_options_save(void)
{
    const char* copy = settings.path;
    const char* card = getenv("ARC_FLIP_OPTIONS");

    if (card != NULL && card[0] != '\0') {
        settings.path = card;
    }
    settings_save(&settings);
    settings.path = copy;
}

static void leave(void)
{
    flip_options_save();
}

// In the menu at the start, nothing else notices that the Flip is being switched off.
static void tick(float seconds)
{
    (void)seconds;

    if ((settings.flags & SETTINGS_CHANGED) != 0 && flip_powering_off()) {
        flip_options_save();
    }
}

static void guide(void)
{
    flip_guide_dpad("Move, left and right to change it");
    flip_guide_pair(FLIP_L1, FLIP_R1, "Another part", NULL);
    flip_guide_button(FLIP_B, "Back", NULL);
}

static void describe(char* text, size_t size)
{
    int id;

    refresh();
    if (count == 0) {
        SDL_snprintf(text, size, "tab=%s count=0", tab_names[tab()]);
        return;
    }

    id = ids[list()->selected];
    SDL_snprintf(text,
        size,
        "tab=%s count=%d row=%d value=%d text=%s focus=%s",
        tab_names[tab()],
        count,
        list()->selected,
        cyclic_ui_control_get(id),
        cyclic_ui_control_text(id),
        cyclic_ui_control_title(id));
}

const FlipLayer flip_options_layer = {
    .name = "options",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_active,
    .view = FLIP_VIEW_WHOLE,
    .stick_steps = true,
    .leave = leave,
    .tick = tick,
    .press = press,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
