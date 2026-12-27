#include "flip/speech.h"

#include <string.h>

#include "flip/describe.h"
#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/layer.h"
#include "flip/log.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/things.h"
#include "flip/view.h"
#include "game/location.h"
#include "game/object.h"
#include "game/tb.h"

// As many as the engine has.
#define MAX_BUBBLES 32

#define MAX_LINES 24
#define PADDING 8
#define MARGIN 4

// Below this are the prompt and, in a fight, the hero's bars.
#define LOWEST (FLIP_SCREEN_HEIGHT - 72)

// From someone's feet to above their head, in the game's picture.
#define HEAD_HEIGHT 96

// Someone further outside the screen than this isn't part of what's going on. In the
// game's picture.
#define OUTSIDE 60

// Long enough to notice it and read it, at this many letters a second.
#define NOTICE_MS 2000
#define MS_PER_LETTER 55

// In a fight a speech this long would cover the fighters, and with the world held it
// stays. So it goes to the top, wide and flat, with the name of who says it.
#define SPEECH_LETTERS 60
#define SPEECH_WIDTH 600
#define SPEECH_MAX 1000

typedef struct Bubble {
    // The engine takes a bubble away before its object goes, so this is always
    // safe to use while there's a text.
    int64_t obj;
    char* text;
    SDL_Color color;

    // Where the speaker's head is in the game's picture.
    SDL_Point head;
} Bubble;

static Bubble bubbles[MAX_BUBBLES];
static int64_t left_out;

// Where they were drawn last, after the game's notices, which come first.
static SDL_Rect placed[FLIP_MAX_NOTICES + MAX_BUBBLES];
static int notice_count;
static int placed_count;

void flip_speech_leave_out(int64_t speaker)
{
    if (left_out != speaker) {
        left_out = speaker;
        flip_redraw();
    }
}

// ----- What the engine tells -----

static SDL_Color type_color(int type)
{
    static const SDL_Color blue = { 150, 184, 255, 255 };

    switch (type) {
    case TB_TYPE_RED:
        return flip_color_poor;
    case TB_TYPE_GREEN:
        return flip_color_good;
    case TB_TYPE_BLUE:
        return blue;
    default:
        return flip_color_text;
    }
}

static SDL_Point find_head(int64_t obj)
{
    SDL_FPoint feet = flip_feet_of(obj);

    // Nobody needs to know how far away they are.
    return (SDL_Point) { (int)SDL_clamp(feet.x, -9999.0f, 9999.0f), (int)SDL_clamp(feet.y - HEAD_HEIGHT, -9999.0f, 9999.0f) };
}

void flip_speech_show(int slot, int64_t obj, int type, const char* text)
{
    Bubble* bubble = &(bubbles[slot]);
    char name[64];

    if (!flip_enabled()) {
        return;
    }

    // An order to everyone starts with this (game/broadcast.c).
    if (text[0] == '#') {
        text += text[1] == ' ' ? 2 : 1;
    }

    SDL_free(bubble->text);
    bubble->text = SDL_strdup(text);
    bubble->obj = obj;
    bubble->color = type_color(type);
    bubble->head = find_head(obj);

    flip_describe_name(obj, name, sizeof(name));
    flip_log_speech(obj, name, text);
    flip_redraw();
}

void flip_speech_hide(int slot)
{
    if (bubbles[slot].text != NULL) {
        SDL_free(bubbles[slot].text);
        bubbles[slot] = (Bubble) { 0 };
        flip_redraw();
    }
}

int flip_speech_duration(int slot, int duration)
{
    const char* text = bubbles[slot].text;

    if (text == NULL) {
        return duration;
    }

    return SDL_max(duration, NOTICE_MS + MS_PER_LETTER * (int)strlen(text));
}

// ----- Showing it -----

void flip_speech_tick(void)
{
    int index;

    for (index = 0; index < MAX_BUBBLES; index++) {
        Bubble* bubble = &(bubbles[index]);
        SDL_Point head;

        if (bubble->text == NULL) {
            continue;
        }

        head = find_head(bubble->obj);
        if (head.x != bubble->head.x || head.y != bubble->head.y) {
            bubble->head = head;
            flip_redraw();
        }
    }
}

// Short lines are easier to read, but a long speech shouldn't become a tower.
static int widest(const char* text)
{
    size_t length = strlen(text);

    if (length < 100) {
        return 240;
    }

    return length < 300 ? 360 : 560;
}

// Zooming in doesn't make anybody unheard. Their words are at the edge of the screen then.
static bool is_near(SDL_Point head)
{
    SDL_FRect wide = flip_view_wide();

    return (float)head.x > wide.x - OUTSIDE
        && (float)head.x < wide.x + wide.w + OUTSIDE
        && (float)head.y > wide.y - OUTSIDE
        && (float)head.y < wide.y + wide.h + OUTSIDE;
}

static void keep_on_screen(SDL_Rect* rect)
{
    rect->x = SDL_clamp(rect->x, MARGIN, FLIP_SCREEN_WIDTH - MARGIN - rect->w);
    rect->y = SDL_min(rect->y, LOWEST - rect->h);
    rect->y = SDL_max(rect->y, MARGIN);
}

static bool is_free(const SDL_Rect* rect, const SDL_Rect* others, int count)
{
    SDL_Rect screen = { 0, 0, FLIP_SCREEN_WIDTH, LOWEST };
    SDL_Rect both;
    int index;

    if (!SDL_GetRectIntersection(rect, &screen, &both) || both.w != rect->w || both.h != rect->h) {
        return false;
    }

    for (index = 0; index < count; index++) {
        if (SDL_HasRectIntersection(rect, &(others[index]))) {
            return false;
        }
    }

    return true;
}

