#include <stdio.h>
#include <string.h>

#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/page.h"
#include "flip/view.h"
#include "flip/windows.h"
#include "ui/logbook_ui.h"

// The logbook: quests, rumors and everything else worth remembering, as one
// long column instead of two small pages.

#define TABS_Y (FLIP_PAGE_TOP + 1)
#define LIST_Y (TABS_Y + 36)
#define LIST_HEIGHT (FLIP_PAGE_BOTTOM - LIST_Y)
#define TEXT_X (FLIP_PAGE_MARGIN + 8)
#define TEXT_WIDTH (FLIP_PAGE_WIDTH - 24)
#define ROW_GAP 10

#define ENTRY_MAX 3000
// As long as a line in the game's files can be.
#define TEXT_LENGTH 10000
#define LINES_SHOWN 20
#define STORY_LINES 200

// Quests come first, because that's what one looks up most. The numbers are the
// window's own.
typedef enum Tab {
    TAB_QUESTS = 1,
    TAB_RUMORS = 0,
    TAB_REPUTATION = 2,
    TAB_BLESSINGS = 3,
    TAB_KILLS = 4,
    TAB_BACKGROUND = 5,
    TAB_KEYS = 6,
} Tab;

#define TAB_COUNT 7

static const Tab tabs[TAB_COUNT] = {
    TAB_QUESTS,
    TAB_RUMORS,
    TAB_REPUTATION,
    TAB_BLESSINGS,
    TAB_KILLS,
    TAB_BACKGROUND,
    TAB_KEYS,
};

static const char* const tab_names[TAB_COUNT] = {
    "Quests",
    "Rumors",
    "Reputation",
    "Blessings",
    "Kills",
    "Background",
    "Keys",
};

// The first two lines of the kills that aren't one: a gap and a heading.
#define KILLS_GAP 7
#define KILLS_HEADING 8

// Which part is shown, as an index into `tabs`.
static int part;
static FlipList list;

// The window's entries in the order we show them.
static int order[ENTRY_MAX];
static int count;

// The background is one text. Its lines are scrolled through.
static FlipLine story[STORY_LINES];
static int story_count;

static Tab tab(void)
{
    return tabs[part];
}

// ----- What's in it -----

static bool is_open_quest(int index)
{
    LogbookUiState state = logbook_ui_state_get(index);

    return state == LOGBOOK_UI_STATE_ACTIVE || state == LOGBOOK_UI_STATE_PLAIN;
}

static void add_newest_first(bool open_quests)
{
    int index;

    for (index = SDL_min(logbook_ui_count_get(), ENTRY_MAX) - 1; index >= 0; index--) {
        if (tab() != TAB_QUESTS || is_open_quest(index) == open_quests) {
            order[count++] = index;
        }
    }
}

static void add_in_order(void)
{
    int entries = SDL_min(logbook_ui_count_get(), ENTRY_MAX);
    int index;

    for (index = 0; index < entries; index++) {
        // The heading for injuries only makes sense if there are any.
        if (tab() == TAB_KILLS && (index == KILLS_GAP || (index == KILLS_HEADING && entries == KILLS_HEADING + 1))) {
            continue;
        }
        order[count++] = index;
    }
}

static void read_story(void)
{
    const char* text = logbook_ui_background_get();

    text += strspn(text, " \n");
    story_count = SDL_min(flip_text_wrap(FLIP_TEXT_READ, TEXT_WIDTH, text, story, STORY_LINES), STORY_LINES);
}

static void read_part(void)
{
    logbook_ui_tab_set(tab());
    list = (FlipList) { 0 };
    count = 0;
    story_count = 0;

    switch (tab()) {
    case TAB_QUESTS:
        add_newest_first(true);
        add_newest_first(false);
        break;
    case TAB_KILLS:
    case TAB_KEYS:
        add_in_order();
        break;
    case TAB_BACKGROUND:
        read_story();
        break;
    default:
        add_newest_first(true);
        break;
    }

    flip_redraw();
}

// Whether the page was closed since, and not only covered by the guide.
static bool is_fresh = true;

static void leave(void)
{
    is_fresh = !logbook_ui_is_created();
}

