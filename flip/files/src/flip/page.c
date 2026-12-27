#include "flip/page.h"

#include <stdio.h>
#include <string.h>

#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/view.h"
#include "game/mes.h"

#define TITLE_Y 5

// Pressing this fast is meant to get far, and not past the end.
#define FAST_MS 160

static const SDL_Color color_ground = { 26, 18, 12, 255 };
static const SDL_Color color_strip = { 46, 32, 20, 255 };
static const SDL_Color color_line = { 126, 94, 48, 255 };
static const SDL_Color color_track = { 62, 46, 30, 255 };

// ----- The frame -----

static void draw_strip(int y, int height, int line_y)
{
    SDL_Rect strip = { 0, y, FLIP_SCREEN_WIDTH, height };
    SDL_Rect line = { 0, line_y, FLIP_SCREEN_WIDTH, 1 };

    flip_fill(&strip, color_strip);
    flip_fill(&line, color_line);
}

static SDL_Rect open_part;

void flip_page_leave_open(const SDL_Rect* part)
{
    open_part = *part;
}

// Everything but the open part, which is empty as a rule.
static void fill_ground(void)
{
    int right = open_part.x + open_part.w;
    int bottom = open_part.y + open_part.h;
    SDL_Rect parts[] = {
        { 0, 0, FLIP_SCREEN_WIDTH, open_part.y },
        { 0, open_part.y, open_part.x, open_part.h },
        { right, open_part.y, FLIP_SCREEN_WIDTH - right, open_part.h },
        { 0, bottom, FLIP_SCREEN_WIDTH, FLIP_SCREEN_HEIGHT - bottom },
    };
    int index;

    for (index = 0; index < (int)SDL_arraysize(parts); index++) {
        flip_fill(&(parts[index]), color_ground);
    }

    open_part = (SDL_Rect) { 0 };
}

static void draw_ground(void)
{
    fill_ground();
    draw_strip(0, FLIP_PAGE_TOP - 4, FLIP_PAGE_TOP - 4);
    flip_notice_place_above(FLIP_PAGE_BOTTOM - 4);
}

void flip_page_begin(const char* title, const char* note)
{
    int note_width = note != NULL ? flip_text_width(FLIP_TEXT_READ, note) + 16 : 0;

    draw_ground();

    if (title != NULL) {
        flip_text_fitted(FLIP_PAGE_MARGIN,
            (FLIP_PAGE_TOP - 4 - flip_text_line_height(FLIP_TEXT_TITLE)) / 2,
            FLIP_PAGE_WIDTH - note_width,
            FLIP_TEXT_TITLE,
            flip_color_gold,
            title);
    }

    if (note != NULL) {
        flip_text(FLIP_SCREEN_WIDTH - FLIP_PAGE_MARGIN - note_width + 16, TITLE_Y, FLIP_TEXT_READ, flip_color_text, note);
    }
}

void flip_page_begin_window(FlipWindow window)
{
    static const char* const names[FLIP_WINDOW_COUNT] = {
        "Inventory",
        "Character",
        "Logbook",
        "Schematics",
        "Map",
    };
    int width = 0;
    int gap;
    int x;
    int index;

    draw_ground();

    for (index = 0; index < FLIP_WINDOW_COUNT; index++) {
        width += flip_text_width(FLIP_TEXT_READ, names[index]);
    }

    x = FLIP_PAGE_MARGIN;
    gap = (FLIP_PAGE_WIDTH - width - flip_button_width(FLIP_TEXT_READ, FLIP_L1) - flip_button_width(FLIP_TEXT_READ, FLIP_R1))
        / (FLIP_WINDOW_COUNT + 1);

    x = flip_button(x, TITLE_Y, FLIP_TEXT_READ, FLIP_L1) + gap;
    for (index = 0; index < FLIP_WINDOW_COUNT; index++) {
        SDL_Color color = index == (int)window ? flip_color_text : flip_color_muted;

        if (index == (int)window) {
            SDL_Rect mark = { x - 8, 2, flip_text_width(FLIP_TEXT_READ, names[index]) + 16, FLIP_PAGE_TOP - 8 };

            flip_focus(&mark);
        }
        x = flip_text(x, TITLE_Y, FLIP_TEXT_READ, color, names[index]) + gap;
    }
    flip_button(x, TITLE_Y, FLIP_TEXT_READ, FLIP_R1);
}

void flip_page_hints(const FlipHint* hints)
{
    int y = FLIP_PAGE_BOTTOM + 3 + (FLIP_SCREEN_HEIGHT - FLIP_PAGE_BOTTOM - 3 - flip_text_line_height(FLIP_TEXT_READ)) / 2;
    int count = 0;

    while (hints[count].label != NULL) {
        count++;
    }

    // A panel over a page has its own hints instead of the page's.
    draw_strip(FLIP_PAGE_BOTTOM + 2, FLIP_SCREEN_HEIGHT - FLIP_PAGE_BOTTOM - 2, FLIP_PAGE_BOTTOM + 2);
    flip_hints(y, hints, count);
}

