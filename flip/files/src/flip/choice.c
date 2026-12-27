#include "flip/guide.h"
#include "flip/layer.h"
#include "flip/page.h"
#include "flip/view.h"

// A few things to choose from, in the middle of the screen.

#define ROW_HEIGHT 32
#define PADDING 16
#define ROWS_SHOWN 11
#define MIN_WIDTH 260
#define COST_GAP 20

typedef struct Choice {
    int value;
    char label[FLIP_CHOICE_LENGTH];
    char cost[40];
    char blocker[80];
} Choice;

static char title[120];
static char body[400];
static Choice choices[FLIP_CHOICE_MAX];
static int choice_count;
static void (*on_chosen)(int value);
static FlipList list;

static const FlipLayer choice_layer;

void flip_choice_begin(const char* new_title)
{
    SDL_strlcpy(title, new_title, sizeof(title));
    body[0] = '\0';
    choice_count = 0;
    list = (FlipList) { 0 };
}

void flip_choice_add(int value, const char* label)
{
    flip_choice_add_with(value, label, "", "");
}

void flip_choice_add_with(int value, const char* label, const char* cost, const char* blocker)
{
    Choice* choice = &(choices[choice_count]);

    if (choice_count < FLIP_CHOICE_MAX) {
        choice->value = value;
        SDL_strlcpy(choice->label, label, sizeof(choice->label));
        SDL_strlcpy(choice->cost, cost, sizeof(choice->cost));
        SDL_strlcpy(choice->blocker, blocker, sizeof(choice->blocker));
        choice_count++;
    }
}

void flip_choice_focus(int value)
{
    int index;

    for (index = 0; index < choice_count; index++) {
        if (choices[index].value == value) {
            list.selected = index;
        }
    }
}

void flip_choice_text(const char* new_text)
{
    SDL_strlcpy(body, new_text, sizeof(body));
}

void flip_choice_open(void (*chosen)(int value))
{
    if (choice_count > 0) {
        on_chosen = chosen;
        flip_layer_open(&choice_layer);
    }
}

// ----- Asking -----

#define ANSWER_NO 0
#define ANSWER_YES 1

static void (*on_yes)(void);

static void answered(int answer)
{
    if (answer == ANSWER_YES) {
        on_yes();
    }
}

void flip_ask(const char* new_title, const char* new_text, const char* no, const char* yes, void (*go_on)(void))
{
    on_yes = go_on;
    flip_choice_begin(new_title);
    flip_choice_text(new_text);
    flip_choice_add(ANSWER_NO, no);
    flip_choice_add(ANSWER_YES, yes);
    flip_choice_open(answered);
}

void flip_ask_likely(const char* new_title, const char* new_text, const char* no, const char* yes, void (*go_on)(void))
{
    flip_ask(new_title, new_text, no, yes, go_on);
    flip_choice_focus(ANSWER_YES);
}

// ----- Buttons -----

static bool press(FlipButton button)
{
    if (button == FLIP_B) {
        flip_layer_close(&choice_layer);
    } else if (button == FLIP_A && choices[list.selected].blocker[0] == '\0') {
        int value = choices[list.selected].value;

        // First, because what's chosen may open another one.
        flip_layer_close(&choice_layer);
        on_chosen(value);
    }

    return true;
}

static void step(int dx, int dy)
{
    if (dx == 0) {
        flip_list_step(&list, choice_count, dy);
    }
}

// ----- Drawing -----

// Lines much longer than this are hard to follow, and shorter ones make it high.
#define TEXT_WIDTH 420

static int panel_width(void)
{
    int width = SDL_max(MIN_WIDTH, flip_text_width(FLIP_TEXT_TITLE, title));
    int index;

    if (body[0] != '\0') {
        width = SDL_max(width, TEXT_WIDTH);
    }

    for (index = 0; index < choice_count; index++) {
        const Choice* choice = &(choices[index]);
        int row_width = flip_text_width(FLIP_TEXT_READ, choice->label);

        if (choice->cost[0] != '\0') {
            row_width += COST_GAP + flip_text_width(FLIP_TEXT_LABEL, choice->cost);
        }
        width = SDL_max(width, SDL_max(row_width, flip_text_width(FLIP_TEXT_READ, choice->blocker)));
    }

    return SDL_min(width + 2 * PADDING + 24, FLIP_PAGE_WIDTH);
}

