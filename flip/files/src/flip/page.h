#ifndef ARCANUM_FLIP_PAGE_H_
#define ARCANUM_FLIP_PAGE_H_

#include <stdbool.h>

#include <SDL3/SDL.h>

#include "flip/pad.h"
#include "flip/paint.h"
#include "flip/reader.h"
#include "game/timeevent.h"

// What our full-screen pages have in common. A page replaces the picture of one
// of the game's windows, in type that's large enough to read. The window stays
// open underneath, and the page works it through the engine's own functions.
//
// All pages look and work alike:
//
//   top       which window this is, and L1 and R1 to the ones next to it
//   middle    what it shows
//   bottom    what the buttons do with whatever is in focus

// Between the lines at the top and at the bottom.
#define FLIP_PAGE_TOP 38
#define FLIP_PAGE_BOTTOM 448
#define FLIP_PAGE_MARGIN 14
#define FLIP_PAGE_WIDTH (640 - 2 * FLIP_PAGE_MARGIN)

// ----- The frame -----

// Covers the screen, with a title on the left and a note on the right. Either
// may be NULL.
void flip_page_begin(const char* title, const char* note);

// The same with the hero's windows that L1 and R1 go through at the top.
typedef enum FlipWindow {
    FLIP_WINDOW_INVENTORY,
    FLIP_WINDOW_CHARACTER,
    FLIP_WINDOW_LOGBOOK,
    FLIP_WINDOW_SCHEMATICS,
    FLIP_WINDOW_MAP,
    FLIP_WINDOW_COUNT,
} FlipWindow;

void flip_page_begin_window(FlipWindow window);

// For the next page to begin: leaves this part of the screen to the game's own
// picture, for instance a map.
void flip_page_leave_open(const SDL_Rect* part);

// The line at the bottom. Hints with an empty label are left out, and one
// without a label ends them.
void flip_page_hints(const FlipHint* hints);

// The parts of a window, side by side, with the current one lit up. Returns
// where the space beneath starts.
int flip_page_tabs(int y, const char* const* names, int count, int current);

// ----- Lists -----

typedef struct FlipList {
    int selected;

    // The one at the top of what's shown.
    int first;
} FlipList;

// How long it takes to see that the game put something else into focus. A press
// before that was meant for what was there.
#define FLIP_SLIP_MS 400

// Moves through a list. At its end, a new press goes on at the other end, but
// holding the button stops there. Returns false if nothing changed.
bool flip_list_step(FlipList* list, int count, int by);

// Keeps the selection within the list and what's shown around it. Call it
// before drawing.
void flip_list_follow(FlipList* list, int count, int shown);

// The same for rows of different heights in this much room. Returns how many are
// shown.
int flip_list_follow_heights(FlipList* list, int count, int room, int (*height)(int index));

// Shows how much there is above and below, if there is.
void flip_list_scrollbar(const SDL_Rect* area, const FlipList* list, int count, int shown);

// ----- Panels that any page can open -----

// A few things to choose from. `chosen` gets the index. B chooses nothing.
// The longest list is that of known places, and the engine holds 199 of them.
#define FLIP_CHOICE_MAX 200
#define FLIP_CHOICE_LENGTH 80

void flip_choice_begin(const char* title);
void flip_choice_add(int value, const char* label);

// The same with what it costs on the right, and why it can't be done now. Then
// it's dim, the reason is at the bottom, and A does nothing. Both may be empty.
void flip_choice_add_with(int value, const char* label, const char* cost, const char* blocker);

void flip_choice_open(void (*chosen)(int value));

// Which one is in focus at first, if it isn't the first.
void flip_choice_focus(int value);

// A few lines to read above the choices.
void flip_choice_text(const char* text);

// Asks before something that can't be undone. The harmless answer comes first
// and is in focus, and B is the same. `go_on` is for the other one.
// If they've as good as said yes already, `flip_ask_likely` has that in focus.
void flip_ask_likely(const char* title, const char* text, const char* no, const char* yes, void (*go_on)(void));
void flip_ask(const char* title, const char* text, const char* no, const char* yes, void (*go_on)(void));

// ----- Small things -----

// Cuts a text off at the end of its first line.
void flip_first_line(char* text);

// A time as the logbook writes it, such as "3:05pm", and with the day in front
// of it, such as "Jan 1, 1885  3:05pm".
void flip_time_text(DateTime* datetime, char* text, size_t size);
void flip_date_text(DateTime* datetime, char* text, size_t size);

// One of the engine's message files, or "" without this line.
const char* flip_mes(int file, int number);

#endif /* ARCANUM_FLIP_PAGE_H_ */
