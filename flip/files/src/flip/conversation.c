#include "flip/grounds.h"

#include <string.h>

#include "flip/describe.h"
#include "flip/flip.h"
#include "flip/guide.h"
#include "flip/log.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/panels.h"
#include "flip/pointer.h"
#include "flip/speech.h"
#include "flip/view.h"
#include "game/location.h"
#include "game/object.h"
#include "game/portrait.h"
#include "game/tc.h"
#include "ui/dialog_ui.h"
#include "ui/intgame.h"

// Talking with someone: their words and our replies, in large type at the
// bottom of the screen. The engine decides what's said. We click its own reply
// box, which goes on working out of sight.

#define MAX_REPLIES 5
#define MAX_TEXT 1000
#define MAX_SPEECH_LINES 96
#define MAX_REPLY_LINES 64
#define MAX_PAGES 16

#define TALLEST 356

// From the top of somebody's tile to a little above their head, in the picture.
#define HEAD_ABOVE_TILE 62.0f
#define PADDING_X 20
#define PADDING_Y 9
#define HEADER_HEIGHT 32
#define HINT_HEIGHT 28
#define NUMBER_WIDTH 26
#define REPLY_GAP 6
#define REPLIES_GAP 8
#define SCROLLBAR_WIDTH 6

#define TEXT_WIDTH (FLIP_SCREEN_WIDTH - 2 * PADDING_X)
#define REPLY_WIDTH (TEXT_WIDTH - NUMBER_WIDTH)

// With many long replies, this much of the speech stays above them.
#define LEAST_SPEECH_LINES 3

#define PORTRAIT_SIZE 104

// Someone running around, or tapping through a speech, shouldn't answer by
// accident.
#define START_SECONDS 0.5f
#define SPEECH_SECONDS 0.3f

// If the engine hasn't reacted by then, the answer got lost.
#define ANSWER_SECONDS 1.0f

typedef struct Page {
    int first;
    int count;

    // This many of its lines were on the page before.
    int repeated;
} Page;

typedef struct Reply {
    // It gives something away, pays, or starts a fight.
    bool costs;

    // It ends the conversation.
    bool ends;
    char text[MAX_TEXT];
    FlipLine lines[MAX_REPLY_LINES];
    int line_count;
} Reply;

static char name[80];
static int portrait;

// Whoever has told their name in this conversation.
static int64_t named_obj;

static char speech[MAX_TEXT];
static FlipLine speech_lines[MAX_SPEECH_LINES];
static int speech_line_count;

static Page pages[MAX_PAGES];
static int page_count;
static int page;

static Reply replies[MAX_REPLIES];
static int reply_count;
static int focus;

// How many pixels of the list are above what's shown.
static int scrolled;

// How long the buttons don't answer yet.
static float deaf_seconds;

// Above 0 while the engine hasn't reacted to our answer.
static float answer_seconds;

static bool is_talking;

static int line_height(void)
{
    return flip_text_line_height(FLIP_TEXT_READ);
}

static void keep_focus_in_view(void);

static bool on_last_page(void)
{
    return page == page_count - 1;
}

// ----- The speech, in pages -----

static int reply_height(int index)
{
    return replies[index].line_count * line_height() + REPLY_GAP;
}

static int replies_height(void)
{
    int height = 0;
    int index;

    for (index = 0; index < reply_count; index++) {
        height += reply_height(index);
    }

    return height;
}

static void add_page(int first, int count, int repeated)
{
    if (page_count < MAX_PAGES) {
        pages[page_count++] = (Page) { first, count, repeated };
    }
}

// The replies come with the last page, so that one holds less of the speech.
// If they need most of the room, it repeats the end of the speech.
static void split_into_pages(void)
{
    int room = TALLEST - 2 * PADDING_Y - HEADER_HEIGHT;
    int most = (room - HINT_HEIGHT) / line_height();
    int most_with_replies = (room - REPLIES_GAP - replies_height()) / line_height();
    int read = 0;
    int start;

    most_with_replies = SDL_max(most_with_replies, LEAST_SPEECH_LINES);
    page_count = 0;
    page = 0;

    while (speech_line_count - read > most_with_replies && page_count < MAX_PAGES - 1) {
        int count = SDL_min(most, speech_line_count - read);

        add_page(read, count, 0);
        read += count;
    }

    start = SDL_max(speech_line_count - most_with_replies, 0);
    add_page(start, speech_line_count - start, SDL_max(read - start, 0));
}

