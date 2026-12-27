#include <tig/tig.h>

#include "flip/flip.h"
#include "flip/focus.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/lastsave.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/pointer.h"
#include "flip/view.h"
#include "game/gamelib.h"
#include "ui/mainmenu_ui.h"

// The game's menus. They're a few words on a picture, so they keep it. The words
// are dark red on dark wood, so ours go on top of them.

#define ROW_WIDTH 226
#define ROW_HEIGHT 36

// The window that the focus belongs to.
static MainMenuWindowType shown = MM_WINDOW_0;

// The last thing chosen in each menu, to come back to: its place from 1 on, or 0
// if the menu is new.
static int last_chosen[MM_WINDOW_COUNT];

static bool is_active(void)
{
    bool active = mainmenu_ui_is_active();

    // The next time a menu comes up, it starts at the top.
    if (!active) {
        SDL_zeroa(last_chosen);
    }

    return active;
}

static MainMenuWindowInfo* window_info(void)
{
    return mainmenu_ui_window_info_get(mainmenu_ui_window_type_get());
}

static int focused_index(void)
{
    MainMenuWindowInfo* window = window_info();
    tig_button_handle_t button_handle = flip_focus_button();
    int index;

    for (index = 0; index < window->num_buttons; index++) {
        if (window->buttons[index].button_handle == button_handle) {
            return index;
        }
    }

    return -1;
}

static const char* label_of(int index)
{
    if (index == -1 || window_info()->num == -1) {
        return "";
    }

    return flip_mes(mainmenu_ui_mes_file(), window_info()->num + index);
}

// In the menu with New Game and Load Game.
#define LAST_SAVE 2

// In the first menu.
#define SINGLE_PLAYER 0

// Whoever has just died most likely wants to try again.
static bool has_died;

void flip_menu_after_death(void)
{
    has_died = true;
}

static bool has_save(void)
{
    return gamelib_last_save_name()[0] != '\0';
}

// Whoever has played before most likely wants to go on.
static int first_choice(MainMenuWindowType type)
{
    if (last_chosen[type] > 0) {
        return last_chosen[type] - 1;
    }

    return type == MM_WINDOW_SINGLE_PLAYER && has_save() ? LAST_SAVE : 0;
}

static bool is_possible(int index)
{
    return mainmenu_ui_window_type_get() != MM_WINDOW_SINGLE_PLAYER || index != LAST_SAVE || has_save();
}

// The engine changes from one menu to the next without closing anything.
static void follow_window(void)
{
    MainMenuWindowType type = mainmenu_ui_window_type_get();
    MainMenuWindowInfo* window = window_info();

    if (type == shown) {
        return;
    }

    shown = type;
    if (window->num_buttons > 0) {
        flip_focus_set(window->buttons[first_choice(type)].button_handle);
    }
    flip_redraw();
}

static void enter(void)
{
    // Until the right stick brings it back.
    flip_pointer_hide();

    // What the world had to say would cover the pages that come now.
    flip_notice_clear();
    if (focused_index() == -1) {
        shown = MM_WINDOW_0;
    }
    follow_window();
}

static void leave(void)
{
    // Behind the guide it stays as it was.
    if (flip_layer_ground() != &flip_menu_layer) {
        shown = MM_WINDOW_0;
    }
}

// Past the first menu, where one press too many leaves the program, to the one
// that has Last Save in focus.
static void go_on_after_death(void)
{
    if (!has_died || mainmenu_ui_window_type_get() != MM_WINDOW_MAINMENU) {
        return;
    }

    has_died = false;
    if (has_save()) {
        mainmenu_ui_press_button(SINGLE_PLAYER);
    }
}

static void tick(float seconds)
{
    (void)seconds;
    go_on_after_death();
    follow_window();
}

static void choose(void)
{
    int index = focused_index();

    if (index == -1) {
        // A title picture, which goes away with any click.
        flip_pointer_click(TIG_MOUSE_BUTTON_LEFT);
        flip_pointer_hide();
        return;
    }

    if (!is_possible(index)) {
        return;
    }

    last_chosen[shown] = index + 1;
    mainmenu_ui_press_button(index);
}

static bool can_go_back(void)
{
    // From here, Escape would leave the game.
    return mainmenu_ui_window_type_get() != MM_WINDOW_MAINMENU;
}

