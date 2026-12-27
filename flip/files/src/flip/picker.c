#include "flip/picker.h"

#include <string.h>

#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/view.h"

#define MARGIN 6
#define PADDING 16
#define HEAD_HEIGHT 42
#define HINTS_HEIGHT 30
#define FOOTER_HEIGHT 28
#define SCROLLBAR_WIDTH 6

#define COLUMNS 8
#define CELL_WIDTH 60
#define CELL_HEIGHT 49
#define CELL_GAP 5
#define LABEL_WIDTH 108

#define ABOUT_LINES 3
#define ABOUT_HEIGHT 112

#define LIST_ROW_HEIGHT 38
#define LIST_LABEL_HEIGHT 28
#define LIST_ICON_WIDTH 42

#define TAB_PADDING 8

#define WIDTH (FLIP_SCREEN_WIDTH - 2 * (MARGIN + PADDING))

static const SDL_Rect frame = {
    MARGIN,
    MARGIN,
    FLIP_SCREEN_WIDTH - 2 * MARGIN,
    FLIP_SCREEN_HEIGHT - 2 * MARGIN,
};

static const SDL_Color color_cell = { 50, 37, 24, 255 };
static const SDL_Color color_plate = { 116, 100, 78, 255 };
static const SDL_Color color_cell_edge = { 84, 62, 36, 255 };
static const SDL_Color color_tag = { 14, 10, 6, 225 };

// ----- Filling it -----

void flip_picker_begin(FlipPicker* picker)
{
    const FlipPickerEntry* entry = flip_picker_focused(picker);

    picker->keeps = entry != NULL;
    if (entry != NULL) {
        picker->kept = *entry;
    }

    picker->section_count = 0;
    picker->count = 0;
}

void flip_picker_section(FlipPicker* picker, const char* label)
{
    FlipPickerSection* section;

    // Nothing was added to the one before.
    if (picker->section_count > 0 && picker->sections[picker->section_count - 1].first == picker->count) {
        picker->section_count--;
    }

    if (picker->section_count == SDL_arraysize(picker->sections)) {
        return;
    }

    section = &(picker->sections[picker->section_count++]);
    section->first = picker->count;
    SDL_strlcpy(section->label, label, sizeof(section->label));
}

FlipPickerEntry* flip_picker_add(FlipPicker* picker, int kind, int data, int64_t obj)
{
    FlipPickerEntry* entry;

    if (picker->count == picker->capacity) {
        int capacity = picker->capacity + 64;
        FlipPickerEntry* entries = SDL_realloc(picker->entries, (size_t)capacity * sizeof(*entries));

        if (entries == NULL) {
            return NULL;
        }

        picker->entries = entries;
        picker->capacity = capacity;
    }

    entry = &(picker->entries[picker->count++]);
    *entry = (FlipPickerEntry) { 0 };
    entry->kind = kind;
    entry->data = data;
    entry->obj = obj;
    entry->icon = TIG_ART_ID_INVALID;
    return entry;
}

static void add_row(FlipPicker* picker, const char* label, int first, int count)
{
    picker->rows[picker->row_count++] = (FlipPickerRow) { label, first, count };
}

// In a grid, the label stands beside the first line of its section. In a list,
// it has a line of its own.
static void arrange_section(FlipPicker* picker, const char* label, int first, int end)
{
    int columns = picker->grid ? COLUMNS : 1;

    if (!picker->grid && label != NULL && first < end) {
        add_row(picker, label, first, 0);
    }

    while (first < end) {
        int count = SDL_min(columns, end - first);

        add_row(picker, picker->grid ? label : NULL, first, count);
        first += count;
        label = NULL;
    }
}

static void arrange_rows(FlipPicker* picker)
{
    size_t most = (size_t)(picker->count + picker->section_count + 1);
    FlipPickerRow* rows = SDL_realloc(picker->rows, most * sizeof(*rows));
    int first_section = picker->section_count > 0 ? picker->sections[0].first : picker->count;
    int index;

    picker->row_count = 0;
    if (rows == NULL) {
        return;
    }
    picker->rows = rows;

    arrange_section(picker, NULL, 0, first_section);
    for (index = 0; index < picker->section_count; index++) {
        int end = index + 1 < picker->section_count ? picker->sections[index + 1].first : picker->count;

        arrange_section(picker, picker->sections[index].label, picker->sections[index].first, end);
    }
}

