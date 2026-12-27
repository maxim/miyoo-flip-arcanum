#include <stdio.h>
#include <string.h>

#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/keyboard.h"
#include "flip/lastsave.h"
#include "flip/page.h"
#include "flip/view.h"
#include "game/gamelib.h"
#include "game/map.h"
#include "game/obj.h"
#include "game/player.h"
#include "game/portrait.h"
#include "game/script.h"
#include "game/timeevent.h"
#include "ui/mainmenu_ui.h"

// Loading and saving: a list with what's known about the save in focus.

#define ROW_HEIGHT 32
#define ROWS_SHOWN 12
#define LIST_WIDTH 316
#define DETAIL_X 344
#define DETAIL_WIDTH 282

// The engine's names start with "SlotNNNN".
#define SLOT_LENGTH 8

// As in the original's field.
#define NAME_LENGTH 22

// Three digits still fit.
#define MOST_IN_A_PLACE 999

// Opening a save takes a moment on the card, so only once the focus rests.
#define REST_SECONDS 0.08f

static FlipList list;

// Which save was looked at, or -1, and whether it could be read.
static int info_index = -1;
static bool info_is_there;
static GameSaveInfo info;
static float rested;

static char suggested_name[NAME_LENGTH + 1];

static bool is_saving(void)
{
    return mainmenu_ui_window_type_get() == MM_WINDOW_SAVE_GAME;
}

// Whether the focus is where it should be at first. Not again after a question,
// which only covers the page.
static bool is_started;

static bool is_active(void)
{
    bool active = mainmenu_ui_is_active()
        && (is_saving() || mainmenu_ui_window_type_get() == MM_WINDOW_LOAD_GAME);

    if (!active) {
        is_started = false;
    }

    return active;
}

static int save_count(void)
{
    return (int)mainmenu_ui_saves_get()->count;
}

// When saving, the first row is for a new one.
static int row_count(void)
{
    return save_count() + is_saving();
}

static int focused_save(void)
{
    return list.selected - is_saving();
}

static const char* save_name(int index)
{
    const char* name = mainmenu_ui_saves_get()->names[index];

    return strlen(name) > SLOT_LENGTH ? name + SLOT_LENGTH : name;
}

static const char* save_title(int index)
{
    return flip_save_title(mainmenu_ui_saves_get()->names[index]);
}

// The engine never deletes its own.
static bool can_delete(int index)
{
    return index >= 0
        && index < save_count()
        && SDL_strcasecmp(mainmenu_ui_saves_get()->names[index], "SlotAutoAuto-Save") != 0;
}

// ----- What's known about a save -----

static void forget_info(void)
{
    if (info_is_there) {
        gamelib_saveinfo_exit(&info);
        info_is_there = false;
    }
    info_index = -1;
}

static void load_info(void)
{
    int index = focused_save();

    if (index == info_index) {
        return;
    }

    forget_info();
    if (index >= 0 && index < save_count()) {
        info_index = index;
        info_is_there = gamelib_saveinfo_load(mainmenu_ui_saves_get()->names[index], &info);
    }
    flip_redraw();
}

// ----- A name for a new save -----

static bool is_taken(const char* name)
{
    int index;

    for (index = 0; index < save_count(); index++) {
        if (SDL_strcasecmp(save_name(index), name) == 0) {
            return true;
        }
    }

    return false;
}

static const char* place_or_wilderness(int map, int64_t location)
{
    const char* place = flip_save_place(map, location);

    return place != NULL ? place : "Wilderness";
}

static const char* place_now(void)
{
    return place_or_wilderness(map_current_map(), obj_field_int64_get(player_get_local_pc_obj(), OBJ_F_LOCATION));
}

// A place's name, with a number for all but the first save there.
static void name_after(const char* place, int number, char* name)
{
    if (number == 1) {
        SDL_strlcpy(name, place, NAME_LENGTH + 1);
    } else {
        snprintf(name, NAME_LENGTH + 1, "%.*s %d", NAME_LENGTH - 4, place, number);
    }
}

static void suggest_name(void)
{
    int number = 1;

    name_after(place_now(), number, suggested_name);
    while (is_taken(suggested_name) && number < MOST_IN_A_PLACE) {
        number++;
        name_after(place_now(), number, suggested_name);
    }
}

// Whether we'd have proposed this name there.
static bool is_named_after(const char* name, const char* place)
{
    const char* last_word = strrchr(name, ' ');
    int number = last_word != NULL ? SDL_atoi(last_word) : 0;
    char proposed[NAME_LENGTH + 1];

    name_after(place, 1, proposed);
    if (strcmp(name, proposed) == 0) {
        return true;
    }

    name_after(place, SDL_max(number, 2), proposed);
    return strcmp(name, proposed) == 0;
}

