#include <stdio.h>
#include <string.h>

#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/items.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/party.h"
#include "flip/story.h"
#include "flip/view.h"
#include "flip/windows.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/player.h"
#include "game/proto.h"
#include "game/tech.h"
#include "ui/schematic_ui.h"

// Everything the hero or a follower knows how to build, in one list by
// discipline, with what it takes and whether that's there.

#define TABS_Y (FLIP_PAGE_TOP + 1)
#define LIST_Y (TABS_Y + 36)
#define LIST_HEIGHT (FLIP_PAGE_BOTTOM - LIST_Y)
#define LIST_WIDTH 262
#define ROW_HEIGHT 28
#define HEADING_HEIGHT 22
#define RIGHT_X 288
#define RIGHT_WIDTH (640 - RIGHT_X - FLIP_PAGE_MARGIN)
#define PICTURE_HEIGHT 118
#define PART_HEIGHT 58
#define PARTS_Y (FLIP_PAGE_BOTTOM - 2 * PART_HEIGHT)
#define PICTURE_Y (PARTS_Y - PICTURE_HEIGHT - 6)

#define SCHEMATIC_MAX 300

typedef enum Tab {
    TAB_LEARNED,
    TAB_FOUND,
    TAB_COUNT,
} Tab;

static const char* const tab_names[TAB_COUNT] = { "Learned", "Found" };

// How often to look whether something has changed, such as what they carry.
#define LOOK_EVERY 0.4f

static Tab tab;
static FlipList lists[TAB_COUNT];

// Finding out what's there means searching the pack for every part, so the list
// is only read again when something has changed.
typedef struct Row {
    int schematic;
    int tech;
    char name[80];

    // Whether everything it takes is there.
    bool ready;
} Row;

static Row rows[SCHEMATIC_MAX];
static int count;
static Uint64 seen;
static float look_in;

// The owner, if they're one of us, who may leave. Somebody met on the way never
// was.
static int64_t member_obj;

static int64_t who(void)
{
    return schematic_ui_owner_get();
}

static bool is_active(void)
{
    return who() != OBJ_HANDLE_NULL;
}

// One of the two things that something is built from.
typedef struct Part {
    // How it looks. This is the prototype, not the thing in the pack.
    int64_t proto_obj;
    char name[120];
    bool there;
    int tech;
    int needed;
    int has;
} Part;

// Everything about the one in focus. `schematic` is -1 until it's read.
typedef struct Details {
    int schematic;
    SchematicInfo info;
    Part first;
    Part second;
} Details;

static Details details = { -1 };

static int selected(void)
{
    return count > 0 ? rows[lists[tab].selected].schematic : -1;
}

// ----- What it takes -----

// Some parts can be one of several things. The first one that's there counts, as
// in the window.
static int64_t find_part(const int* alternatives, bool* there)
{
    int index;

    for (index = 0; index < 3; index++) {
        int64_t proto_obj = proto_get_by_description(alternatives[index]);

        if (item_find_by_proto(who(), proto_obj, 0x7) != OBJ_HANDLE_NULL) {
            *there = true;
            return proto_obj;
        }
    }

    *there = false;
    return proto_get_by_description(alternatives[0]);
}

static void part_name(const int* alternatives, const Part* part, char* name, size_t size)
{
    char other[120];
    int index;

    object_examine(part->proto_obj, part->proto_obj, other);
    SDL_strlcpy(name, other, size);

    // What else would do, while it's missing.
    for (index = 1; index < 3 && !part->there; index++) {
        if (alternatives[index] != alternatives[index - 1]) {
            int64_t proto_obj = proto_get_by_description(alternatives[index]);

            object_examine(proto_obj, proto_obj, other);
            SDL_strlcat(name, " or ", size);
            SDL_strlcat(name, other, size);
        }
    }
}

static Part read_part(int schematic, const int* alternatives)
{
    Part part;
    int complexity;

    part.proto_obj = find_part(alternatives, &part.there);
    part_name(alternatives, &part, part.name, sizeof(part.name));

    part.tech = obj_field_int32_get(part.proto_obj, OBJ_F_ITEM_DISCIPLINE);
    complexity = -obj_field_int32_get(part.proto_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY);
    part.needed = tech_component_level_required(part.tech, schematic_ui_tech_get(schematic), complexity);
    part.has = tech_degree_level_get(who(), part.tech);

    return part;
}

