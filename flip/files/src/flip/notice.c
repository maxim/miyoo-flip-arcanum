#include "flip/notice.h"

#include <string.h>

#include "flip/layer.h"
#include "flip/paint.h"
#include "flip/view.h"

#define MAX_LINES 4
#define TEXT_WIDTH 520
#define TOP 12
#define PADDING 8
#define GAP 4

// Long enough to read it, at this many letters a second after a moment to
// notice it.
#define NOTICE_SECONDS 2.0f
#define LETTERS_PER_SECOND 18.0f

typedef struct Notice {
    char text[256];
    SDL_Color color;
    float seconds;

    // It waits for its turn, and its time only runs while it's shown.
    bool important;
} Notice;

#define MOST 10

// The newest one is last. The first ones are shown.
static Notice notices[MOST];
static int count;

// Where the newest one ends, or 0 to show them all at the top.
static int bottom;

// The columns they're centered in, and the room for the text.
static int middle = FLIP_SCREEN_WIDTH / 2;
static int text_width = TEXT_WIDTH;

// Down to where there's room at the top.
static int room = FLIP_SCREEN_HEIGHT;

// How many the last picture had.
static int shown_count;

static void remove_at(int index)
{
    count--;
    for (; index < count; index++) {
        notices[index] = notices[index + 1];
    }
    flip_redraw();
}

// The oldest one makes room, but nothing important does if anything else can.
static void make_room(void)
{
    int index;

    for (index = 0; index < count; index++) {
        if (!notices[index].important) {
            remove_at(index);
            return;
        }
    }

    if (count == MOST) {
        remove_at(0);
    }
}

void flip_notice_take_back(const char* text)
{
    int index;

    for (index = 0; index < count; index++) {
        if (strncmp(notices[index].text, text, sizeof(notices[index].text) - 1) == 0) {
            remove_at(index);
            break;
        }
    }
}

static void add(SDL_Color color, const char* text, bool important)
{
    Notice* notice;

    // The same message again doesn't need another line.
    flip_notice_take_back(text);

    if (count >= FLIP_MAX_NOTICES) {
        make_room();
    }

    notice = &(notices[count]);
    SDL_strlcpy(notice->text, text, sizeof(notice->text));
    notice->color = color;
    notice->seconds = NOTICE_SECONDS + (float)strlen(notice->text) / LETTERS_PER_SECOND;
    notice->important = important;
    count++;
    flip_redraw();
}

void flip_notice_add(SDL_Color color, const char* text)
{
    add(color, text, false);
}

void flip_notice_add_important(SDL_Color color, const char* text)
{
    add(color, text, true);
}

void flip_notice_clear(void)
{
    count = 0;
    flip_redraw();
}

void flip_notice_tick(float seconds)
{
    int waiting = shown_count;
    int index = 0;

    while (index < count) {
        if (index < waiting || !notices[index].important) {
            notices[index].seconds -= seconds;
        }
        if (notices[index].seconds <= 0.0f) {
            remove_at(index);
            waiting--;
        } else {
            index++;
        }
    }
}

static int widest(const FlipLine* lines, int line_count)
{
    int width = 0;
    int index;

    for (index = 0; index < line_count; index++) {
        char line[256];

        SDL_strlcpy(line, lines[index].start, SDL_min(sizeof(line), (size_t)lines[index].length + 1));
        width = SDL_max(width, flip_text_width(FLIP_TEXT_READ, line));
    }

    return width;
}

// How much room it takes, from `y` down. Returns how many lines it has.
static int measure(const Notice* notice, int y, FlipLine* lines, SDL_Rect* rect)
{
    int line_count = flip_text_wrap(FLIP_TEXT_READ, text_width, notice->text, lines, MAX_LINES);

    line_count = SDL_min(line_count, MAX_LINES);
    rect->w = widest(lines, line_count) + 2 * PADDING + 4;
    rect->h = line_count * flip_text_line_height(FLIP_TEXT_READ) + PADDING;
    rect->x = middle - rect->w / 2;
    rect->y = y;
    return line_count;
}

int flip_notice_places(SDL_Rect* rects)
{
    int y = TOP;
    int index;

    for (index = 0; index < SDL_min(count, FLIP_MAX_NOTICES); index++) {
        FlipLine lines[MAX_LINES];

        measure(&(notices[index]), y, lines, &(rects[index]));
        if (index > 0 && rects[index].y + rects[index].h > room) {
            break;
        }
        y += rects[index].h + GAP;
    }

    return index;
}

// `y` is the top, or if `upwards`, the bottom.
static void draw_notice(const Notice* notice, int y, bool upwards)
{
    FlipLine lines[MAX_LINES];
    SDL_Rect backdrop;
    int line_count = measure(notice, y, lines, &backdrop);
    int index;

    y = upwards ? y - backdrop.h : y;
    backdrop.y = y;
    flip_backdrop(&backdrop);

    for (index = 0; index < line_count; index++) {
        flip_text_line(backdrop.x + PADDING + 2,
            y + PADDING / 2 + index * flip_text_line_height(FLIP_TEXT_READ),
            FLIP_TEXT_READ,
            notice->color,
            &(lines[index]));
    }
}

void flip_notice_place_above(int y)
{
    bottom = y;
}

void flip_notice_place_beside(int x, int width)
{
    middle = x + width / 2;
    text_width = width - 2 * PADDING - 4;
}

void flip_notice_dismiss(void)
{
    int index = 0;

    while (index < count) {
        if (notices[index].important) {
            index++;
        } else {
            remove_at(index);
        }
    }
}

void flip_notice_end_above(int y)
{
    room = y;
}

void flip_notice_draw(void)
{
    SDL_Rect places[FLIP_MAX_NOTICES];
    int index;

    // On a page there's only room for one: the newest, or what's important.
    if (bottom != 0) {
        shown_count = SDL_min(count, 1);
        if (count > 0) {
            draw_notice(&(notices[notices[0].important ? 0 : count - 1]), bottom, true);
        }
        bottom = 0;
        middle = FLIP_SCREEN_WIDTH / 2;
        text_width = TEXT_WIDTH;
        return;
    }

    shown_count = flip_notice_places(places);
    for (index = 0; index < shown_count; index++) {
        draw_notice(&(notices[index]), places[index].y, false);
    }
    room = FLIP_SCREEN_HEIGHT;
}

void flip_notice_write(FILE* stream)
{
    int index;

    for (index = 0; index < count; index++) {
        fprintf(stream, "%s %s\n", index < shown_count ? "shown" : "waits", notices[index].text);
    }
}
