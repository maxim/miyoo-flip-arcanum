#include "flip/hero.h"

#include <stdio.h>
#include <string.h>

#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/keyboard.h"
#include "flip/page.h"
#include "flip/view.h"
#include "game/background.h"
#include "game/critter.h"
#include "game/level.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/player.h"
#include "game/portrait.h"
#include "game/skill.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/tech.h"
#include "ui/mainmenu_ui.h"

// Choosing a hero: one of the ready-made ones, or one's own.

#define LIST_WIDTH 250
#define RIGHT_X 278
#define RIGHT_WIDTH 348
#define TOP (FLIP_PAGE_TOP + 8)
#define PORTRAIT_SIZE 108
#define BOTTOM_Y (TOP + PORTRAIT_SIZE + 10)

// Portraits come in this size too.
#define PORTRAIT_FILE_SIZE 128

#define NAME_LENGTH 22

// ----- What several pages show -----

// A name that's too long is written smaller, which is enough for all of them.
static void draw_name(int x, int y, int width, const char* name)
{
    if (flip_text_width(FLIP_TEXT_READ, name) <= width) {
        flip_text(x, y, FLIP_TEXT_READ, flip_color_text, name);
    } else {
        flip_text_fitted(x, y + 2, width, FLIP_TEXT_LABEL, flip_color_text, name);
    }
}

void flip_hero_portrait(const SDL_Rect* rect, int64_t obj)
{
    char path[TIG_MAX_PATH];
    TigVideoBuffer* video_buffer;

    portrait_path(portrait_get(obj), path, sizeof(path), PORTRAIT_FILE_SIZE);
    video_buffer = path[0] != '\0' ? portrait_buffer_get(path) : NULL;
    if (video_buffer != NULL) {
        flip_picture_buffer(rect, video_buffer);
    }
}

typedef struct Abilities {
    int values[8];
} Abilities;

static const int ability_stats[] = {
    STAT_STRENGTH,
    STAT_INTELLIGENCE,
    STAT_CONSTITUTION,
    STAT_WILLPOWER,
    STAT_DEXTERITY,
    STAT_PERCEPTION,
    STAT_BEAUTY,
    STAT_CHARISMA,
};

static Abilities abilities_of(int64_t obj)
{
    Abilities abilities;
    int index;

    for (index = 0; index < 8; index++) {
        abilities.values[index] = stat_level_get(obj, ability_stats[index]);
    }

    return abilities;
}

static int draw_abilities(int x, int y, int width, const Abilities* abilities)
{
    int column = width / 2;
    int height = flip_text_line_height(FLIP_TEXT_LABEL) + 4;
    int index;

    for (index = 0; index < 8; index++) {
        int left = x + (index % 2) * column;
        int top = y + (index / 2) * height;
        char value[12];

        snprintf(value, sizeof(value), "%d", abilities->values[index]);
        flip_text(left, top, FLIP_TEXT_LABEL, flip_color_muted, stat_name(ability_stats[index]));
        flip_text(left + column - 8 - flip_text_width(FLIP_TEXT_READ, value), top - 3, FLIP_TEXT_READ, flip_color_text, value);
    }

    return y + 4 * height;
}

int flip_hero_abilities(int x, int y, int width, int64_t obj)
{
    Abilities abilities = abilities_of(obj);

    return draw_abilities(x, y, width, &abilities);
}

void flip_hero_name(int64_t obj, char* name, size_t size)
{
    char* own = NULL;

    obj_field_string_get(obj, OBJ_F_PC_PLAYER_NAME, &own);
    SDL_strlcpy(name, own != NULL ? own : "", size);
    if (own != NULL) {
        FREE(own);
    }
}

static int menu_mes(void)
{
    return mainmenu_ui_mes_file();
}

static const char* gender_text(int64_t obj)
{
    return flip_mes(menu_mes(), 740 + stat_level_get(obj, STAT_GENDER));
}