static void enter(void)
{
    static bool opened_before;
    FlipList kept = list;
    int kept_part = part;
    int index;

    if (opened_before) {
        for (index = 0; index < TAB_COUNT; index++) {
            if ((int)tabs[index] == logbook_ui_tab_get()) {
                part = index;
            }
        }
    }

    opened_before = true;
    read_part();

    // Back from the guide or a long entry, it's still the same one.
    if (!is_fresh && part == kept_part) {
        list = kept;
    }
    is_fresh = false;
}

// ----- An entry -----

typedef struct Entry {
    // The date, and how a quest is going. Empty if it has none.
    char heading[120];
    char text[TEXT_LENGTH];
    SDL_Color color;
} Entry;

static bool has_date(void)
{
    return tab() != TAB_KILLS && tab() != TAB_KEYS;
}

static const char* state_name(LogbookUiState state)
{
    if (state != LOGBOOK_UI_STATE_OVER) {
        return "";
    }

    return tab() == TAB_KILLS ? "Healed" : "Proven false";
}

static SDL_Color state_color(LogbookUiState state)
{
    switch (state) {
    case LOGBOOK_UI_STATE_DONE:
        return flip_color_good;
    case LOGBOOK_UI_STATE_FAILED:
    case LOGBOOK_UI_STATE_CURSE:
        return flip_color_poor;
    case LOGBOOK_UI_STATE_OVER:
        return flip_color_muted;
    default:
        return flip_color_gold;
    }
}

// `row` is its place in what we show.
static const Entry* entry_at(int row)
{
    static Entry entry;
    LogbookUiState state = logbook_ui_state_get(order[row]);
    char* rest;

    logbook_ui_text_get(order[row], entry.text, sizeof(entry.text));
    entry.heading[0] = '\0';
    entry.color = state_color(state);

    rest = strchr(entry.text, '\n');
    if (has_date() && rest != NULL) {
        *rest = '\0';
        SDL_strlcpy(entry.heading, entry.text, sizeof(entry.heading));
        memmove(entry.text, rest + 1, strlen(rest + 1) + 1);
    }
    SDL_strlcat(entry.heading, state_name(state), sizeof(entry.heading));

    return &entry;
}

static int whole_height(int row)
{
    const Entry* entry = entry_at(row);
    int height = flip_text_block_height(TEXT_WIDTH, FLIP_TEXT_READ, entry->text) + ROW_GAP;

    return entry->heading[0] != '\0' ? height + flip_text_line_height(FLIP_TEXT_LABEL) : height;
}

static int entry_height(int row)
{
    return SDL_min(whole_height(row), LIST_HEIGHT);
}

// Whether the entry in focus has more to it than fits on the page.
static bool is_cut_off(void)
{
    return tab() != TAB_BACKGROUND && list.selected < count && whole_height(list.selected) > LIST_HEIGHT;
}

static void read_all(void)
{
    const Entry* entry;

    if (is_cut_off()) {
        entry = entry_at(list.selected);
        flip_reader_open(entry->heading[0] != '\0' ? entry->heading : tab_names[part], entry->text);
    }
}

// ----- Buttons -----

static int story_shown(void)
{
    return SDL_min(story_count, LIST_HEIGHT / flip_text_line_height(FLIP_TEXT_READ));
}

static void scroll_story(int by)
{
    int first = SDL_clamp(list.first + by, 0, story_count - story_shown());

    if (first != list.first) {
        list.first = first;
        flip_redraw();
    }
}

static void step(int dx, int dy)
{
    if (dx != 0) {
        part = (part + dx + TAB_COUNT) % TAB_COUNT;
        read_part();
    } else if (tab() == TAB_BACKGROUND) {
        scroll_story(dy);
    } else {
        flip_list_step(&list, count, dy);
    }
}

static bool press(FlipButton button)
{
    switch (button) {
    case FLIP_X:
        read_all();
        break;
    case FLIP_B:
    case FLIP_START:
        logbook_ui_close();
        break;
    case FLIP_L1:
    case FLIP_R1:
        flip_window_switch(FLIP_WINDOW_LOGBOOK, button == FLIP_L1 ? -1 : 1);
        break;
    default:
        break;
    }

    return true;
}

// ----- Drawing -----