// Moves it next to the ones that are there already, as little as possible.
// False if there's no room left, with a whole crowd talking at once.
static bool find_room(SDL_Rect* rect, const SDL_Rect* others, int count)
{
    SDL_Rect wanted = *rect;
    int nearest = -1;
    int index;
    int side;

    if (is_free(rect, others, count)) {
        return true;
    }

    for (index = 0; index < count; index++) {
        const SDL_Rect* other = &(others[index]);
        const SDL_Point sides[] = {
            { wanted.x, other->y - MARGIN - wanted.h },
            { wanted.x, other->y + other->h + MARGIN },
            { other->x - MARGIN - wanted.w, wanted.y },
            { other->x + other->w + MARGIN, wanted.y },
        };

        for (side = 0; side < 4; side++) {
            SDL_Rect moved = { sides[side].x, sides[side].y, wanted.w, wanted.h };
            int distance = SDL_abs(moved.x - wanted.x) + SDL_abs(moved.y - wanted.y);

            if ((nearest < 0 || distance < nearest) && is_free(&moved, others, count)) {
                *rect = moved;
                nearest = distance;
            }
        }
    }

    return nearest >= 0;
}

static void draw_lines(const SDL_Rect* rect, const FlipLine* lines, int count, SDL_Color color)
{
    int y = rect->y + PADDING / 2;
    int index;

    flip_backdrop(rect);

    for (index = 0; index < count; index++) {
        int width = flip_text_line_width(FLIP_TEXT_READ, &(lines[index]));

        flip_text_line(rect->x + (rect->w - width) / 2, y, FLIP_TEXT_READ, color, &(lines[index]));
        y += flip_text_line_height(FLIP_TEXT_READ);
    }
}

static SDL_Rect place(SDL_FPoint head, const FlipLine* lines, int count)
{
    SDL_Rect rect = { 0 };
    int index;

    for (index = 0; index < count; index++) {
        rect.w = SDL_max(rect.w, flip_text_line_width(FLIP_TEXT_READ, &(lines[index])));
    }

    rect.w += 2 * PADDING;
    rect.h = count * flip_text_line_height(FLIP_TEXT_READ) + PADDING;
    rect.x = (int)head.x - rect.w / 2;
    rect.y = (int)head.y - rect.h;
    return rect;
}

static bool goes_to_top(const Bubble* bubble)
{
    return flip_in_combat() && strlen(bubble->text) >= SPEECH_LETTERS;
}

// How it's shown, in lines of `text`, which has to last until they're drawn.
static int find_lines(const Bubble* bubble, char* text, size_t size, FlipLine* lines)
{
    char name[64];
    int width = widest(bubble->text);
    int count;

    if (goes_to_top(bubble)) {
        flip_describe_name(bubble->obj, name, sizeof(name));
        SDL_snprintf(text, size, "%s: %s", name, bubble->text);
        width = SPEECH_WIDTH;
    } else {
        SDL_strlcpy(text, bubble->text, size);
    }

    count = flip_text_wrap(FLIP_TEXT_READ, width, text, lines, MAX_LINES);
    return SDL_min(count, MAX_LINES);
}

void flip_speech_draw(void)
{
    static char text[SPEECH_MAX];
    int index;

    notice_count = flip_notice_places(placed);
    placed_count = notice_count;
    for (index = 0; index < MAX_BUBBLES; index++) {
        const Bubble* bubble = &(bubbles[index]);
        SDL_FPoint head = flip_view_to_screen((float)bubble->head.x, (float)bubble->head.y);
        FlipLine lines[MAX_LINES];
        SDL_Rect rect;
        int count;

        if (bubble->text == NULL || bubble->obj == left_out || !is_near(bubble->head)) {
            continue;
        }

        count = find_lines(bubble, text, sizeof(text), lines);
        rect = place(head, lines, count);
        if (goes_to_top(bubble)) {
            rect.x = (FLIP_SCREEN_WIDTH - rect.w) / 2;
            rect.y = MARGIN;
        }
        keep_on_screen(&rect);

        // "What was said" in Quick panels has the ones that don't fit.
        if (!find_room(&rect, placed, placed_count)) {
            continue;
        }

        draw_lines(&rect, lines, count, bubble->color);
        placed[placed_count++] = rect;
    }
}

// ----- The game's floating words -----

SDL_Point flip_float_shift(int64_t obj, const TigRect* box, int width)
{
    SDL_FRect view = *flip_view_target();
    SDL_Point shift = { 0, 0 };
    float left = (float)(box->x + (box->width - width) / 2);

    // Not for somebody who isn't on it themselves.
    if (!flip_enabled() || !flip_is_on_screen(flip_feet_of(obj))) {
        return shift;
    }

    shift.x = (int)(SDL_clamp(left, view.x + MARGIN, view.x + view.w - MARGIN - (float)width) - left);
    shift.y = (int)SDL_max(view.y + MARGIN - (float)box->y, 0.0f);
    return shift;
}

bool flip_speech_covers(const SDL_Rect* rect)
{
    int index;

    for (index = notice_count; index < placed_count; index++) {
        if (SDL_HasRectIntersection(rect, &(placed[index]))) {
            return true;
        }
    }

    return false;
}

void flip_speech_describe(char* text, size_t size)
{
    int index;

    text[0] = '\0';
    for (index = notice_count; index < placed_count; index++) {
        const SDL_Rect* rect = &(placed[index]);

        SDL_snprintf(text + strlen(text), size - strlen(text), "bubble %d %d %d %d\n", rect->x, rect->y, rect->w, rect->h);
    }
}
