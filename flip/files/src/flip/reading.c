#include "flip/grounds.h"

#include "flip/guide.h"
#include "flip/reader.h"
#include "ui/written_ui.h"

// Books, letters, newspapers, telegrams and plaques in large type. The game's
// own window stays open unseen. Pictures are still its business.

#define FILLER_PARAGRAPHS 8
#define LONGEST_HEADING 100

static FlipReader reader;

// What's in it.
static WrittenType shown_type;
static int shown_number;

// In the game's fonts these are flourishes around a heading.
static bool is_flourish(char letter)
{
    return letter == '_' || letter == '[' || letter == ']' || letter == ' ';
}

static void copy_without_flourishes(const char* text, char* copy, size_t size)
{
    size_t length;

    while (is_flourish(*text)) {
        text++;
    }

    SDL_strlcpy(copy, text, size);
    length = SDL_strlen(copy);
    while (length > 0 && is_flourish(copy[length - 1])) {
        copy[--length] = '\0';
    }
}

static void add_heading(const char* text)
{
    char heading[256];

    copy_without_flourishes(text, heading, sizeof(heading));
    flip_reader_add(&reader, FLIP_READER_HEADING, heading);
}

static void add(const char* text, bool centered, bool first)
{
    if (text[0] == '_') {
        add_heading(text);
    } else if (first && SDL_strlen(text) < LONGEST_HEADING) {
        add_heading(text);
    } else {
        flip_reader_add(&reader, centered ? FLIP_READER_CENTERED : FLIP_READER_PLAIN, text);
    }
}

// Whether what's at the top is its name: a headline, or the title of a book.
static bool begins_with_heading(bool centered)
{
    return written_ui_type_get() == WRITTEN_TYPE_NEWSPAPER
        || (written_ui_type_get() == WRITTEN_TYPE_BOOK && centered);
}

static void write_title(char* title, size_t size)
{
    switch (written_ui_type_get()) {
    case WRITTEN_TYPE_NOTE:
        SDL_strlcpy(title, "Note", size);
        break;
    case WRITTEN_TYPE_NEWSPAPER:
        copy_without_flourishes(written_ui_newspaper_name(), title, size);
        break;
    case WRITTEN_TYPE_TELEGRAM:
        SDL_strlcpy(title, "Telegram", size);
        break;
    default:
        // Books and plaques begin with their own.
        title[0] = '\0';
        break;
    }
}

static void fill(void)
{
    const char* text;
    char title[80];
    bool centered;
    int index;

    write_title(title, sizeof(title));
    flip_reader_clear(&reader, title);
    shown_type = written_ui_type_get();
    shown_number = written_ui_num_get();

    for (index = 0; written_ui_paragraph(index, &text, &centered); index++) {
        add(text, centered, index == 0 && begins_with_heading(centered));
    }

    if (written_ui_type_get() == WRITTEN_TYPE_NEWSPAPER) {
        for (index = 0; index < FILLER_PARAGRAPHS && written_ui_filler_article(index, &text); index++) {
            add(text, false, false);
        }
    }
}

static void enter(void)
{
    // Coming back from the guide, it stays where it was. But while something
    // covered it, the game may have opened another text.
    if (reader.row_count == 0
        || shown_type != written_ui_type_get()
        || shown_number != written_ui_num_get()) {
        fill();
    }
}

static void leave(void)
{
    if (!written_ui_has_text()) {
        flip_reader_clear(&reader, "");
    }
}

static bool press(FlipButton button)
{
    if (button == FLIP_A || button == FLIP_B) {
        written_ui_close();
        return true;
    }

    return button != FLIP_START ? true : flip_usual_press(button);
}

static void step(int dx, int dy)
{
    flip_reader_step(&reader, dx, dy);
}

static void draw(void)
{
    const FlipHint hints[] = {
        { FLIP_LEFT, flip_reader_scrolls(&reader) ? "Turn the page" : NULL },
        { FLIP_B, "Close" },
    };

    flip_reader_draw(&reader, hints, SDL_arraysize(hints));
}

static void guide(void)
{
    flip_guide_dpad("Scroll, turn the page");
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    flip_reader_describe(&reader, text, size);
}

const FlipLayer flip_reading_layer = {
    .name = "reading",
    .still = FLIP_STILL_IN_FIGHT,
    .active = written_ui_has_text,
    .view = FLIP_VIEW_WORLD,
    .stick_steps = true,
    .enter = enter,
    .leave = leave,
    .press = press,
    .step = step,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