static const char* race_text(int64_t obj)
{
    return flip_mes(menu_mes(), 720 + stat_level_get(obj, STAT_RACE));
}

const char* flip_hero_race_text(int64_t obj)
{
    return flip_mes(menu_mes(), 770 + 2 * stat_level_get(obj, STAT_RACE) + stat_level_get(obj, STAT_GENDER));
}

static const char* background_name(int64_t obj)
{
    return background_description_get_name(background_text_get(obj));
}

static bool has_background(int64_t obj)
{
    return background_text_get(obj) > 1000;
}

static const char* background_text(int64_t obj)
{
    return has_background(obj)
        ? background_description_get_body(background_text_get(obj))
        : "Nothing special in your past: no advantage and no drawback.";
}

// ----- What somebody has learned -----

typedef struct Talents {
    char* text;
    size_t size;
    const char* heading;
    bool any;
} Talents;

static void add_talent(Talents* talents, const char* name, int level)
{
    size_t length = strlen(talents->text);

    if (level <= 0) {
        return;
    }

    snprintf(talents->text + length, talents->size - length, "%s%s %d", talents->any ? ", " : talents->heading, name, level);
    talents->any = true;
}

static void end_talents(const Talents* talents)
{
    if (talents->any) {
        SDL_strlcat(talents->text, "\n", talents->size);
    }
}

// A line each for skills, magick and technology, where there's something.
static void write_talents(int64_t obj, char* text, size_t size)
{
    Talents skills = { text, size, "Skills: ", false };
    Talents magick = { text, size, "Magick: ", false };
    Talents tech = { text, size, "Technology: ", false };
    int index;

    text[0] = '\0';
    for (index = 0; index < BASIC_SKILL_COUNT; index++) {
        add_talent(&skills, basic_skill_name(index), basic_skill_base(obj, index) > 0 ? basic_skill_level(obj, index) : 0);
    }
    for (index = 0; index < TECH_SKILL_COUNT; index++) {
        add_talent(&skills, tech_skill_name(index), tech_skill_base(obj, index) > 0 ? tech_skill_level(obj, index) : 0);
    }
    end_talents(&skills);

    for (index = 0; index < COLLEGE_COUNT; index++) {
        add_talent(&magick, spell_college_name(index), spell_college_level_get(obj, index));
    }
    end_talents(&magick);

    for (index = 0; index < TECH_COUNT; index++) {
        add_talent(&tech, tech_discipline_name_get(index), tech_degree_get(obj, index));
    }
    end_talents(&tech);
}

// The right side: portrait, abilities, and a text that `X` shows in full.
static void draw_person(int64_t obj, const Abilities* abilities, const char* title, const char* text)
{
    SDL_Rect portrait = { RIGHT_X, TOP, PORTRAIT_SIZE, PORTRAIT_SIZE };
    int line_height = flip_text_line_height(FLIP_TEXT_READ);
    FlipLine lines[12];
    int shown;
    int count;
    int y;
    int index;

    flip_hero_portrait(&portrait, obj);
    draw_abilities(portrait.x + portrait.w + 12, TOP + 4, RIGHT_WIDTH - portrait.w - 12, abilities);

    y = BOTTOM_Y;
    flip_text_fitted(RIGHT_X, y, RIGHT_WIDTH, FLIP_TEXT_TITLE, flip_color_gold, title);
    y += flip_text_line_height(FLIP_TEXT_TITLE) + 2;

    // Some of the texts start with an empty line.
    text += strspn(text, " \t\r\n");
    count = flip_text_wrap(FLIP_TEXT_READ, RIGHT_WIDTH, text, lines, 12);
    shown = SDL_min((FLIP_PAGE_BOTTOM - 4 - y) / line_height, 12);
    for (index = 0; index < SDL_min(count, shown); index++) {
        flip_text_line(RIGHT_X, y + index * line_height, FLIP_TEXT_READ, flip_color_text, &(lines[index]));
    }
}

