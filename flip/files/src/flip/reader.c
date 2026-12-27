#include "flip/reader.h"

#include <string.h>

#include "flip/guide.h"
#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/view.h"

#define MARGIN_X 14
#define MARGIN_Y 10
#define PADDING 20
#define TITLE_HEIGHT 42
#define HINTS_HEIGHT 30
#define PARAGRAPH_GAP 10
#define SCROLLBAR_WIDTH 6

#define TEXT_WIDTH (FLIP_SCREEN_WIDTH - 2 * (MARGIN_X + PADDING) - SCROLLBAR_WIDTH)

FlipReader flip_reader_page;

static const SDL_Rect frame = {
    MARGIN_X,
    MARGIN_Y,
    FLIP_SCREEN_WIDTH - 2 * MARGIN_X,
    FLIP_SCREEN_HEIGHT - 2 * MARGIN_Y,
};

// ----- The text -----

static int style_size(FlipReaderStyle style)
{
    switch (style) {
    case FLIP_READER_HEADING:
        return FLIP_TEXT_TITLE;
    case FLIP_READER_LABEL:
        return FLIP_TEXT_LABEL;
    default:
        return FLIP_TEXT_READ;
    }
}

static SDL_Color style_color(FlipReaderStyle style)
{
    switch (style) {
    case FLIP_READER_HEADING:
    case FLIP_READER_LABEL:
        return flip_color_gold;
    case FLIP_READER_MUTED:
        return flip_color_muted;
    default:
        return flip_color_text;
    }
}

static bool is_centered(FlipReaderStyle style)
{
    return style == FLIP_READER_CENTERED || style == FLIP_READER_HEADING;
}

void flip_reader_clear(FlipReader* reader, const char* title)
{
    int index;

    for (index = 0; index < reader->text_count; index++) {
        SDL_free(reader->texts[index]);
    }

    SDL_free(reader->texts);
    SDL_free(reader->rows);
    *reader = (FlipReader) { 0 };
    SDL_strlcpy(reader->title, title, sizeof(reader->title));
}

// The game's texts have line breaks of all kinds, and tabs.
static char* clean_copy(const char* text)
{
    char* copy;
    char* to;

    while (*text == '\n' || *text == '\r' || *text == ' ') {
        text++;
    }

    copy = SDL_strdup(text);
    if (copy == NULL) {
        return NULL;
    }

    for (to = copy; *text != '\0'; text++) {
        bool starts_line = to == copy || to[-1] == '\n';

        // Paragraphs in books begin with a tab.
        if (*text == '\r' || (*text == '\t' && starts_line)) {
            continue;
        }
        *to++ = *text == '\t' ? ' ' : *text;
    }

    while (to > copy && (to[-1] == '\n' || to[-1] == ' ')) {
        to--;
    }
    *to = '\0';
    return copy;
}

static bool make_room(FlipReader* reader, int more_rows)
{
    char** texts = SDL_realloc(reader->texts, (size_t)(reader->text_count + 1) * sizeof(*texts));
    FlipReaderRow* rows;

    if (texts == NULL) {
        return false;
    }
    reader->texts = texts;

    rows = SDL_realloc(reader->rows, (size_t)(reader->row_count + more_rows) * sizeof(*rows));
    if (rows == NULL) {
        return false;
    }
    reader->rows = rows;
    return true;
}

static void add_rows(FlipReader* reader, FlipReaderStyle style, const char* text, int count)
{
    FlipLine* lines = SDL_malloc((size_t)count * sizeof(*lines));
    bool after_label = reader->row_count > 0
        && reader->rows[reader->row_count - 1].style == FLIP_READER_LABEL;
    int index;

    if (lines == NULL) {
        return;
    }

    flip_text_wrap(style_size(style), TEXT_WIDTH, text, lines, count);

    for (index = 0; index < count; index++) {
        FlipReaderRow* row = &(reader->rows[reader->row_count++]);
        bool starts_paragraph = index == 0 && reader->row_count > 1 && !after_label;

        row->style = style;
        row->line = lines[index];
        row->gap = starts_paragraph ? PARAGRAPH_GAP : 0;
    }

    SDL_free(lines);
}

void flip_reader_add(FlipReader* reader, FlipReaderStyle style, const char* text)
{
    char* copy = clean_copy(text);
    int count;

    if (copy == NULL) {
        return;
    }

    count = flip_text_wrap(style_size(style), TEXT_WIDTH, copy, NULL, 0);
    if (count == 0 || !make_room(reader, count)) {
        SDL_free(copy);
        return;
    }

    reader->texts[reader->text_count++] = copy;
    add_rows(reader, style, copy, count);
}

// ----- Scrolling -----

static int row_height(const FlipReader* reader, int index)
{
    return flip_text_line_height(style_size(reader->rows[index].style)) + reader->rows[index].gap;
}

static int page_height(const FlipReader* reader)
{
    int height = frame.h - PADDING - HINTS_HEIGHT;

    return reader->title[0] != '\0' ? height - TITLE_HEIGHT : height;
}