// The engine keeps what a reply does as a list, such as "$$-50, in5060, qu1001 2".
static bool costs_something(const char* actions)
{
    const char* at = actions;

    while (at != NULL && *at != '\0') {
        if (!SDL_isalpha(*at) && *at != '$') {
            at++;
            continue;
        }

        // A thing goes to the other one, or with a minus to the hero.
        if (SDL_strncasecmp(at, "in", 2) == 0 && SDL_atoi(at + 2) > 0) {
            return true;
        }
        if (SDL_strncasecmp(at, "$$", 2) == 0 && SDL_atoi(at + 2) < 0) {
            return true;
        }
        if (SDL_strncasecmp(at, "co", 2) == 0) {
            return true;
        }
        at += SDL_min(strlen(at), 2);
    }

    return false;
}

// The original has a note to itself in place of these words.
static const char* own_words(const char* text)
{
    return SDL_strcasecmp(text, "[begin WorldMap]") == 0 ? "Show me on the map." : text;
}

static void load_replies(const DialogState* state)
{
    int index;

    reply_count = SDL_clamp(state->num_options, 0, MAX_REPLIES);

    for (index = 0; index < reply_count; index++) {
        Reply* reply = &(replies[index]);

        reply->costs = costs_something(state->actions[index]) || state->option_response_types[index] == DIALOG_RESPONSE_PAY_MONEY;
        reply->ends = state->option_response_types[index] == DIALOG_RESPONSE_RETURN_TO_SCRIPT
            || state->option_response_types[index] == DIALOG_RESPONSE_RUN_SCRIPT_LINE;
        SDL_strlcpy(reply->text, own_words(state->options[index]), sizeof(reply->text));
        reply->line_count = flip_text_wrap(FLIP_TEXT_READ, REPLY_WIDTH, reply->text, reply->lines, MAX_REPLY_LINES);
        reply->line_count = SDL_clamp(reply->line_count, 1, MAX_REPLY_LINES);
    }
}

// Somebody tapping through a conversation has given away a ring already. So
// what's in focus at first costs nothing, if there's such a reply.
static int first_focus(void)
{
    int index;

    for (index = 0; index < reply_count; index++) {
        if (!replies[index].costs) {
            return index;
        }
    }

    return 0;
}

// The reply that ends it. In the game's files it comes last.
static int farewell(void)
{
    int last = -1;
    int index;

    for (index = reply_count - 1; index >= 0; index--) {
        if (replies[index].costs) {
            continue;
        }
        if (replies[index].ends) {
            return index;
        }
        last = last == -1 ? index : last;
    }

    return last;
}

// ----- Who's speaking -----

static bool has_word(const char* text, const char* word)
{
    const char* at = text;

    while ((at = strstr(at, word)) != NULL) {
        if ((at == text || !SDL_isalpha(at[-1])) && !SDL_isalpha(at[strlen(word)])) {
            return true;
        }
        at++;
    }

    return false;
}

// "I'm Constable Owens", or only "Owens".
static bool tells_name(const char* text, const char* full_name)
{
    const char* space = strrchr(full_name, ' ');
    const char* last = space != NULL ? space + 1 : full_name;

    return full_name[0] != '\0' && (has_word(text, full_name) || (strlen(last) >= 4 && has_word(text, last)));
}

// The engine calls somebody by name only once the first conversation is over.
static void write_name(int64_t npc_obj, const char* words)
{
    char full_name[2000];

    object_examine(npc_obj, npc_obj, full_name);
    if (named_obj == npc_obj || tells_name(words, full_name)) {
        named_obj = npc_obj;
    }

    flip_conversation_name(npc_obj, name, sizeof(name));
}

void flip_conversation_name(int64_t npc_obj, char* text, size_t size)
{
    char full_name[2000];

    if (npc_obj == named_obj) {
        object_examine(npc_obj, npc_obj, full_name);
        SDL_strlcpy(text, full_name, size);
    } else {
        flip_describe_name(npc_obj, text, size);
    }
}