// The same for the hero one is making.
static void draw_own(const char* title, const char* text)
{
    int64_t obj = player_get_local_pc_obj();
    Abilities abilities = abilities_of(obj);

    draw_person(obj, &abilities, title, text);
}

static bool is_window(MainMenuWindowType type)
{
    return mainmenu_ui_is_active() && mainmenu_ui_window_type_get() == type;
}

// ----- The ready-made ones -----

#define READY_ROW_HEIGHT 30
#define READY_SHOWN 13

static FlipList ready;

static bool ready_is_active(void)
{
    return is_window(MM_WINDOW_PREGEN_CHAR);
}

// What they start with. The game only spends their points when one plays them,
// so this makes the hero, looks, and forgets them again.
static struct {
    int64_t proto_obj;
    Abilities abilities;
    char talents[600];
} start;

static void find_start(int64_t proto_obj)
{
    int64_t loc = obj_field_int64_get(player_get_local_pc_obj(), OBJ_F_LOCATION);
    int64_t obj;

    if (start.proto_obj == proto_obj) {
        return;
    }

    start.proto_obj = proto_obj;
    start.abilities = abilities_of(proto_obj);
    start.talents[0] = '\0';

    if (object_create(proto_obj, loc, &obj)) {
        level_set(obj, 1);
        start.abilities = abilities_of(obj);
        write_talents(obj, start.talents, sizeof(start.talents));
        object_destroy(obj);
    }
}

// What they can do first, as that's what one chooses by, and then their story.
static const char* ready_text(int64_t obj)
{
    static char text[3000];
    const char* story = has_background(obj) ? background_text(obj) : flip_hero_race_text(obj);

    find_start(obj);
    SDL_strlcpy(text, start.talents, sizeof(text));
    if (text[0] != '\0') {
        SDL_strlcat(text, "\n", sizeof(text));
    }
    SDL_strlcat(text, story + strspn(story, " \t\r\n"), sizeof(text));

    return text;
}

static void ready_enter(void)
{
    // The rules may have been changed in the options since.
    start.proto_obj = OBJ_HANDLE_NULL;
    mainmenu_ui_pregen_char_select(ready.selected);
}

static void ready_step(int dx, int dy)
{
    if (dx == 0 && flip_list_step(&ready, mainmenu_ui_pregen_char_count(), dy)) {
        mainmenu_ui_pregen_char_select(ready.selected);
    }
}

static bool ready_press(FlipButton button)
{
    int64_t obj = mainmenu_ui_pregen_char_get(ready.selected);
    char name[40];

    if (button == FLIP_A) {
        mainmenu_ui_press_button(0);
    } else if (button == FLIP_X) {
        flip_hero_name(obj, name, sizeof(name));
        flip_reader_open(name, ready_text(obj));
    } else if (button == FLIP_B) {
        mainmenu_ui_back();
    }

    return true;
}

static void ready_draw(void)
{
    static const FlipHint hints[] = {
        { FLIP_A, "Play" },
        { FLIP_X, "Explain" },
        { FLIP_B, "Back" },
        { 0, NULL },
    };
    int count = mainmenu_ui_pregen_char_count();
    int64_t obj = mainmenu_ui_pregen_char_get(ready.selected);
    SDL_Rect area = { FLIP_PAGE_MARGIN, TOP, LIST_WIDTH, READY_SHOWN * READY_ROW_HEIGHT };
    char text[120];
    int index;

    flip_page_begin("Ready-made characters", NULL);
    flip_list_follow(&ready, count, READY_SHOWN);
    for (index = ready.first; index < SDL_min(count, ready.first + READY_SHOWN); index++) {
        SDL_Rect row = { area.x, area.y + (index - ready.first) * READY_ROW_HEIGHT, area.w - 10, READY_ROW_HEIGHT };

        if (index == ready.selected) {
            flip_focus(&row);
        }
        flip_hero_name(mainmenu_ui_pregen_char_get(index), text, sizeof(text));
        draw_name(row.x + 10, row.y + 3, row.w - 16, text);
    }
    flip_list_scrollbar(&area, &ready, count, READY_SHOWN);

    snprintf(text, sizeof(text), "%s, %s", race_text(obj), gender_text(obj));
    find_start(obj);
    draw_person(obj, &(start.abilities), text, ready_text(obj));
    flip_page_hints(hints);
}