// What the focused save is called once it's saved over. A name somebody typed
// stays. One we proposed goes along with the place.
static const char* name_when_saved_over(void)
{
    const char* name = save_name(info_index);

    if (info.version != 25
        || !is_named_after(name, place_or_wilderness(info.map, info.pc_location))
        || is_named_after(name, place_now())) {
        return name;
    }

    return suggested_name;
}

// ----- Buttons -----

// The game's own save comes first in the list, but the newest one is the most
// likely, also if it's the one that Last Save couldn't load.
static void focus_on_newest(void)
{
    const char* newest = gamelib_last_save_name();
    int index;

    list = (FlipList) { 0 };
    for (index = 0; index < save_count(); index++) {
        if (strcmp(mainmenu_ui_saves_get()->names[index], newest) == 0) {
            list.selected = index;
        }
    }
}

// The first time it's needed: an error may be on top before the page ever was.
static void start(void)
{
    if (is_started) {
        return;
    }

    is_started = true;
    if (is_saving()) {
        list = (FlipList) { 0 };
    } else {
        focus_on_newest();
    }
}

static void enter(void)
{
    if (is_saving()) {
        suggest_name();
    }
    start();
    rested = REST_SECONDS;
}

static void leave(void)
{
    // The save's picture belongs to a window that may be gone.
    forget_info();
}

static void save_as(const char* name)
{
    forget_info();
    mainmenu_ui_saves_save(-1, name[0] != '\0' ? name : suggested_name);
}

// The engine asks first.
static void save_over(int index)
{
    char name[NAME_LENGTH + 1];

    load_info();
    SDL_strlcpy(name, info_is_there ? name_when_saved_over() : save_name(index), sizeof(name));
    forget_info();
    mainmenu_ui_saves_save(index, name);
}

static void choose(void)
{
    int index = focused_save();

    if (index >= save_count()) {
        return;
    }

    if (!is_saving()) {
        forget_info();
        mainmenu_ui_saves_load(index);
    } else if (index == -1) {
        save_as(suggested_name);
    } else {
        save_over(index);
    }
}

static void delete_or_name(void)
{
    int index = focused_save();

    if (index == -1) {
        flip_keyboard_open(FLIP_KEYBOARD_FILE, "Name of the save", suggested_name, NAME_LENGTH, save_as);
        return;
    }

    if (can_delete(index)) {
        forget_info();
        mainmenu_ui_saves_delete(index);

        // While it asked, they may have been loaded again, and now the next
        // save has this number.
        forget_info();
        if (is_saving()) {
            suggest_name();
        }
    }
}

static bool press(FlipButton button)
{
    flip_redraw();

    switch (button) {
    case FLIP_A:
        choose();
        break;
    case FLIP_Y:
        delete_or_name();
        break;
    case FLIP_B:
    case FLIP_START:
        mainmenu_ui_back();
        break;
    default:
        break;
    }

    return true;
}

static void step(int dx, int dy)
{
    // Left and right go a page at a time.
    int by = dy + dx * (ROWS_SHOWN - 1);

    if (dx != 0) {
        by = SDL_clamp(list.selected + by, 0, SDL_max(row_count() - 1, 0)) - list.selected;
    }

    if (by != 0 && flip_list_step(&list, row_count(), by)) {
        rested = 0.0f;
    }
}

static void tick(float seconds)
{
    rested += seconds;
    if (rested >= REST_SECONDS) {
        load_info();
    }
}

// ----- Drawing -----

static void draw_list(void)
{
    SDL_Rect area = { FLIP_PAGE_MARGIN, FLIP_PAGE_TOP + 8, LIST_WIDTH, ROWS_SHOWN * ROW_HEIGHT };
    int count = row_count();
    int index;

    flip_list_follow(&list, count, ROWS_SHOWN);

    for (index = list.first; index < SDL_min(count, list.first + ROWS_SHOWN); index++) {
        SDL_Rect row = { area.x, area.y + (index - list.first) * ROW_HEIGHT, area.w - 10, ROW_HEIGHT };
        bool is_new = is_saving() && index == 0;

        if (index == list.selected) {
            flip_focus(&row);
        }
        flip_text_fitted(row.x + 10,
            row.y + 4,
            row.w - 16,
            FLIP_TEXT_READ,
            is_new ? flip_color_gold : flip_color_text,
            is_new ? "New save" : save_title(index - is_saving()));
    }

    flip_list_scrollbar(&area, &list, count, ROWS_SHOWN);

    if (count == 0) {
        flip_text(area.x + 10, area.y + 4, FLIP_TEXT_READ, flip_color_muted, "There are no saves yet.");
    }
}

static void draw_new(void)
{
    int y = FLIP_PAGE_TOP + 12;

    y += flip_text_block(DETAIL_X, y, DETAIL_WIDTH, FLIP_TEXT_READ, flip_color_muted, "It will be called");
    flip_text_block(DETAIL_X, y + 4, DETAIL_WIDTH, FLIP_TEXT_TITLE, flip_color_text, suggested_name);
}