static bool press(FlipButton button)
{
    follow_window();

    if (button == FLIP_A) {
        // Whoever moved the pointer clicks with it.
        if (flip_pointer_is_shown()) {
            return false;
        }
        choose();
    } else if ((button == FLIP_B || button == FLIP_START) && can_go_back()) {
        flip_key(SDL_SCANCODE_ESCAPE);
    }

    return true;
}

static void step(int dx, int dy)
{
    flip_pointer_hide();
    follow_window();
    flip_focus_step(dx, dy);
    flip_redraw();
}

static void draw_row(int index)
{
    TigRect button;
    SDL_FPoint middle;
    SDL_Rect row;
    const char* label = label_of(index);
    bool focused = index == focused_index() && !flip_pointer_is_shown();
    SDL_Color color = focused ? flip_color_gold : flip_color_text;

    if (label[0] == '\0' || !flip_focus_button_rect(window_info()->buttons[index].button_handle, &button)) {
        return;
    }

    middle = flip_view_to_screen((float)(button.x + button.width / 2), (float)(button.y + button.height / 2));
    row = (SDL_Rect) { (int)middle.x - ROW_WIDTH / 2, (int)middle.y - ROW_HEIGHT / 2, ROW_WIDTH, ROW_HEIGHT };

    flip_backdrop(&row);
    if (focused) {
        flip_focus(&row);
    }
    flip_text(row.x + (row.w - flip_text_width(FLIP_TEXT_TITLE, label)) / 2,
        row.y + (row.h - flip_text_line_height(FLIP_TEXT_TITLE)) / 2,
        FLIP_TEXT_TITLE,
        is_possible(index) ? color : flip_color_muted,
        label);
}

// Which save it would be, or why there's none.
static void tell_last_save(char* text, size_t size)
{
    text[0] = '\0';
    if (mainmenu_ui_window_type_get() != MM_WINDOW_SINGLE_PLAYER || focused_index() != LAST_SAVE) {
        return;
    }

    flip_last_save_tell(text, size);
    if (text[0] == '\0') {
        SDL_strlcpy(text, "You haven't saved a game yet.", size);
    }
}

// About the row in focus, just above the hints.
static void draw_note(const char* text)
{
    int width = SDL_min(flip_text_width(FLIP_TEXT_READ, text), FLIP_SCREEN_WIDTH - 32);
    int height = flip_text_line_height(FLIP_TEXT_READ);
    SDL_Rect row = { (FLIP_SCREEN_WIDTH - width) / 2 - 12, FLIP_SCREEN_HEIGHT - 72, width + 24, height + 8 };

    flip_backdrop(&row);
    flip_text_fitted(row.x + 12, row.y + 4, width, FLIP_TEXT_READ, flip_color_text, text);
}

static void draw(void)
{
    FlipHint hints[2];
    char note[220];
    bool can_choose;
    int index;

    // The engine may have changed the menu since the last tick.
    follow_window();

    for (index = 0; index < window_info()->num_buttons; index++) {
        draw_row(index);
    }

    if (focused_index() == -1) {
        return;
    }

    can_choose = is_possible(focused_index());
    tell_last_save(note, sizeof(note));
    if (note[0] != '\0') {
        draw_note(note);
    }

    hints[0] = (FlipHint) { FLIP_A, can_choose ? "Choose" : NULL };
    hints[1] = (FlipHint) { FLIP_B, can_go_back() ? "Back" : NULL };
    flip_hints(FLIP_SCREEN_HEIGHT - 30, hints, SDL_arraysize(hints));
}

static void guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, "Choose", NULL);
    if (can_go_back()) {
        flip_guide_button(FLIP_B, "Back", NULL);
    }
}

static void describe(char* text, size_t size)
{
    char note[220];

    tell_last_save(note, sizeof(note));
    SDL_snprintf(text, size, "menu=%d possible=%d focus=%s note=%s",
        (int)mainmenu_ui_window_type_get(),
        is_possible(focused_index()),
        label_of(focused_index()),
        note);
}

const FlipLayer flip_menu_layer = {
    .name = "menu",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_active,
    .view = FLIP_VIEW_WHOLE,
    .bars = true,
    .pointer = true,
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