static bool any_blocked(void)
{
    int index;

    for (index = 0; index < choice_count; index++) {
        if (choices[index].blocker[0] != '\0') {
            return true;
        }
    }

    return false;
}

static void draw_choice(const Choice* choice, const SDL_Rect* row)
{
    SDL_Color color = choice->blocker[0] == '\0' ? flip_color_text : flip_color_muted;
    int right = row->x + row->w - 6;

    if (choice->cost[0] != '\0') {
        right -= flip_text_width(FLIP_TEXT_LABEL, choice->cost);
        flip_text(right, row->y + 7, FLIP_TEXT_LABEL, flip_color_muted, choice->cost);
        right -= COST_GAP / 2;
    }
    flip_text_fitted(row->x + 10, row->y + 4, right - row->x - 10, FLIP_TEXT_READ, color, choice->label);
}

static void draw(void)
{
    const char* blocker = choices[list.selected].blocker;
    int reason_height = any_blocked() ? ROW_HEIGHT : 0;
    int shown = SDL_min(choice_count, ROWS_SHOWN - (reason_height > 0 ? 1 : 0));
    int title_height = flip_text_line_height(FLIP_TEXT_TITLE) + 6;
    int width = panel_width();
    int text_height = body[0] != '\0' ? flip_text_block_height(width - 2 * PADDING, FLIP_TEXT_READ, body) + 12 : 0;
    SDL_Rect panel = { 0, 0, width, 2 * PADDING + title_height + text_height + shown * ROW_HEIGHT + reason_height };
    SDL_Rect row;
    SDL_Rect area;
    int index;

    panel.x = (FLIP_SCREEN_WIDTH - panel.w) / 2;
    panel.y = (FLIP_PAGE_BOTTOM - panel.h) / 2;
    flip_dim();
    flip_panel(&panel);
    flip_text_fitted(panel.x + PADDING, panel.y + PADDING - 2, panel.w - 2 * PADDING, FLIP_TEXT_TITLE, flip_color_gold, title);
    if (text_height > 0) {
        flip_text_block(panel.x + PADDING, panel.y + PADDING + title_height, panel.w - 2 * PADDING, FLIP_TEXT_READ, flip_color_text, body);
    }

    flip_list_follow(&list, choice_count, shown);
    area = (SDL_Rect) { panel.x + 10, panel.y + PADDING + title_height + text_height, panel.w - 20, shown * ROW_HEIGHT };
    for (index = 0; index < shown; index++) {
        row = (SDL_Rect) { area.x, area.y + index * ROW_HEIGHT, area.w - 8, ROW_HEIGHT };
        if (list.first + index == list.selected) {
            flip_focus(&row);
        }
        draw_choice(&(choices[list.first + index]), &row);
    }
    flip_list_scrollbar(&area, &list, choice_count, shown);

    flip_text_fitted(panel.x + PADDING,
        area.y + area.h + 8,
        panel.w - 2 * PADDING,
        FLIP_TEXT_READ,
        flip_color_fair,
        blocker);

    flip_page_hints((FlipHint[]) {
        { FLIP_A, blocker[0] == '\0' ? "Choose" : "" },
        { FLIP_B, "Back" },
        { 0, NULL },
    });
}

static void guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, "Choose", NULL);
    flip_guide_button(FLIP_B, "Back", NULL);
}

static void describe(char* text, size_t size)
{
    SDL_snprintf(text, size, "text=%s title=%s cost=%s blocked=%s focus=%s",
        body,
        title,
        choices[list.selected].cost,
        choices[list.selected].blocker,
        choices[list.selected].label);
}

static const FlipLayer choice_layer = {
    .name = "choice",
    .still = FLIP_STILL_IN_FIGHT,
    .stick_steps = true,
    .press = press,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