static Details read_details(int schematic)
{
    Details read = { schematic };

    schematic_ui_info_get(schematic, &(read.info));
    read.first = read_part(schematic, read.info.item1);
    read.second = read_part(schematic, read.info.item2);

    return read;
}

static bool is_enough(const Part* part)
{
    return part->there && part->has >= part->needed;
}

static Row read_row(int schematic)
{
    Details read = read_details(schematic);
    Row row = { schematic, schematic_ui_tech_get(schematic) };

    SDL_strlcpy(row.name, schematic_ui_text_get(read.info.name), sizeof(row.name));
    row.ready = is_enough(&(read.first)) && is_enough(&(read.second));

    return row;
}

static const Details* focused_details(void)
{
    if (details.schematic != selected()) {
        details = read_details(selected());
    }

    return &details;
}

// ----- Buttons -----

// A number that changes with whatever the list depends on.
static Uint64 mark_now(void)
{
    Uint64 mark = flip_items_mark(who());
    int tech;

    for (tech = 0; tech < TECH_COUNT; tech++) {
        mark = mark * 31 + (Uint64)tech_degree_level_get(who(), tech);
    }

    return mark;
}

static void refresh(void)
{
    static int schematics[SCHEMATIC_MAX];
    int index;

    count = schematic_ui_known(tab == TAB_FOUND, schematics, SCHEMATIC_MAX);
    for (index = 0; index < count; index++) {
        rows[index] = read_row(schematics[index]);
    }

    lists[tab].selected = SDL_clamp(lists[tab].selected, 0, SDL_max(count - 1, 0));
    details.schematic = -1;
    seen = mark_now();
    look_in = LOOK_EVERY;
    flip_redraw();
}

static void enter(void)
{
    if (flip_party_has(who())) {
        member_obj = who();
    }
    refresh();
}

static void tick(float seconds)
{
    if (who() == member_obj && !flip_party_has(who())) {
        schematic_ui_close();
        return;
    }

    look_in -= seconds;
    if (look_in <= 0) {
        look_in = LOOK_EVERY;
        if (mark_now() != seen) {
            refresh();
        }
    }
}

static void build(void)
{
    schematic_ui_show(tab == TAB_FOUND, selected());
    schematic_ui_combine();
    refresh();
}

static int64_t item_for(const Part* part)
{
    return part->there ? item_find_by_proto(who(), part->proto_obj, 0x7) : OBJ_HANDLE_NULL;
}

// If the story needs one of the parts, it's up to the player. First comes the
// question about the first part, and then the one about the second.
static void ask_about_second(void)
{
    int64_t first_obj = item_for(&(focused_details()->first));
    int64_t second_obj = item_for(&(focused_details()->second));

    if (second_obj == OBJ_HANDLE_NULL || !flip_story_asks_after(second_obj, first_obj, "Build with it", build)) {
        build();
    }
}

static void ask_about_first(void)
{
    int64_t first_obj = item_for(&(focused_details()->first));

    if (first_obj == OBJ_HANDLE_NULL || !flip_story_asks(first_obj, "Build with it", ask_about_second)) {
        ask_about_second();
    }
}

static void combine(void)
{
    if (count == 0) {
        return;
    }

    // Otherwise the game says what's missing, and uses up nothing.
    if (!rows[lists[tab].selected].ready) {
        build();
        return;
    }

    ask_about_first();
}

static void explain(void)
{
    if (count > 0) {
        flip_reader_open(rows[lists[tab].selected].name, schematic_ui_text_get(focused_details()->info.description));
    }
}

static void go_to_follower(int by)
{
    int64_t next_obj = flip_party_next(who(), by);

    if (next_obj != who()) {
        schematic_ui_close();
        schematic_ui_toggle(next_obj, player_get_local_pc_obj());
        lists[TAB_LEARNED] = (FlipList) { 0 };
        lists[TAB_FOUND] = (FlipList) { 0 };
        tab = TAB_LEARNED;
        enter();
    }
}