static void ready_guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, "Play this one", NULL);
    flip_guide_button(FLIP_X, "What they can do, and their whole story", NULL);
    flip_guide_button(FLIP_B, "Back", NULL);
}

static void ready_describe(char* text, size_t size)
{
    char name[40];

    flip_hero_name(mainmenu_ui_pregen_char_get(ready.selected), name, sizeof(name));
    SDL_snprintf(text, size, "row=%d focus=%s", ready.selected, name);
}

const FlipLayer flip_ready_hero_layer = {
    .name = "ready-made",
    .active = ready_is_active,
    .view = FLIP_VIEW_WHOLE,
    .stick_steps = true,
    .enter = ready_enter,
    .press = ready_press,
    .step = ready_step,
    .draw = ready_draw,
    .guide = ready_guide,
    .describe = ready_describe,
};

// ----- One's own -----

typedef enum HeroRow {
    ROW_NAME,
    ROW_PORTRAIT,
    ROW_RACE,
    ROW_GENDER,
    ROW_BACKGROUND,
    ROW_GO_ON,
    ROW_COUNT,
} HeroRow;

#define OWN_ROW_HEIGHT 54

static const char* const own_labels[ROW_COUNT] = {
    "Name",
    "Portrait",
    "Race",
    "Gender",
    "Background",
    "",
};

static FlipList own;

// Whether the name is typed because the player wanted to go on without one.
static bool goes_on;

static bool own_is_active(void)
{
    return is_window(MM_WINDOW_NEW_CHAR);
}

static bool has_name(void)
{
    const char* name = mainmenu_ui_new_char_name();

    // "Choose Name"
    return name[0] != '\0' && strcmp(name, flip_mes(menu_mes(), 500)) != 0;
}

static void go_on(void);

static void name_typed(const char* name)
{
    const char* start = name + strspn(name, " ");

    if (start[0] == '\0') {
        return;
    }

    SDL_strlcpy(mainmenu_ui_new_char_name(), start, NAME_LENGTH + 1);
    if (goes_on) {
        go_on();
    }
}

static void type_name(bool then_go_on)
{
    goes_on = then_go_on;
    flip_keyboard_open(FLIP_KEYBOARD_NAME, "Your name", has_name() ? mainmenu_ui_new_char_name() : "", NAME_LENGTH, name_typed);
}

// ----- The hero that's brought back -----

// A race or a background that takes health away for a while leaves the loss behind
// as an injury when it goes. But nobody has been hurt yet.
static void make_well(void)
{
    int64_t obj = player_get_local_pc_obj();

    object_hp_damage_set(obj, 0);
    critter_fatigue_damage_set(obj, 0);
}

// The window's own buttons go to the previous or next one.
static const int previous_buttons[ROW_COUNT] = { -1, 2, 4, 8, 6, -1 };

// More than there are of anything.
#define MOST_CHANGES 300

static struct {
    char name[NAME_LENGTH + 1];
    int race;
    int gender;
    int portrait;
    int background;
} kept;

static void keep(void)
{
    int64_t obj = player_get_local_pc_obj();

    SDL_strlcpy(kept.name, mainmenu_ui_new_char_name(), sizeof(kept.name));
    kept.race = stat_level_get(obj, STAT_RACE);
    kept.gender = stat_level_get(obj, STAT_GENDER);
    kept.portrait = portrait_get(obj);
    kept.background = background_get(obj);
}

static int row_state(HeroRow row)
{
    int64_t obj = player_get_local_pc_obj();

    switch (row) {
    case ROW_RACE:
        return stat_level_get(obj, STAT_RACE);
    case ROW_GENDER:
        return stat_level_get(obj, STAT_GENDER);
    case ROW_PORTRAIT:
        return portrait_get(obj);
    default:
        return background_get(obj);
    }
}