static void draw_story(void)
{
    SDL_Rect area = { FLIP_PAGE_MARGIN, LIST_Y, FLIP_PAGE_WIDTH, LIST_HEIGHT };
    int line_height = flip_text_line_height(FLIP_TEXT_READ);
    int index;

    for (index = 0; index < story_shown(); index++) {
        flip_text_line(TEXT_X, LIST_Y + index * line_height, FLIP_TEXT_READ, flip_color_text, &(story[list.first + index]));
    }
    flip_list_scrollbar(&area, &list, story_count, story_shown());
}

// As many lines as there's room for.
static void draw_text(const char* text, int y, int bottom, SDL_Color color)
{
    int line_height = flip_text_line_height(FLIP_TEXT_READ);
    FlipLine lines[LINES_SHOWN];
    int lines_count = SDL_min(flip_text_wrap(FLIP_TEXT_READ, TEXT_WIDTH, text, lines, LINES_SHOWN), LINES_SHOWN);
    int index;

    for (index = 0; index < lines_count && y + line_height <= bottom; index++) {
        flip_text_line(TEXT_X, y, FLIP_TEXT_READ, color, &(lines[index]));
        y += line_height;
    }
}

static void draw_entry(int row, int y, int height)
{
    const Entry* entry = entry_at(row);
    int bottom = y + height;
    SDL_Rect mark = { FLIP_PAGE_MARGIN, y, FLIP_PAGE_WIDTH - 10, height - 4 };

    if (row == list.selected) {
        flip_focus(&mark);
    }

    y += 2;
    if (entry->heading[0] != '\0') {
        flip_text(TEXT_X, y, FLIP_TEXT_LABEL, row == list.selected ? flip_color_text : entry->color, entry->heading);
        y += flip_text_line_height(FLIP_TEXT_LABEL);
    }
    draw_text(entry->text,
        y,
        bottom,
        logbook_ui_state_get(order[row]) == LOGBOOK_UI_STATE_OVER ? flip_color_muted : flip_color_text);
}

static void draw_entries(void)
{
    SDL_Rect area = { FLIP_PAGE_MARGIN, LIST_Y, FLIP_PAGE_WIDTH, LIST_HEIGHT };
    int shown = flip_list_follow_heights(&list, count, LIST_HEIGHT, entry_height);
    int y = LIST_Y;
    int row;

    if (count == 0) {
        flip_text(TEXT_X, LIST_Y, FLIP_TEXT_READ, flip_color_muted, "Nothing yet");
    }

    for (row = list.first; row < list.first + shown; row++) {
        int height = entry_height(row);

        draw_entry(row, y, height);
        y += height;
    }
    flip_list_scrollbar(&area, &list, count, shown);
}

static void draw(void)
{
    flip_page_begin_window(FLIP_WINDOW_LOGBOOK);
    flip_page_tabs(TABS_Y, tab_names, TAB_COUNT, part);

    if (tab() == TAB_BACKGROUND) {
        draw_story();
    } else {
        draw_entries();
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_X, is_cut_off() ? "Read it all" : "" },
        { FLIP_RIGHT, "Next part" },
        { FLIP_B, "Close" },
        { 0, NULL },
    });
}

static void guide(void)
{
    flip_guide_dpad("Move, left and right to another part");
    if (is_cut_off()) {
        flip_guide_button(FLIP_X, "Read it all", NULL);
    }
    flip_guide_pair(FLIP_L1, FLIP_R1, "Character, schematics, map...", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    const Entry* entry;

    if (tab() == TAB_BACKGROUND || count == 0) {
        SDL_snprintf(text, size, "tab=%s count=%d row=%d", tab_names[part], tab() == TAB_BACKGROUND ? story_count : 0, list.first);
        return;
    }

    entry = entry_at(SDL_clamp(list.selected, 0, count - 1));
    SDL_snprintf(text, size, "tab=%s count=%d row=%d cut=%d heading=%s focus=%.200s", tab_names[part], count, list.selected, is_cut_off(), entry->heading, entry->text);
}

const FlipLayer flip_logbook_layer = {
    .name = "logbook",
    .still = FLIP_STILL_IN_FIGHT,
    .active = logbook_ui_is_created,
    .view = FLIP_VIEW_WHOLE,
    .stick_steps = true,
    .enter = enter,
    .leave = leave,
    .press = press,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