static bool press(FlipButton button)
{
    switch (button) {
    case FLIP_A:
    case FLIP_Y:
        combine();
        break;
    case FLIP_X:
        explain();
        break;
    case FLIP_B:
    case FLIP_START:
        schematic_ui_close();
        break;
    case FLIP_L1:
    case FLIP_R1:
        flip_window_switch(FLIP_WINDOW_SCHEMATICS, button == FLIP_L1 ? -1 : 1);
        break;
    case FLIP_L2:
    case FLIP_R2:
        go_to_follower(button == FLIP_L2 ? -1 : 1);
        break;
    default:
        break;
    }

    return true;
}

static void step(int dx, int dy)
{
    if (dx != 0) {
        tab = (tab + 1) % TAB_COUNT;
        refresh();
    } else {
        flip_list_step(&(lists[tab]), count, dy);
    }
}

// ----- Drawing -----

static bool starts_discipline(int row)
{
    return row == 0 || rows[row].tech != rows[row - 1].tech;
}

static int row_height(int row)
{
    return starts_discipline(row) ? HEADING_HEIGHT + ROW_HEIGHT : ROW_HEIGHT;
}

static void draw_row(int row, int y)
{
    SDL_Rect mark = { FLIP_PAGE_MARGIN, y, LIST_WIDTH - 8, ROW_HEIGHT };

    if (starts_discipline(row)) {
        flip_text(FLIP_PAGE_MARGIN + 4, y + 1, FLIP_TEXT_LABEL, flip_color_gold, tech_discipline_name_get(rows[row].tech));
        mark.y += HEADING_HEIGHT;
    }

    if (row == lists[tab].selected) {
        flip_focus(&mark);
    }

    flip_text_fitted(mark.x + 8,
        mark.y + 1,
        mark.w - 14,
        FLIP_TEXT_READ,
        rows[row].ready ? flip_color_good : flip_color_text,
        rows[row].name);
}

static void draw_list(void)
{
    SDL_Rect area = { FLIP_PAGE_MARGIN, LIST_Y, LIST_WIDTH, LIST_HEIGHT };
    int shown = flip_list_follow_heights(&(lists[tab]), count, LIST_HEIGHT, row_height);
    int y = LIST_Y;
    int row;

    for (row = lists[tab].first; row < lists[tab].first + shown; row++) {
        draw_row(row, y);
        y += row_height(row);
    }
    flip_list_scrollbar(&area, &(lists[tab]), count, shown);
}

static void draw_part(const Part* part, int y)
{
    SDL_Rect picture = { RIGHT_X, y + 4, 50, PART_HEIGHT - 8 };
    tig_art_id_t art_id = obj_field_int32_get(part->proto_obj, OBJ_F_ITEM_INV_AID);
    bool able = part->has >= part->needed;
    int x = RIGHT_X + 60;
    char text[100];

    if (part->there) {
        flip_picture(&picture, art_id);
    } else {
        flip_picture_dimmed(&picture, art_id);
    }

    flip_text_fitted(x, y + 3, 640 - FLIP_PAGE_MARGIN - x, FLIP_TEXT_READ, flip_color_text, part->name);

    x = flip_text(x, y + 30, FLIP_TEXT_LABEL, part->there ? flip_color_good : flip_color_poor, part->there ? "You have it" : "Missing");
    if (part->needed > 0) {
        snprintf(text, sizeof(text), able ? "%s %d" : "%s %d, has %d", tech_discipline_name_get(part->tech), part->needed, part->has);
        flip_text_fitted(x + 14, y + 30, 640 - FLIP_PAGE_MARGIN - x - 14, FLIP_TEXT_LABEL, able ? flip_color_good : flip_color_poor, text);
    }
}

static void draw_picture(int art_num)
{
    SDL_Rect picture = { RIGHT_X, PICTURE_Y, RIGHT_WIDTH, PICTURE_HEIGHT };
    tig_art_id_t art_id;

    if (tig_art_interface_id_create(art_num, 0, 0, 0, &art_id) == TIG_OK) {
        flip_picture(&picture, art_id);
    }
}