// Goes on to the next one until it's the one wanted.
static void change_until(HeroRow row, int wanted)
{
    int tries;

    for (tries = 0; tries < MOST_CHANGES && row_state(row) != wanted; tries++) {
        mainmenu_ui_press_button(previous_buttons[row] + 1);
    }
}

void flip_hero_bring_back(void)
{
    if (!own_is_active()) {
        return;
    }

    // In this order, because each one can change the ones after it.
    change_until(ROW_RACE, kept.race);
    change_until(ROW_GENDER, kept.gender);
    change_until(ROW_PORTRAIT, kept.portrait);
    change_until(ROW_BACKGROUND, kept.background);
    make_well();
    SDL_strlcpy(mainmenu_ui_new_char_name(), kept.name, sizeof(kept.name));
    flip_redraw();
}

static void go_on(void)
{
    if (has_name()) {
        keep();
        mainmenu_ui_press_button(0);
    } else {
        type_name(true);
    }
}

static void choose_background(void);

static void change(int dx)
{
    int button = previous_buttons[own.selected];

    if (button != -1) {
        mainmenu_ui_press_button(button + (dx > 0));
        make_well();
        flip_redraw();
    }
}

// On the other rows there's more to say about the race without a background.
static bool shows_background(void)
{
    return own.selected == ROW_BACKGROUND || has_background(player_get_local_pc_obj());
}

static const char* own_title(void)
{
    int64_t obj = player_get_local_pc_obj();

    if (own.selected == ROW_GENDER) {
        return gender_text(obj);
    }

    return own.selected != ROW_RACE && shows_background() ? background_name(obj) : race_text(obj);
}

static const char* own_text(void)
{
    int64_t obj = player_get_local_pc_obj();

    switch (own.selected) {
    case ROW_RACE:
        return flip_hero_race_text(obj);
    case ROW_GENDER:
        return mainmenu_ui_can_be_female()
            ? flip_mes(menu_mes(), 742 + stat_level_get(obj, STAT_GENDER))
            : "There are only men of this race among the adventurers of Arcanum.";
    default:
        return shows_background() ? background_text(obj) : flip_hero_race_text(obj);
    }
}

// The first page as it is when it opens.
static bool is_untouched(void)
{
    int64_t obj = player_get_local_pc_obj();

    return !has_name()
        && stat_level_get(obj, STAT_RACE) == RACE_HUMAN
        && stat_level_get(obj, STAT_GENDER) == GENDER_MALE
        && !has_background(obj);
}

static void leave_own(void)
{
    mainmenu_ui_back();
}

static bool can_change(HeroRow row)
{
    return row != ROW_GENDER || mainmenu_ui_can_be_female();
}

static bool own_press(FlipButton button)
{
    flip_redraw();

    switch (button) {
    case FLIP_A:
        if (own.selected == ROW_NAME) {
            type_name(false);
        } else if (own.selected == ROW_BACKGROUND) {
            choose_background();
        } else if (own.selected == ROW_GO_ON) {
            go_on();
        } else {
            change(1);
        }
        break;
    case FLIP_Y:
        change(-1);
        break;
    case FLIP_X:
        flip_reader_open(own_title(), own_text());
        break;
    case FLIP_START:
        go_on();
        break;
    case FLIP_B:
        if (is_untouched()) {
            leave_own();
        } else {
            flip_ask("Leave this character?", "The name, the race and the background are forgotten.", "Stay here", "Leave", leave_own);
        }
        break;
    default:
        break;
    }

    return true;
}

static void own_step(int dx, int dy)
{
    if (dx != 0) {
        change(dx);
    } else {
        flip_list_step(&own, ROW_COUNT, dy);
    }
}