void flip_conversation_changed(void)
{
    const DialogState* state = dialog_ui_local_state();

    if (!flip_enabled() || state == NULL) {
        return;
    }

    write_name(state->npc_obj, state->reply);
    portrait = portrait_get(state->npc_obj);

    memset(replies, 0, sizeof(replies));
    load_replies(state);

    SDL_strlcpy(speech, state->reply, sizeof(speech));
    speech_line_count = flip_text_wrap(FLIP_TEXT_READ, TEXT_WIDTH, speech, speech_lines, MAX_SPEECH_LINES);
    speech_line_count = SDL_min(speech_line_count, MAX_SPEECH_LINES);
    split_into_pages();

    focus = first_focus();
    scrolled = 0;
    answer_seconds = 0.0f;
    deaf_seconds = is_talking ? SPEECH_SECONDS : START_SECONDS;
    is_talking = true;
    keep_focus_in_view();
    flip_redraw();
}

void flip_conversation_answered(const char* text)
{
    if (flip_enabled()) {
        flip_log_speech(OBJ_HANDLE_NULL, "You", own_words(text));
    }
}

// ----- How it's laid out -----

static int panel_height(void)
{
    int height = 2 * PADDING_Y + HEADER_HEIGHT + pages[page].count * line_height();

    if (on_last_page()) {
        height += REPLIES_GAP + replies_height();
    } else {
        height += HINT_HEIGHT;
    }

    return SDL_min(height, TALLEST);
}

static SDL_Rect panel_rect(void)
{
    int height = panel_height();

    return (SDL_Rect) { 0, FLIP_SCREEN_HEIGHT - height, FLIP_SCREEN_WIDTH, height };
}

// The part of the panel that lists the replies.
static SDL_Rect replies_rect(void)
{
    SDL_Rect panel = panel_rect();
    int top = panel.y + PADDING_Y + HEADER_HEIGHT + pages[page].count * line_height() + REPLIES_GAP;

    return (SDL_Rect) { PADDING_X, top, TEXT_WIDTH, panel.y + panel.h - PADDING_Y - top };
}

static int reply_top(int index)
{
    int top = 0;

    while (index > 0) {
        top += reply_height(--index);
    }

    return top;
}

static void keep_focus_in_view(void)
{
    int room = replies_rect().h;
    int top = reply_top(focus);
    int bottom = top + reply_height(focus) - REPLY_GAP;

    // The replies come with the last page.
    if (!on_last_page()) {
        return;
    }

    scrolled = SDL_max(scrolled, bottom - room);
    scrolled = SDL_min(scrolled, top);
}

// ----- Buttons -----

static void turn_page(int by)
{
    page = SDL_clamp(page + by, 0, page_count - 1);
    keep_focus_in_view();
    flip_redraw();
}

// A reply that's taller than its room scrolls until it has been read.
static bool scroll_long_reply(int by)
{
    int room = replies_rect().h;
    int top = reply_top(focus);
    int bottom = top + reply_height(focus) - REPLY_GAP;

    if (by > 0 && bottom > scrolled + room) {
        scrolled = SDL_min(scrolled + 2 * line_height(), bottom - room);
        return true;
    }

    if (by < 0 && top < scrolled) {
        scrolled = SDL_max(scrolled - 2 * line_height(), top);
        return true;
    }

    return false;
}

static void move_focus(int by)
{
    if (!on_last_page() || reply_count == 0) {
        return;
    }

    if (!scroll_long_reply(by)) {
        focus = (focus + by + reply_count) % reply_count;
        keep_focus_in_view();
    }
    flip_redraw();
}

static void go_to_farewell(void)
{
    if (deaf_seconds > 0.0f || farewell() == -1) {
        return;
    }

    page = page_count - 1;
    focus = farewell();
    keep_focus_in_view();
    flip_redraw();
}

static void say(int index)
{
    int x;
    int y;

    if (answer_seconds > 0.0f || !tc_option_point(index, &x, &y)) {
        return;
    }

    answer_seconds = ANSWER_SECONDS;
    flip_pointer_move((float)x, (float)y);
    flip_pointer_click(TIG_MOUSE_BUTTON_LEFT);
    flip_pointer_hide();
}