// How many rows fit when this one is at the top.
static int rows_from(const FlipReader* reader, int first)
{
    int room = page_height(reader);
    int index;

    for (index = first; index < reader->row_count; index++) {
        room -= row_height(reader, index);
        if (room < 0) {
            break;
        }
    }

    return index - first;
}

// How many rows fit when this one is the last.
static int rows_up_to(const FlipReader* reader, int last)
{
    int room = page_height(reader);
    int index;

    for (index = last; index >= 0; index--) {
        room -= row_height(reader, index);
        if (room < 0) {
            break;
        }
    }

    return last - index;
}

static int last_first(const FlipReader* reader)
{
    return reader->row_count - rows_up_to(reader, reader->row_count - 1);
}

bool flip_reader_scrolls(const FlipReader* reader)
{
    return last_first(reader) > 0;
}

void flip_reader_to_end(FlipReader* reader)
{
    reader->first = last_first(reader);
}

void flip_reader_step(FlipReader* reader, int dx, int dy)
{
    int first = reader->first + 2 * dy;

    // A page keeps one line of the one before, so it's easy to go on reading.
    if (dx > 0) {
        first = reader->first + SDL_max(rows_from(reader, reader->first) - 1, 1);
    } else if (dx < 0) {
        first = reader->first - SDL_max(rows_up_to(reader, reader->first) - 1, 1);
    }

    reader->first = SDL_clamp(first, 0, last_first(reader));
    flip_redraw();
}

// ----- Drawing -----

static void draw_row(const FlipReaderRow* row, int y)
{
    int size = style_size(row->style);
    int x = frame.x + PADDING;

    if (is_centered(row->style)) {
        x += (TEXT_WIDTH - flip_text_line_width(size, &(row->line))) / 2;
    }

    flip_text_line(x, y, size, style_color(row->style), &(row->line));
}

void flip_reader_draw(const FlipReader* reader, const FlipHint* hints, int hint_count)
{
    int shown = rows_from(reader, reader->first);
    int y = frame.y + PADDING / 2;
    SDL_Rect track;
    int index;

    flip_notice_place_above(frame.y + frame.h - HINTS_HEIGHT - 4);

    flip_dim();
    flip_panel(&frame);

    if (reader->title[0] != '\0') {
        flip_text_fitted(frame.x + PADDING, y, TEXT_WIDTH, FLIP_TEXT_TITLE, flip_color_gold, reader->title);
        flip_rule(frame.x + PADDING, y + TITLE_HEIGHT - 8, TEXT_WIDTH);
        y += TITLE_HEIGHT;
    }

    track = (SDL_Rect) { frame.x + frame.w - 16, y, SCROLLBAR_WIDTH, page_height(reader) };
    flip_scrollbar(&track, reader->first, shown, reader->row_count);

    for (index = reader->first; index < reader->first + shown; index++) {
        // The gap above a paragraph is no use at the very top.
        y += index > reader->first ? reader->rows[index].gap : 0;
        draw_row(&(reader->rows[index]), y);
        y += flip_text_line_height(style_size(reader->rows[index].style));
    }

    flip_hints(frame.y + frame.h - HINTS_HEIGHT, hints, hint_count);
}

void flip_reader_describe(const FlipReader* reader, char* text, size_t size)
{
    const char* start = reader->row_count > 0 ? reader->rows[reader->first].line.start : "";
    int index;

    SDL_snprintf(text, size, "title=%s row=%d of %d end=%d text=%.80s",
        reader->title,
        reader->first,
        reader->row_count,
        reader->first == last_first(reader),
        start);

    SDL_strlcat(text, " below=", size);
    for (index = reader->first + 1; index < reader->row_count; index++) {
        const FlipLine* line = &(reader->rows[index].line);
        char words[200];

        SDL_strlcpy(words, line->start, SDL_min(sizeof(words), (size_t)line->length + 1));
        SDL_strlcat(text, words, size);
        SDL_strlcat(text, "|", size);
    }
}

// ----- The panel -----

static bool press(FlipButton button)
{
    if (button == FLIP_A || button == FLIP_B || button == FLIP_X) {
        flip_layer_close(&flip_reader_layer);
    }

    return true;
}

static void step(int dx, int dy)
{
    flip_reader_step(&flip_reader_page, dx, dy);
}

static void draw(void)
{
    static const FlipHint hints[] = { { FLIP_B, "Close" } };

    flip_reader_draw(&flip_reader_page, hints, 1);
}

static void describe(char* text, size_t size)
{
    flip_reader_describe(&flip_reader_page, text, size);
}

static void guide(void)
{
    flip_guide_dpad("Scroll, turn the page");
    flip_guide_button(FLIP_B, "Close", NULL);
}

const FlipLayer flip_reader_layer = {
    .name = "reader",
    .still = FLIP_STILL_IN_FIGHT,
    .stick_steps = true,
    .press = press,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};

void flip_reader_open_page(void)
{
    flip_layer_open(&flip_reader_layer);
    flip_redraw();
}

void flip_reader_open(const char* title, const char* text)
{
    flip_reader_clear(&flip_reader_page, title);
    flip_reader_add(&flip_reader_page, FLIP_READER_PLAIN, text);
    flip_reader_open_page();
}