static bool is_same(const FlipPickerEntry* a, const FlipPickerEntry* b)
{
    return a->kind == b->kind && a->data == b->data && a->obj == b->obj;
}

// If something was added or taken away above it, the focus moves along.
static void follow_kept(FlipPicker* picker)
{
    int index;

    if (!picker->keeps || (picker->focus < picker->count && is_same(&(picker->entries[picker->focus]), &(picker->kept)))) {
        return;
    }

    for (index = 0; index < picker->count; index++) {
        if (is_same(&(picker->entries[index]), &(picker->kept))) {
            picker->focus = index;
            return;
        }
    }

    picker->slipped_ms = SDL_GetTicks();
}

bool flip_picker_is_steady(const FlipPicker* picker)
{
    return picker->slipped_ms == 0 || SDL_GetTicks() - picker->slipped_ms > FLIP_SLIP_MS;
}

void flip_picker_settle(FlipPicker* picker)
{
    picker->slipped_ms = 0;
}

void flip_picker_end(FlipPicker* picker)
{
    follow_kept(picker);
    picker->focus = SDL_clamp(picker->focus, 0, SDL_max(picker->count - 1, 0));
    arrange_rows(picker);
    flip_redraw();
}

void flip_picker_restart(FlipPicker* picker)
{
    picker->count = 0;
    picker->focus = 0;
    picker->first_row = 0;
}

const FlipPickerEntry* flip_picker_focused(const FlipPicker* picker)
{
    return picker->focus < picker->count ? &(picker->entries[picker->focus]) : NULL;
}

// ----- Moving -----

static int row_of(const FlipPicker* picker, int entry)
{
    int index;

    for (index = 0; index < picker->row_count; index++) {
        const FlipPickerRow* row = &(picker->rows[index]);

        if (entry >= row->first && entry < row->first + row->count) {
            return index;
        }
    }

    return 0;
}

static void move_down(FlipPicker* picker, int step)
{
    int index = row_of(picker, picker->focus);
    int column = picker->focus - picker->rows[index].first;

    // Past the end it goes on at the other one. Labels don't count.
    do {
        index = (index + step + picker->row_count) % picker->row_count;
    } while (picker->rows[index].count == 0);

    picker->focus = picker->rows[index].first + SDL_min(column, picker->rows[index].count - 1);
}

void flip_picker_step(FlipPicker* picker, int dx, int dy)
{
    if (picker->row_count == 0) {
        return;
    }

    flip_picker_settle(picker);
    if (dy != 0) {
        move_down(picker, dy);
    } else if (picker->grid) {
        // From the end of a line on to the next, so nothing is far away.
        picker->focus = (picker->focus + dx + picker->count) % picker->count;
    }
    flip_redraw();
}

// ----- Where things are -----

static int row_height(const FlipPicker* picker, int index)
{
    if (picker->grid) {
        return CELL_HEIGHT + CELL_GAP;
    }

    return picker->rows[index].count == 0 ? LIST_LABEL_HEIGHT : LIST_ROW_HEIGHT;
}

static SDL_Rect rows_rect(const FlipPicker* picker)
{
    SDL_Rect rect = { frame.x + PADDING, frame.y + HEAD_HEIGHT + 6, WIDTH, 0 };
    int bottom = frame.y + frame.h - HINTS_HEIGHT;

    if (picker->footer[0] != '\0') {
        bottom -= FOOTER_HEIGHT;
    }
    if (picker->about != NULL) {
        bottom -= ABOUT_HEIGHT;
    }

    rect.h = bottom - rect.y;
    return rect;
}

// How many rows fit when this one is at the top.
static int rows_from(const FlipPicker* picker, int first)
{
    int room = rows_rect(picker).h;
    int index;

    for (index = first; index < picker->row_count; index++) {
        room -= row_height(picker, index);
        if (room < 0) {
            break;
        }
    }

    return index - first;
}

