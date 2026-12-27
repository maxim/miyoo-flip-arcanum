#include "flip/keyboard.h"

#include <string.h>

#include "flip/guide.h"
#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/view.h"

#define ROWS 4
#define COLUMNS 10

#define KEY_PITCH_X 60
#define KEY_PITCH_Y 47

#define MAX_TEXT 512
#define MAX_LINES 40

// The press that opened it may be one of several. Without this, the next one
// would already be a letter.
#define DEAF_MS 350

// How much of a note is in sight while typing.
#define NOTE_LINES 3

static const SDL_Color color_key = { 66, 52, 36, 255 };
static const SDL_Color color_field = { 14, 10, 6, 255 };

static const char* const board[ROWS] = {
    "1234567890",
    "qwertyuiop",
    "asdfghjkl'",
    "zxcvbnm,.-",
};

static FlipKeyboardKind kind;
static char title[80];
static char text[MAX_TEXT];
static int max_length;
static void (*on_done)(const char* text);

static int row;
static int column;

static Uint64 opened_ms;

// For the next letter only.
static bool other_case;

static const FlipLayer keyboard_layer;

void flip_keyboard_open(FlipKeyboardKind new_kind,
    const char* new_title,
    const char* new_text,
    int length,
    void (*done)(const char* text))
{
    kind = new_kind;
    SDL_strlcpy(title, new_title, sizeof(title));
    SDL_strlcpy(text, new_text, sizeof(text));
    max_length = SDL_min(length, MAX_TEXT - 1);
    on_done = done;

    // G, in the middle of the board.
    row = 2;
    column = 4;
    other_case = false;
    opened_ms = SDL_GetTicks();
    flip_layer_open(&keyboard_layer);
}

// ----- Letters -----

static bool starts_sentence(void)
{
    size_t length = strlen(text);

    while (length > 0 && text[length - 1] == ' ') {
        length--;
    }

    return length == 0 || text[length - 1] == '.' || text[length - 1] == '\n';
}

static bool wants_capital(void)
{
    size_t length = strlen(text);

    if (length == 0 || text[length - 1] == '\n') {
        return true;
    }

    return text[length - 1] == ' ' && (kind != FLIP_KEYBOARD_NOTE || starts_sentence());
}

static char letter_at(int at_row, int at_column)
{
    char letter = board[at_row][at_column];

    // An apostrophe can't be in the name of a save.
    if (letter == '\'' && kind == FLIP_KEYBOARD_FILE) {
        return '_';
    }

    if (letter >= 'a' && letter <= 'z' && wants_capital() != other_case) {
        return (char)(letter - 'a' + 'A');
    }

    return letter;
}

static void type(char letter)
{
    size_t length = strlen(text);

    if ((int)length < max_length) {
        text[length] = letter;
        text[length + 1] = '\0';
        other_case = false;
    }
}

static void delete_letter(void)
{
    size_t length = strlen(text);

    if (length > 0) {
        text[length - 1] = '\0';
    }
}

static void delete_or_cancel(void)
{
    if (text[0] == '\0') {
        flip_layer_close(&keyboard_layer);
    } else {
        delete_letter();
    }
}

// ----- Buttons -----

static void finish(void)
{
    char typed[MAX_TEXT];

    // `done` may open the keyboard again.
    SDL_strlcpy(typed, text, sizeof(typed));
    flip_layer_close(&keyboard_layer);
    on_done(typed);
}

static bool press(FlipButton button)
{
    flip_redraw();

    switch (button) {
    case FLIP_A:
        if (SDL_GetTicks() - opened_ms >= DEAF_MS) {
            type(letter_at(row, column));
        }
        break;
    case FLIP_B:
        delete_or_cancel();
        break;
    case FLIP_X:
        type(' ');
        break;
    case FLIP_L1:
        other_case = !other_case;
        break;
    case FLIP_R1:
        if (kind == FLIP_KEYBOARD_NOTE) {
            type('\n');
        }
        break;
    case FLIP_Y:
    case FLIP_START:
        finish();
        break;
    default:
        break;
    }

    return true;
}

static void step(int dx, int dy)
{
    column = (column + dx + COLUMNS) % COLUMNS;
    row = (row + dy + ROWS) % ROWS;
    flip_redraw();
}

// Holding B clears faster than pressing it for every letter.
static void tick(float seconds)
{
    static float held;

    held = flip_pad.held[FLIP_B] ? held + seconds : 0.0f;
    if (held > 0.4f) {
        held -= 0.07f;
        delete_letter();
        flip_redraw();
    }
}

// ----- Drawing -----

static int draw_name(int y)
{
    SDL_Rect field = { 20, y, 600, 36 };
    const char* end = text;
    SDL_Rect cursor;

    // Its end, if it's too long.
    while (flip_text_width(FLIP_TEXT_TITLE, end) > field.w - 28) {
        end++;
    }

    flip_fill_round(&field, 6, color_field);
    cursor = (SDL_Rect) { field.x + 14, field.y + 7, 2, 22 };
    cursor.x = flip_text(field.x + 12, field.y + 3, FLIP_TEXT_TITLE, flip_color_text, end) + 2;
    flip_fill(&cursor, flip_color_gold);
    return field.y + field.h;
}

