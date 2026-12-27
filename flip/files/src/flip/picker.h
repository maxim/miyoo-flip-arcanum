#ifndef ARCANUM_FLIP_PICKER_H_
#define ARCANUM_FLIP_PICKER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <tig/tig.h>

#include "flip/paint.h"

// A panel of things to pick from: a grid of icons, or a list of names. It only
// keeps, moves through and draws them. What they mean is up to its owner.
//
// The owner fills it from the state of the game whenever that may have changed,
// and right before it acts on an entry. So nothing in here is ever old.

typedef struct FlipPickerEntry {
    // What it stands for. The same entry has the same three numbers each time
    // the picker is filled, so the focus stays on it.
    int kind;
    int data;
    int64_t obj;

    char name[80];

    // A few words more, such as what it costs.
    char note[48];

    // On the corner of the icon.
    char count[8];

    // Why it can't be used now. It's dimmed if this isn't empty.
    char reason[80];

    tig_art_id_t icon;

    // Pictures of items are dark, for the light leather of the game's windows,
    // so they get something light behind them.
    bool icon_on_light;

    // Already in use.
    bool on;

    bool favorite;

    // Something in there is new.
    bool news;
} FlipPickerEntry;

// A line on the screen: either a label or up to a full line of entries.
typedef struct FlipPickerRow {
    const char* label;
    int first;
    int count;
} FlipPickerRow;

typedef struct FlipPickerSection {
    char label[40];
    int first;
} FlipPickerSection;

// Start with all of it zero.
typedef struct FlipPicker {
    char title[80];

    // Or tabs instead of the title.
    const char* const* tabs;
    int tab_count;
    int tab;

    // L1 and R1 go to someone else or something else, named by the title.
    bool title_turns;

    // Icons side by side, with a description of the one in focus. Otherwise a
    // list of names.
    bool grid;

    // Says more about the entry in focus, beneath the rows. Can be NULL.
    void (*about)(const FlipPickerEntry* entry, char* text, size_t size);

    // Instead of entries, if there are none.
    char nothing[160];

    // A line below everything.
    char footer[96];

    // The rest is worked out by the functions below.
    FlipPickerEntry* entries;
    int count;
    int capacity;
    FlipPickerSection sections[32];
    int section_count;
    FlipPickerRow* rows;
    int row_count;
    int focus;
    int first_row;
    FlipPickerEntry kept;
    bool keeps;

    // When the game took away what was in focus, so something else is now.
    Uint64 slipped_ms;
} FlipPicker;

// Empties it, but remembers what was in focus.
void flip_picker_begin(FlipPicker* picker);

// What's added after this comes under a label.
void flip_picker_section(FlipPicker* picker, const char* label);

// Fill in the entry that's returned before adding the next one. NULL if there's
// no memory left.
FlipPickerEntry* flip_picker_add(FlipPicker* picker, int kind, int data, int64_t obj);

void flip_picker_end(FlipPicker* picker);

// Starts at the top again, for other contents.
void flip_picker_restart(FlipPicker* picker);

// Whether a press can be meant for what's in focus. It can't right after the
// game took away what was there: that would do something nobody asked for.
bool flip_picker_is_steady(const FlipPicker* picker);

// The player did that themselves, by taking or using it up, so they know.
void flip_picker_settle(FlipPicker* picker);

// NULL if it's empty.
const FlipPickerEntry* flip_picker_focused(const FlipPicker* picker);

void flip_picker_step(FlipPicker* picker, int dx, int dy);
void flip_picker_draw(FlipPicker* picker, const FlipHint* hints, int hint_count);
void flip_picker_describe(const FlipPicker* picker, char* text, size_t size);

#endif /* ARCANUM_FLIP_PICKER_H_ */