static void keep_focus_in_view(FlipPicker* picker)
{
    int row = row_of(picker, picker->focus);
    int top = row;

    // With its label, if that's right above.
    if (row > 0 && picker->rows[row - 1].count == 0) {
        top--;
    }

    picker->first_row = SDL_clamp(picker->first_row, 0, top);
    while (picker->first_row + rows_from(picker, picker->first_row) <= row) {
        picker->first_row++;
    }

    // No empty lines at the end while there's more above.
    while (picker->first_row > 0
        && picker->first_row - 1 + rows_from(picker, picker->first_row - 1) >= picker->row_count) {
        picker->first_row--;
    }
}

// ----- Drawing -----

static void draw_tabs(const FlipPicker* picker, int x, int y)
{
    int index;

    x = flip_button(x, y, FLIP_TEXT_LABEL, FLIP_L1) + 8;

    for (index = 0; index < picker->tab_count; index++) {
        int width = flip_text_width(FLIP_TEXT_READ, picker->tabs[index]) + 2 * TAB_PADDING;
        SDL_Rect tab = { x, y - 4, width, 30 };
        bool chosen = index == picker->tab;

        if (chosen) {
            flip_focus(&tab);
        }
        flip_text(x + TAB_PADDING, y - 2, FLIP_TEXT_READ, chosen ? flip_color_text : flip_color_muted, picker->tabs[index]);
        x += width;
    }

    flip_button(x + 8, y, FLIP_TEXT_LABEL, FLIP_R1);
}

static void draw_title(const FlipPicker* picker, int x, int y)
{
    int right = x + WIDTH;

    if (picker->title_turns) {
        x = flip_button(x, y, FLIP_TEXT_LABEL, FLIP_L1) + 10;
        right -= flip_button_width(FLIP_TEXT_LABEL, FLIP_R1) + 10;
    }

    x = flip_text_fitted(x, y - 5, right - x, FLIP_TEXT_TITLE, flip_color_gold, picker->title);

    if (picker->title_turns) {
        flip_button(x + 10, y, FLIP_TEXT_LABEL, FLIP_R1);
    }
}

static void draw_head(const FlipPicker* picker)
{
    int x = frame.x + PADDING;
    int y = frame.y + 11;

    if (picker->tab_count > 0) {
        draw_tabs(picker, x, y);
    } else {
        draw_title(picker, x, y);
    }

    flip_rule(x, frame.y + HEAD_HEIGHT, WIDTH);
}

static void draw_icon(const FlipPickerEntry* entry, const SDL_Rect* rect)
{
    char initial[2] = { entry->name[0], '\0' };
    bool dimmed = entry->reason[0] != '\0';
    bool drawn = false;

    if (entry->icon_on_light) {
        flip_fill_round(rect, 4, color_plate);
    }

    if (entry->icon != TIG_ART_ID_INVALID) {
        drawn = dimmed ? flip_picture_dimmed(rect, entry->icon) : flip_picture(rect, entry->icon);
    }

    if (!drawn) {
        flip_text(rect->x + (rect->w - flip_text_width(FLIP_TEXT_TITLE, initial)) / 2,
            rect->y + (rect->h - flip_text_line_height(FLIP_TEXT_TITLE)) / 2,
            FLIP_TEXT_TITLE,
            dimmed ? flip_color_muted : flip_color_text,
            initial);
    }
}

static void draw_count(const FlipPickerEntry* entry, const SDL_Rect* cell)
{
    int width = flip_text_width(FLIP_TEXT_LABEL, entry->count);
    SDL_Rect tag = { cell->x + cell->w - width - 10, cell->y + cell->h - 21, width + 8, 19 };

    if (entry->count[0] != '\0') {
        flip_fill_round(&tag, 5, color_tag);
        flip_text(tag.x + 4, tag.y - 1, FLIP_TEXT_LABEL, flip_color_text, entry->count);
    }
}

static void draw_cell(const FlipPickerEntry* entry, const SDL_Rect* cell, bool focused)
{
    SDL_Rect inside = { cell->x + 1, cell->y + 1, cell->w - 2, cell->h - 2 };
    SDL_Rect icon = { cell->x + 4, cell->y + 4, cell->w - 8, cell->h - 8 };
    SDL_Rect mark = { cell->x + 3, cell->y + 3, 10, 10 };

    if (focused) {
        flip_focus(cell);
    } else {
        flip_fill_round(cell, 5, entry->on ? flip_color_good : color_cell_edge);
        flip_fill_round(&inside, 4, color_cell);
    }

    draw_icon(entry, &icon);
    draw_count(entry, cell);
    if (entry->favorite) {
        flip_fill_round(&mark, 5, flip_color_gold);
    }
}

