#ifndef ARCANUM_FLIP_READER_H_
#define ARCANUM_FLIP_READER_H_

#include <stdbool.h>
#include <stddef.h>

#include "flip/layer.h"
#include "flip/paint.h"

// A long text in large type that fills the screen and scrolls: books, letters,
// explanations, everything that was said.

typedef enum FlipReaderStyle {
    FLIP_READER_PLAIN,
    FLIP_READER_CENTERED,
    FLIP_READER_HEADING,

    // Smaller and in gold, for who says something, or what a part is about.
    FLIP_READER_LABEL,

    // Less important.
    FLIP_READER_MUTED,
} FlipReaderStyle;

typedef struct FlipReaderRow {
    FlipReaderStyle style;
    FlipLine line;

    // Extra room above it.
    int gap;
} FlipReaderRow;

// Start with all of it zero.
typedef struct FlipReader {
    char title[160];

    // The texts, which the rows point into.
    char** texts;
    int text_count;

    FlipReaderRow* rows;
    int row_count;

    // The row at the top.
    int first;
} FlipReader;

// Empties it, for something new.
void flip_reader_clear(FlipReader* reader, const char* title);

// Adds a paragraph. It keeps a copy of the text.
void flip_reader_add(FlipReader* reader, FlipReaderStyle style, const char* text);

// Scrolls to where the text ends.
void flip_reader_to_end(FlipReader* reader);

// Whether there's more than fits on the screen.
bool flip_reader_scrolls(const FlipReader* reader);

// The D-pad: up and down by two lines, left and right by a page.
void flip_reader_step(FlipReader* reader, int dx, int dy);

void flip_reader_draw(const FlipReader* reader, const FlipHint* hints, int hint_count);
void flip_reader_describe(const FlipReader* reader, char* text, size_t size);

// ----- As a panel -----

// Opens a panel with a text on top of everything. A, B and X close it.
void flip_reader_open(const char* title, const char* text);

// The same for several paragraphs: fill in the page first, then open it.
extern FlipReader flip_reader_page;
extern const FlipLayer flip_reader_layer;
void flip_reader_open_page(void);

#endif /* ARCANUM_FLIP_READER_H_ */