static void draw_info(void)
{
    SDL_Rect picture = { DETAIL_X, FLIP_PAGE_TOP + 8, DETAIL_WIDTH, 212 };
    char text[300];
    const char* place;
    const char* story;
    int y = picture.y + picture.h + 8;

    if (!info_is_there) {
        flip_text_block(DETAIL_X, picture.y, DETAIL_WIDTH, FLIP_TEXT_READ, flip_color_poor, "This save is damaged and can't be loaded.");
        return;
    }

    if (info.version != 25) {
        flip_text_block(DETAIL_X, picture.y, DETAIL_WIDTH, FLIP_TEXT_READ, flip_color_poor, flip_mes(mainmenu_ui_mes_file(), 5004));
        return;
    }

    if (info.thumbnail_video_buffer != NULL) {
        flip_picture_buffer(&picture, info.thumbnail_video_buffer);
    }

    snprintf(text, sizeof(text), "%s, level %d", info.pc_name, info.pc_level);
    flip_text_fitted(DETAIL_X, y, DETAIL_WIDTH, FLIP_TEXT_TITLE, flip_color_gold, text);
    y += flip_text_line_height(FLIP_TEXT_TITLE);

    place = flip_save_place(info.map, info.pc_location);
    flip_text_fitted(DETAIL_X, y, DETAIL_WIDTH, FLIP_TEXT_READ, flip_color_text, place != NULL ? place : flip_mes(mainmenu_ui_mes_file(), 5050));
    y += flip_text_line_height(FLIP_TEXT_READ);

    flip_date_text(&(info.datetime), text, sizeof(text));
    flip_text_fitted(DETAIL_X, y, DETAIL_WIDTH, FLIP_TEXT_READ, flip_color_text, text);
    y += flip_text_line_height(FLIP_TEXT_READ);

    flip_save_age(mainmenu_ui_saves_get()->names[info_index], text, sizeof(text));
    if (text[0] != '\0') {
        text[0] = (char)SDL_toupper((unsigned char)text[0]);
        flip_text_fitted(DETAIL_X, y, DETAIL_WIDTH, FLIP_TEXT_READ, flip_color_text, text);
        y += flip_text_line_height(FLIP_TEXT_READ);
    }
    y += 4;

    if (is_saving() && strcmp(name_when_saved_over(), save_name(info_index)) != 0) {
        snprintf(text, sizeof(text), "Will be called: %s", name_when_saved_over());
        flip_text_block(DETAIL_X, y, DETAIL_WIDTH, FLIP_TEXT_READ, flip_color_gold, text);
        return;
    }

    story = script_story_state_info(info.story_state);
    if (story != NULL) {
        FlipLine lines[4];
        int count = SDL_min(flip_text_wrap(FLIP_TEXT_READ, DETAIL_WIDTH, story, lines, 4), 4);
        int index;

        for (index = 0; index < count && y < FLIP_PAGE_BOTTOM - 20; index++) {
            flip_text_line(DETAIL_X, y, FLIP_TEXT_READ, flip_color_muted, &(lines[index]));
            y += flip_text_line_height(FLIP_TEXT_READ);
        }
    }
}

static void draw_page(int index, bool is_new)
{
    FlipHint hints[] = {
        { FLIP_A, is_saving() ? (is_new ? "Save" : "Save over it") : "Load" },
        { FLIP_Y, is_new ? "Choose a name" : (can_delete(index) ? "Delete" : "") },
        { FLIP_B, "Back" },
        { 0, NULL },
    };

    if (row_count() == 0) {
        hints[0].label = "";
        hints[1].label = "";
    }

    flip_page_begin(is_saving() ? "Save the game" : "Load a game", NULL);
    draw_list();
    if (is_new) {
        draw_new();
    } else if (info_index != -1 && info_index == index) {
        draw_info();
    }
    flip_page_hints(hints);
}

static void draw(void)
{
    int index;

    start();
    index = focused_save();
    draw_page(index, is_saving() && index == -1);
}

static void guide(void)
{
    bool is_new = is_saving() && focused_save() == -1;

    flip_guide_dpad("Move, left and right by a page");
    flip_guide_button(FLIP_A, is_saving() ? "Save" : "Load", NULL);
    if (is_new || can_delete(focused_save())) {
        flip_guide_button(FLIP_Y, is_new ? "Choose a name" : "Delete it", NULL);
    }
    flip_guide_button(FLIP_B, "Back", NULL);
}

static void describe(char* text, size_t size)
{
    int index = focused_save();
    bool is_known = index != -1 && index == info_index && info_is_there;

    SDL_snprintf(text,
        size,
        "row=%d of=%d place=%s focus=%s",
        list.selected,
        row_count(),
        is_known ? place_or_wilderness(info.map, info.pc_location) : "",
        index == -1 ? suggested_name : (index < save_count() ? save_title(index) : ""));
}

const FlipLayer flip_saves_layer = {
    .name = "saves",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_active,
    .view = FLIP_VIEW_WHOLE,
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