static void draw_grid_row(const FlipPicker* picker, const FlipPickerRow* row, int x, int y)
{
    FlipLine lines[2];
    int count;
    int index;

    if (row->label != NULL) {
        count = flip_text_wrap(FLIP_TEXT_LABEL, LABEL_WIDTH - 8, row->label, lines, 2);
        count = SDL_min(count, 2);
        for (index = 0; index < count; index++) {
            int top = y + (CELL_HEIGHT - count * 20) / 2 + index * 20;

            flip_text_line(x, top, FLIP_TEXT_LABEL, flip_color_gold, &(lines[index]));
        }
    }

    for (index = 0; index < row->count; index++) {
        SDL_Rect cell = { x + LABEL_WIDTH + index * CELL_WIDTH, y, CELL_WIDTH - CELL_GAP, CELL_HEIGHT };

        draw_cell(&(picker->entries[row->first + index]), &cell, row->first + index == picker->focus);
    }
}

static bool has_icons(const FlipPicker* picker)
{
    int index;

    for (index = 0; index < picker->count; index++) {
        if (picker->entries[index].icon != TIG_ART_ID_INVALID) {
            return true;
        }
    }

    return false;
}

static void draw_list_entry(const FlipPicker* picker, int index, int x, int y)
{
    const FlipPickerEntry* entry = &(picker->entries[index]);
    SDL_Rect row = { x - 6, y, WIDTH + 2, LIST_ROW_HEIGHT - 2 };
    SDL_Rect icon = { x, y + 2, LIST_ICON_WIDTH - 6, LIST_ROW_HEIGHT - 6 };
    SDL_Rect mark = { x - 1, y + 1, 10, 10 };
    bool dimmed = entry->reason[0] != '\0';
    const char* note = dimmed ? entry->reason : entry->note;
    int right = x + WIDTH - 12;
    char name[96];

    if (index == picker->focus) {
        flip_focus(&row);
    }

    if (has_icons(picker)) {
        if (entry->icon != TIG_ART_ID_INVALID) {
            draw_icon(entry, &icon);
        }
        if (entry->favorite) {
            flip_fill_round(&mark, 5, flip_color_gold);
        }
        x += LIST_ICON_WIDTH;
    }

    right -= flip_text_width(FLIP_TEXT_LABEL, note);
    flip_text(right, y + 8, FLIP_TEXT_LABEL, flip_color_muted, note);

    if (entry->news) {
        right -= flip_text_width(FLIP_TEXT_LABEL, "New") + (note[0] != '\0' ? 12 : 0);
        flip_text(right, y + 8, FLIP_TEXT_LABEL, flip_color_gold, "New");
    }

    if (entry->on) {
        right -= flip_text_width(FLIP_TEXT_LABEL, "in use") + 12;
        flip_text(right, y + 8, FLIP_TEXT_LABEL, flip_color_good, "in use");
    }

    SDL_strlcpy(name, entry->name, sizeof(name));
    if (entry->count[0] != '\0') {
        SDL_snprintf(name, sizeof(name), "%s \xD7 %s", entry->count, entry->name);
    }
    flip_text_fitted(x, y + 5, right - x - 10, FLIP_TEXT_READ, dimmed ? flip_color_muted : flip_color_text, name);
}

static void draw_rows(FlipPicker* picker)
{
    SDL_Rect area = rows_rect(picker);
    SDL_Rect track = { frame.x + frame.w - 14, area.y, SCROLLBAR_WIDTH, area.h - 6 };
    int shown;
    int y = area.y;
    int index;

    keep_focus_in_view(picker);
    shown = rows_from(picker, picker->first_row);

    for (index = picker->first_row; index < picker->first_row + shown; index++) {
        const FlipPickerRow* row = &(picker->rows[index]);

        if (picker->grid) {
            draw_grid_row(picker, row, area.x, y);
        } else if (row->count == 0) {
            flip_text(area.x, y + 7, FLIP_TEXT_LABEL, flip_color_gold, row->label);
        } else {
            draw_list_entry(picker, row->first, area.x, y);
        }
        y += row_height(picker, index);
    }

    flip_scrollbar(&track, picker->first_row, shown, picker->row_count);
}