static const char* own_value(HeroRow row)
{
    int64_t obj = player_get_local_pc_obj();

    switch (row) {
    case ROW_NAME:
        return has_name() ? mainmenu_ui_new_char_name() : "Not chosen yet";
    case ROW_PORTRAIT:
        return "As shown";
    case ROW_RACE:
        return race_text(obj);
    case ROW_GENDER:
        return gender_text(obj);
    case ROW_BACKGROUND:
        return background_name(obj);
    default:
        return "Go on to skills";
    }
}

// The game leaves out the races that only have men while the hero is a woman.
static const char* own_label(HeroRow row)
{
    if (row == ROW_RACE && stat_level_get(player_get_local_pc_obj(), STAT_GENDER) == GENDER_FEMALE) {
        return "Race (more of them as a man)";
    }

    return own_labels[row];
}

static void draw_own_row(HeroRow index)
{
    SDL_Rect row = { FLIP_PAGE_MARGIN, TOP + (int)index * OWN_ROW_HEIGHT, LIST_WIDTH, OWN_ROW_HEIGHT - 4 };
    bool focused = (int)index == own.selected;
    bool changes = index != ROW_NAME && index != ROW_GO_ON && can_change(index);
    int x;

    if (index == ROW_GO_ON) {
        row.y += 10;
        row.h = 36;
        if (focused) {
            flip_focus(&row);
        }
        flip_text(row.x + 10, row.y + 5, FLIP_TEXT_READ, flip_color_gold, own_value(index));
        return;
    }

    if (focused) {
        flip_focus(&row);
    }
    flip_text(row.x + 10, row.y + 3, FLIP_TEXT_LABEL, flip_color_muted, own_label(index));
    x = row.x + 10;
    if (focused && changes) {
        // Angle brackets, for left and right.
        x = flip_text(x, row.y + 21, FLIP_TEXT_READ, flip_color_gold, "\x8B ");
        flip_text(row.x + row.w - 14, row.y + 21, FLIP_TEXT_READ, flip_color_gold, "\x9B");
    }
    draw_name(x, row.y + 21, row.x + row.w - 18 - x, own_value(index));
}

static void own_draw(void)
{
    static const char* const actions[ROW_COUNT] = { "Type a name", "Next", "Next", "Change", "List", "Go on" };
    FlipHint hints[] = {
        { FLIP_A, can_change((HeroRow)own.selected) ? actions[own.selected] : "" },
        { FLIP_X, "Explain" },
        { FLIP_START, "Go on" },
        { FLIP_B, "Back" },
        { 0, NULL },
    };
    int index;

    flip_page_begin("Your own character", NULL);
    for (index = 0; index < ROW_COUNT; index++) {
        draw_own_row(index);
    }
    draw_own(own_title(), own_text());
    flip_page_hints(hints);
}

static void own_guide(void)
{
    flip_guide_dpad("Move, left and right to change it");
    flip_guide_button(FLIP_A, "Change it, or see them all in a list", NULL);
    flip_guide_button(FLIP_Y, "The one before", NULL);
    flip_guide_button(FLIP_X, "Explain it", NULL);
    flip_guide_button(FLIP_START, "Go on to skills", NULL);
    flip_guide_button(FLIP_B, "Back", NULL);
}

static void own_describe(char* text, size_t size)
{
    int64_t obj = player_get_local_pc_obj();

    SDL_snprintf(text,
        size,
        "row=%d health=%d/%d fatigue=%d/%d name=%s race=%s gender=%s background=%s portrait=%d",
        own.selected,
        object_hp_current(obj),
        object_hp_max(obj),
        critter_fatigue_current(obj),
        critter_fatigue_max(obj),
        mainmenu_ui_new_char_name(),
        race_text(obj),
        gender_text(obj),
        background_name(obj),
        portrait_get(obj));
}

const FlipLayer flip_own_hero_layer = {
    .name = "own-hero",
    .active = own_is_active,
    .view = FLIP_VIEW_WHOLE,
    .stick_steps = true,
    .press = own_press,
    .step = own_step,
    .draw = own_draw,
    .guide = own_guide,
    .describe = own_describe,
};