static int draw_note(int y)
{
    static FlipLine lines[MAX_LINES];
    int height = flip_text_line_height(FLIP_TEXT_READ);
    SDL_Rect field = { 20, y, 600, NOTE_LINES * height + 10 };
    SDL_Rect cursor = { field.x + 12, field.y + 8, 2, height - 6 };
    size_t length = strlen(text);
    int count = SDL_min(flip_text_wrap(FLIP_TEXT_READ, field.w - 36, text, lines, MAX_LINES), MAX_LINES);
    bool new_line = length == 0 || text[length - 1] == '\n';
    int first;
    int index;

    if (new_line && count > 0 && lines[count - 1].length == 0) {
        count--;
    }

    flip_fill_round(&field, 6, color_field);
    first = SDL_max(count + new_line - NOTE_LINES, 0);
    for (index = first; index < count; index++) {
        int top = field.y + 5 + (index - first) * height;

        cursor.x = flip_text_line(field.x + 12, top, FLIP_TEXT_READ, flip_color_text, &(lines[index])) + 2;
        cursor.y = top + 3;
    }
    if (new_line) {
        cursor.x = field.x + 12;
        cursor.y = field.y + 8 + (count - first) * height;
    }

    flip_fill(&cursor, flip_color_gold);
    return field.y + field.h;
}

static void draw_board(int y)
{
    int left = (FLIP_SCREEN_WIDTH - COLUMNS * KEY_PITCH_X) / 2;
    int at_row;
    int at_column;

    for (at_row = 0; at_row < ROWS; at_row++) {
        for (at_column = 0; at_column < COLUMNS; at_column++) {
            bool focused = at_row == row && at_column == column;
            char label[2] = { letter_at(at_row, at_column), '\0' };
            SDL_Rect key = {
                left + at_column * KEY_PITCH_X + 3,
                y + at_row * KEY_PITCH_Y,
                KEY_PITCH_X - 6,
                KEY_PITCH_Y - 6,
            };

            flip_fill_round(&key, 6, focused ? flip_color_gold : color_key);
            flip_text(key.x + (key.w - flip_text_width(FLIP_TEXT_TITLE, label)) / 2,
                key.y + (key.h - flip_text_line_height(FLIP_TEXT_TITLE)) / 2,
                FLIP_TEXT_TITLE,
                focused ? flip_color_ink : flip_color_text,
                label);
        }
    }
}

static void draw(void)
{
    const FlipHint typing[] = {
        { FLIP_A, "Type" },
        { FLIP_B, text[0] != '\0' ? "Delete" : "Cancel" },
        { FLIP_X, "Space" },
        { FLIP_L1, "Shift" },
    };
    static const FlipHint ending[] = { { FLIP_START, "Done" } };
    static const FlipHint note_ending[] = { { FLIP_R1, "New line" }, { FLIP_START, "Done" } };
    int field_height = kind == FLIP_KEYBOARD_NOTE ? NOTE_LINES * flip_text_line_height(FLIP_TEXT_READ) + 10 : 36;
    SDL_Rect panel = { 0, 0, FLIP_SCREEN_WIDTH, 0 };
    int y;

    panel.h = 12 + 30 + field_height + 10 + ROWS * KEY_PITCH_Y + 68;
    panel.y = FLIP_SCREEN_HEIGHT - panel.h;
    flip_dim();
    flip_panel(&panel);
    flip_notice_place_above(panel.y - 4);

    y = panel.y + 10;
    flip_text_fitted(24, y, 592, FLIP_TEXT_READ, flip_color_gold, title);
    y += 30;
    y = (kind == FLIP_KEYBOARD_NOTE ? draw_note(y) : draw_name(y)) + 10;
    draw_board(y);

    y += ROWS * KEY_PITCH_Y + 2;
    flip_hints(y, typing, SDL_arraysize(typing));
    if (kind == FLIP_KEYBOARD_NOTE) {
        flip_hints(y + 30, note_ending, SDL_arraysize(note_ending));
    } else {
        flip_hints(y + 30, ending, SDL_arraysize(ending));
    }
}

static void guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, "Type the letter", NULL);
    flip_guide_button(FLIP_B, "Delete the last letter, or close it without one", "Delete more");
    flip_guide_button(FLIP_X, "Space", NULL);
    flip_guide_button(FLIP_L1, "Large or small letters", NULL);
    if (kind == FLIP_KEYBOARD_NOTE) {
        flip_guide_button(FLIP_R1, "New line", NULL);
    }
    flip_guide_button(FLIP_START, "Done", NULL);
}

static void describe(char* out, size_t size)
{
    SDL_snprintf(out, size, "title=%s key=%c text=%s", title, letter_at(row, column), text);
}

static const FlipLayer keyboard_layer = {
    .name = "keyboard",
    .still = FLIP_STILL_IN_FIGHT,
    .stick_steps = true,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