// The size at which all the names fit next to each other.
static int tabs_size(const char* const* names, int count, int* width)
{
    int size = FLIP_TEXT_READ;
    int index;

    while (true) {
        *width = 0;
        for (index = 0; index < count; index++) {
            *width += flip_text_width(size, names[index]);
        }

        if (size == FLIP_TEXT_LABEL || *width + count * 16 <= FLIP_PAGE_WIDTH) {
            return size;
        }
        size = FLIP_TEXT_LABEL;
    }
}

int flip_page_tabs(int y, const char* const* names, int count, int current)
{
    int width;
    int size = tabs_size(names, count, &width);
    int height = flip_text_line_height(size) + 6;
    int gap = SDL_min((FLIP_PAGE_WIDTH - width) / count, 40);
    int x = FLIP_PAGE_MARGIN + (FLIP_PAGE_WIDTH - width - gap * count) / 2;
    int index;

    for (index = 0; index < count; index++) {
        int name_width = flip_text_width(size, names[index]);
        SDL_Rect mark = { x, y, name_width + gap, height };

        if (index == current) {
            flip_focus(&mark);
        }
        flip_text(x + gap / 2, y + 3, size, index == current ? flip_color_text : flip_color_muted, names[index]);
        x += name_width + gap;
    }

    return y + height + 6;
}

// ----- Lists -----

bool flip_list_step(FlipList* list, int count, int by)
{
    static Uint64 last;
    Uint64 now = SDL_GetTicks();
    bool stops_at_end = flip_step_is_repeat() || now - last < FAST_MS;
    int target = list->selected + by;

    last = now;
    if (count <= 0) {
        return false;
    }

    if (target < 0 || target >= count) {
        if (stops_at_end) {
            return false;
        }
        target = target < 0 ? count - 1 : 0;
    }

    if (target == list->selected) {
        return false;
    }

    list->selected = target;
    flip_redraw();
    return true;
}

void flip_list_follow(FlipList* list, int count, int shown)
{
    list->selected = SDL_clamp(list->selected, 0, SDL_max(count - 1, 0));

    if (list->selected < list->first) {
        list->first = list->selected;
    } else if (list->selected >= list->first + shown) {
        list->first = list->selected - shown + 1;
    }

    list->first = SDL_clamp(list->first, 0, SDL_max(count - shown, 0));
}

static int rows_that_fit(int first, int count, int room, int (*height)(int index))
{
    int index;

    for (index = first; index < count; index++) {
        room -= height(index);
        if (room < 0) {
            break;
        }
    }

    // One that's too tall is better than none.
    return SDL_max(index - first, SDL_min(count - first, 1));
}

int flip_list_follow_heights(FlipList* list, int count, int room, int (*height)(int index))
{
    list->selected = SDL_clamp(list->selected, 0, SDL_max(count - 1, 0));

    // `first` is where it was, unless the selection is out of sight there.
    list->first = SDL_clamp(list->first, 0, list->selected);
    while (list->first + rows_that_fit(list->first, count, room, height) <= list->selected) {
        list->first++;
    }

    return rows_that_fit(list->first, count, room, height);
}

void flip_list_scrollbar(const SDL_Rect* area, const FlipList* list, int count, int shown)
{
    SDL_Rect track = { area->x + area->w - 5, area->y, 5, area->h };
    SDL_Rect thumb = track;

    if (count <= shown) {
        return;
    }

    thumb.h = SDL_max(area->h * shown / count, 16);
    thumb.y += (area->h - thumb.h) * list->first / (count - shown);
    flip_fill_round(&track, 2, color_track);
    flip_fill_round(&thumb, 2, flip_color_gold);
}

// ----- Small things -----

void flip_first_line(char* text)
{
    text[strcspn(text, "\n")] = '\0';
}

void flip_time_text(DateTime* datetime, char* text, size_t size)
{
    int hour = datetime_get_hour(datetime);

    snprintf(text, size, "%d:%02d%s", hour % 12 == 0 ? 12 : hour % 12, datetime_get_minute(datetime), hour < 12 ? "am" : "pm");
}

void flip_date_text(DateTime* datetime, char* text, size_t size)
{
    static const char* const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int month = SDL_clamp(datetime_get_month(datetime), 1, 12);
    char time[20];

    flip_time_text(datetime, time, sizeof(time));
    snprintf(text, size, "%s %d, %d  %s", months[month - 1], datetime_get_day(datetime), datetime_get_year(datetime), time);
}

const char* flip_mes(int file, int number)
{
    MesFileEntry entry;

    entry.num = number;
    return mes_search(file, &entry) ? entry.str : "";
}