// ----- All the backgrounds -----

// The list next to what each one does. The one in focus is tried on, so that the
// abilities are what they would be.

#define BACKGROUNDS_MAX 200

static int backgrounds[BACKGROUNDS_MAX];
static int background_count;
static FlipList background_list;

// To go back to.
static int background_before;

static const FlipLayer backgrounds_layer;

static void try_background(int background)
{
    int64_t obj = player_get_local_pc_obj();

    background_clear(obj);
    background_set(obj, background, background_get_description(background));
    make_well();
    flip_redraw();
}

// Only those that this race and gender can have.
static void choose_background(void)
{
    int64_t obj = player_get_local_pc_obj();
    int background;
    bool more = background_find_first(obj, &background);

    background_before = background_get(obj);
    background_list = (FlipList) { 0 };
    for (background_count = 0; more && background_count < BACKGROUNDS_MAX; background_count++) {
        backgrounds[background_count] = background;
        if (background == background_before) {
            background_list.selected = background_count;
        }
        more = background_find_next(obj, &background);
    }

    if (background_count > 0) {
        flip_layer_open(&backgrounds_layer);
    }
}

static void backgrounds_step(int dx, int dy)
{
    if (dx == 0 && flip_list_step(&background_list, background_count, dy)) {
        try_background(backgrounds[background_list.selected]);
    }
}

static bool backgrounds_press(FlipButton button)
{
    int64_t obj = player_get_local_pc_obj();

    if (button == FLIP_A) {
        flip_layer_close(&backgrounds_layer);
    } else if (button == FLIP_X) {
        flip_reader_open(background_name(obj), background_text(obj));
    } else if (button == FLIP_B) {
        try_background(background_before);
        flip_layer_close(&backgrounds_layer);
    }

    return true;
}

static void backgrounds_draw(void)
{
    static const FlipHint hints[] = {
        { FLIP_A, "Choose" },
        { FLIP_X, "Explain" },
        { FLIP_B, "Back" },
        { 0, NULL },
    };
    int64_t obj = player_get_local_pc_obj();
    SDL_Rect area = { FLIP_PAGE_MARGIN, TOP, LIST_WIDTH, READY_SHOWN * READY_ROW_HEIGHT };
    int index;

    flip_page_begin("Background", NULL);
    flip_list_follow(&background_list, background_count, READY_SHOWN);
    for (index = background_list.first; index < SDL_min(background_count, background_list.first + READY_SHOWN); index++) {
        SDL_Rect row = { area.x, area.y + (index - background_list.first) * READY_ROW_HEIGHT, area.w - 10, READY_ROW_HEIGHT };
        const char* name = background_description_get_name(background_get_description(backgrounds[index]));

        if (index == background_list.selected) {
            flip_focus(&row);
        }
        draw_name(row.x + 10, row.y + 3, row.w - 16, name);
    }
    flip_list_scrollbar(&area, &background_list, background_count, READY_SHOWN);

    draw_own(background_name(obj), background_text(obj));
    flip_page_hints(hints);
}

static void backgrounds_guide(void)
{
    flip_guide_dpad("Move, and see what it changes");
    flip_guide_button(FLIP_A, "Choose it", NULL);
    flip_guide_button(FLIP_X, "Explain it", NULL);
    flip_guide_button(FLIP_B, "Back, with the one you had", NULL);
}

static void backgrounds_describe(char* text, size_t size)
{
    SDL_snprintf(text, size, "row=%d count=%d focus=%s", background_list.selected, background_count, background_name(player_get_local_pc_obj()));
}

static const FlipLayer backgrounds_layer = {
    .name = "backgrounds",
    .view = FLIP_VIEW_WHOLE,
    .stick_steps = true,
    .press = backgrounds_press,
    .step = backgrounds_step,
    .draw = backgrounds_draw,
    .guide = backgrounds_guide,
    .describe = backgrounds_describe,
};