static void go_on(void)
{
    if (deaf_seconds > 0.0f) {
        return;
    }

    if (on_last_page()) {
        say(focus);
    } else {
        turn_page(1);
    }
}

static bool press(FlipButton button)
{
    static char cannot_save[] = "You can't save or load during a conversation.";

    switch (button) {
    case FLIP_A:
        go_on();
        return true;
    case FLIP_B:
        go_to_farewell();
        return true;
    case FLIP_X:
        flip_log_open_speech();
        return true;
    case FLIP_START:
        flip_usual_press(button);
        return true;
    case FLIP_L2:
    case FLIP_R2:
        if (flip_pad.held[FLIP_SELECT]) {
            flip_message_str(cannot_save);
            flip_button_used(FLIP_SELECT);
        }
        return true;
    default:
        return true;
    }
}

static void step(int dx, int dy)
{
    if (dx != 0) {
        turn_page(dx);
    } else {
        move_focus(dy);
    }
}

// ----- Time -----

// Has the speaker stand above the panel, as far as the picture reaches. Zoomed in, that
// may not leave enough room for all of them, and then the face counts.
static void look_at_speaker(int64_t speaker)
{
    int64_t x;
    int64_t y;
    SDL_FRect part = { 0 };
    int panel_top = panel_rect().y;
    float scale = SDL_max(flip_view_scale(), 1.0f);
    float above_panel;
    float below_top;

    location_xy(obj_field_int64_get(speaker, OBJ_F_LOCATION), &x, &y);
    if (x < 0 || x > FLIP_GAME_WIDTH || y < 0 || y > FLIP_GAME_HEIGHT) {
        return;
    }

    above_panel = (float)y + 40.0f + (float)(FLIP_SCREEN_HEIGHT / 2 - panel_top) / scale;
    below_top = (float)y - HEAD_ABOVE_TILE + (float)(FLIP_SCREEN_HEIGHT / 2) / scale;

    part.x = (float)x + 40.0f;
    part.y = scale > 1.0f ? SDL_min(above_panel, below_top) : above_panel;
    flip_view_look_at(&part);
}

static void tick(float seconds)
{
    const DialogState* state = dialog_ui_local_state();

    deaf_seconds = SDL_max(deaf_seconds - seconds, 0.0f);
    answer_seconds = SDL_max(answer_seconds - seconds, 0.0f);

    if (state != NULL && page_count > 0) {
        flip_speech_leave_out(state->npc_obj);
        look_at_speaker(state->npc_obj);
    }
}

static bool in_conversation(void)
{
    bool talking = dialog_ui_is_local_pc_in_dialog() || intgame_dialog_is_active();

    // What someone says next, after this has ended, belongs over their head.
    if (!talking && is_talking) {
        is_talking = false;
        named_obj = OBJ_HANDLE_NULL;
        flip_speech_leave_out(OBJ_HANDLE_NULL);
    }

    return talking;
}

// ----- Drawing -----

static void draw_portrait(const SDL_Rect* panel)
{
    SDL_Rect frame = {
        PADDING_X - 6,
        panel->y + HEADER_HEIGHT + 4 - PORTRAIT_SIZE,
        PORTRAIT_SIZE,
        PORTRAIT_SIZE,
    };
    SDL_Rect inside = { frame.x + 6, frame.y + 6, frame.w - 12, frame.h - 12 };

    flip_panel(&frame);
    flip_portrait(&inside, portrait);
}

static void draw_header(const SDL_Rect* panel)
{
    int x = PADDING_X;
    int y = panel->y + PADDING_Y;
    int right = PADDING_X + TEXT_WIDTH;
    char count[16];

    if (portrait != 0) {
        draw_portrait(panel);
        x += PORTRAIT_SIZE + 4;
    }

    if (flip_log_has_earlier()) {
        right -= flip_hint_width(FLIP_TEXT_LABEL, FLIP_X, "Earlier");
        flip_hint(right, y + 3, FLIP_TEXT_LABEL, FLIP_X, "Earlier");
        right -= 18;
    }

    if (page_count > 1) {
        SDL_snprintf(count, sizeof(count), "%d / %d", page + 1, page_count);
        right -= flip_text_width(FLIP_TEXT_LABEL, count);
        flip_text(right, y + 3, FLIP_TEXT_LABEL, flip_color_muted, count);
    }

    flip_text_fitted(x, y - 2, right - x - 12, FLIP_TEXT_TITLE, flip_color_gold, name);
}