// The one in focus, in words.
static void draw_about(const FlipPicker* picker)
{
    const FlipPickerEntry* entry = flip_picker_focused(picker);
    SDL_Rect rows = rows_rect(picker);
    int x = rows.x;
    int y = rows.y + rows.h;
    int note_width = flip_text_width(FLIP_TEXT_LABEL, entry->note);
    FlipLine lines[ABOUT_LINES];
    char text[1024] = "";
    int room = ABOUT_LINES;
    int count;
    int index;

    flip_rule(x, y, WIDTH);
    y += 2;
    flip_text_fitted(x, y, WIDTH - note_width - 16, FLIP_TEXT_TITLE, flip_color_gold, entry->name);
    flip_text(x + WIDTH - note_width, y + 6, FLIP_TEXT_LABEL, flip_color_text, entry->note);
    y += flip_text_line_height(FLIP_TEXT_TITLE);

    if (entry->reason[0] != '\0') {
        flip_text_fitted(x, y, WIDTH, FLIP_TEXT_READ, flip_color_poor, entry->reason);
        y += flip_text_line_height(FLIP_TEXT_READ);
        room--;
    }

    picker->about(entry, text, sizeof(text));
    count = flip_text_wrap(FLIP_TEXT_READ, WIDTH, text, lines, room);
    for (index = 0; index < SDL_min(count, room); index++) {
        if (index == room - 1 && count > room) {
            // As much of the rest as fits, and an ellipsis.
            flip_text_fitted(x, y, WIDTH, FLIP_TEXT_READ, flip_color_text, lines[index].start);
        } else {
            flip_text_line(x, y, FLIP_TEXT_READ, flip_color_text, &(lines[index]));
        }
        y += flip_text_line_height(FLIP_TEXT_READ);
    }
}

void flip_picker_draw(FlipPicker* picker, const FlipHint* hints, int hint_count)
{
    int x = frame.x + PADDING;
    int bottom = frame.y + frame.h - HINTS_HEIGHT;

    flip_notice_place_above((picker->footer[0] != '\0' ? bottom - FOOTER_HEIGHT : bottom) - 4);

    flip_dim();
    flip_panel(&frame);
    draw_head(picker);

    if (picker->row_count == 0) {
        flip_text_block(x, frame.y + HEAD_HEIGHT + 14, WIDTH, FLIP_TEXT_READ, flip_color_muted, picker->nothing);
    } else {
        draw_rows(picker);
        if (picker->about != NULL) {
            draw_about(picker);
        }
    }

    if (picker->footer[0] != '\0') {
        flip_rule(x, bottom - FOOTER_HEIGHT, WIDTH);
        flip_text_fitted(x, bottom - FOOTER_HEIGHT + 4, WIDTH, FLIP_TEXT_LABEL, flip_color_text, picker->footer);
    }

    flip_hints(bottom, hints, hint_count);
}

// The label the one in focus comes under.
static const char* focused_section(const FlipPicker* picker)
{
    const char* label = "";
    int index;

    for (index = 0; index < picker->section_count && picker->sections[index].first <= picker->focus; index++) {
        label = picker->sections[index].label;
    }

    return label;
}

void flip_picker_describe(const FlipPicker* picker, char* text, size_t size)
{
    const FlipPickerEntry* entry = flip_picker_focused(picker);

    SDL_snprintf(text, size, "tab=%s count=%d focus=%d news=%d name=%s number=%s note=%s on=%d favorite=%d reason=%s section=%s footer=%s",
        picker->tab_count > 0 ? picker->tabs[picker->tab] : picker->title,
        picker->count,
        picker->focus,
        entry != NULL && entry->news,
        entry != NULL ? entry->name : "",
        entry != NULL ? entry->count : "",
        entry != NULL ? entry->note : "",
        entry != NULL && entry->on,
        entry != NULL && entry->favorite,
        entry != NULL ? entry->reason : "",
        focused_section(picker),
        picker->footer);
}