static void draw_details(void)
{
    int line_height = flip_text_line_height(FLIP_TEXT_READ);
    const Details* shown = focused_details();
    FlipLine lines[8];
    char makes[40];
    int width = RIGHT_WIDTH;
    int lines_count;
    int index;
    int y = LIST_Y;

    if (shown->info.qty > 1) {
        snprintf(makes, sizeof(makes), "makes %d", shown->info.qty);
        width -= flip_text_width(FLIP_TEXT_LABEL, makes);
        flip_text(RIGHT_X + width, y + 6, FLIP_TEXT_LABEL, flip_color_good, makes);
        width -= 12;
    }
    flip_text_fitted(RIGHT_X, y, width, FLIP_TEXT_TITLE, flip_color_gold, rows[lists[tab].selected].name);
    y += flip_text_line_height(FLIP_TEXT_TITLE) + 2;

    lines_count = SDL_min(flip_text_wrap(FLIP_TEXT_READ, RIGHT_WIDTH, schematic_ui_text_get(shown->info.description), lines, 8), 8);
    for (index = 0; index < lines_count && y + line_height <= PICTURE_Y; index++) {
        flip_text_line(RIGHT_X, y, FLIP_TEXT_READ, flip_color_text, &(lines[index]));
        y += line_height;
    }

    draw_picture(shown->info.art_num);
    draw_part(&(shown->first), PARTS_Y);
    draw_part(&(shown->second), PARTS_Y + PART_HEIGHT);
}

static void draw_nothing(void)
{
    static const char* const why[TAB_COUNT] = {
        "Nothing learned yet. Every step in a discipline of Technology, on the character sheet, teaches how to build something.",
        "Nothing found yet. Shops sell schematics, and some lie around. Use one from the inventory to keep it here.",
    };

    flip_text_block(FLIP_PAGE_MARGIN + 8, LIST_Y + 6, FLIP_PAGE_WIDTH - 16, FLIP_TEXT_READ, flip_color_muted, why[tab]);
}

static void draw(void)
{
    char name[120];
    bool alone = flip_party_next(who(), 1) == who();

    if (who() == player_get_local_pc_obj()) {
        flip_page_begin_window(FLIP_WINDOW_SCHEMATICS);
    } else {
        object_examine(who(), player_get_local_pc_obj(), name);
        flip_page_begin(name, "Schematics");
    }
    flip_page_tabs(TABS_Y, tab_names, TAB_COUNT, tab);

    // On the picture, because the parts say what's left.
    flip_notice_place_beside(RIGHT_X, RIGHT_WIDTH);
    flip_notice_place_above(PARTS_Y - 4);

    if (count > 0) {
        draw_list();
        draw_details();
    } else {
        draw_nothing();
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_A, count > 0 && rows[lists[tab].selected].ready ? "Build" : "" },
        { FLIP_X, count > 0 ? "Explain" : "" },
        { FLIP_RIGHT, tab == TAB_LEARNED ? "Found" : "Learned" },
        { FLIP_R2, alone ? "" : "Someone else" },
        { FLIP_B, "Close" },
        { 0, NULL },
    });
}

static void guide(void)
{
    flip_guide_dpad("Move, left and right: learned, found");
    flip_guide_button(FLIP_A, "Build it", NULL);
    flip_guide_button(FLIP_X, "Explain it", NULL);
    flip_guide_pair(FLIP_L1, FLIP_R1, "Logbook, map, inventory...", NULL);
    flip_guide_pair(FLIP_L2, FLIP_R2, "What a follower can build", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    const Details* shown;

    if (count == 0) {
        SDL_snprintf(text, size, "tab=%s count=0", tab_names[tab]);
        return;
    }

    shown = focused_details();
    SDL_snprintf(text,
        size,
        "tab=%s count=%d row=%d ready=%d makes=%d first=%s second=%s focus=%s",
        tab_names[tab],
        count,
        lists[tab].selected,
        rows[lists[tab].selected].ready,
        shown->info.qty,
        shown->first.name,
        shown->second.name,
        rows[lists[tab].selected].name);
}

const FlipLayer flip_schematics_layer = {
    .name = "schematics",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_active,
    .view = FLIP_VIEW_WHOLE,
    .stick_steps = true,
    .enter = enter,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