static void draw_speech(const SDL_Rect* panel)
{
    const Page* shown = &(pages[page]);
    int y = panel->y + PADDING_Y + HEADER_HEIGHT;
    int index;

    for (index = 0; index < shown->count; index++) {
        SDL_Color color = index < shown->repeated ? flip_color_muted : flip_color_text;

        flip_text_line(PADDING_X, y, FLIP_TEXT_READ, color, &(speech_lines[shown->first + index]));
        y += line_height();
    }
}

static void draw_reply(int index, const SDL_Rect* list)
{
    const Reply* reply = &(replies[index]);
    bool focused = index == focus;
    int y = list->y + reply_top(index) - scrolled;
    SDL_Rect row = { list->x - 8, y - 1, list->w + 16, reply_height(index) - REPLY_GAP + 3 };
    SDL_Rect area = { row.x, list->y - 1, row.w, list->h + 3 };
    char number[4];
    int line;

    if (focused && SDL_GetRectIntersection(&row, &area, &row)) {
        flip_focus(&row);
    }

    SDL_snprintf(number, sizeof(number), "%d.", index + 1);

    for (line = 0; line < reply->line_count; line++, y += line_height()) {
        if (y < list->y || y + line_height() > list->y + list->h) {
            continue;
        }

        if (line == 0) {
            flip_text(list->x, y, FLIP_TEXT_READ, flip_color_gold, number);
        }
        flip_text_line(list->x + NUMBER_WIDTH, y, FLIP_TEXT_READ, flip_color_text, &(reply->lines[line]));
    }
}

static void draw_replies(void)
{
    SDL_Rect list = replies_rect();
    SDL_Rect track = { list.x + list.w + 9, list.y, SCROLLBAR_WIDTH, list.h };
    int index;

    for (index = 0; index < reply_count; index++) {
        draw_reply(index, &list);
    }

    flip_scrollbar(&track, scrolled, list.h, replies_height() - REPLY_GAP);
}

static void draw(void)
{
    SDL_Rect panel = panel_rect();
    int hint_x;

    if (page_count == 0) {
        return;
    }

    flip_notice_end_above(panel.y + HEADER_HEIGHT - PORTRAIT_SIZE);
    flip_panel(&panel);
    draw_header(&panel);
    draw_speech(&panel);

    if (on_last_page()) {
        draw_replies();
    } else {
        hint_x = PADDING_X + TEXT_WIDTH - flip_hint_width(FLIP_TEXT_LABEL, FLIP_A, "More");
        flip_hint(hint_x, panel.y + panel.h - PADDING_Y - HINT_HEIGHT + 6, FLIP_TEXT_LABEL, FLIP_A, "More");
    }
}

static void guide(void)
{
    if (on_last_page()) {
        flip_guide_dpad("Up, down: choose a reply");
        flip_guide_button(FLIP_A, "Say it", NULL);
    } else {
        flip_guide_button(FLIP_A, "More", NULL);
    }

    if (page_count > 1) {
        flip_guide_pair(FLIP_LEFT, FLIP_RIGHT, "Turn the page", NULL);
    }

    flip_guide_button(FLIP_B, "To the reply that ends it", NULL);
    flip_guide_button(FLIP_X, "What was said before", NULL);
    flip_guide_button(FLIP_START, "Menu", NULL);
}

static void describe(char* text, size_t size)
{
    SDL_snprintf(text, size, "name=%s page=%d/%d focus=%d/%d scrolled=%d ready=%d speech=%.60s reply=%.60s",
        name,
        page + 1,
        page_count,
        focus + 1,
        reply_count,
        scrolled,
        deaf_seconds <= 0.0f && answer_seconds <= 0.0f,
        speech,
        reply_count > 0 ? replies[focus].text : "");
}

const FlipLayer flip_conversation_layer = {
    .name = "conversation",
    .still = FLIP_STILL_IN_FIGHT,
    .active = in_conversation,
    .takes_over = true,
    .view = FLIP_VIEW_WORLD,
    .stick_steps = true,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
