#ifndef ARCANUM_FLIP_PAINT_H_
#define ARCANUM_FLIP_PAINT_H_

#include <stdbool.h>

#include <SDL3/SDL.h>
#include <tig/tig.h>

#include "flip/pad.h"

// Everything we draw ourselves, in the Flip's own 640x480 pixels. Draw only
// from a layer's `draw`. Measuring works at any time.
//
// Texts are in Windows-1252, as the game has them. `sampler.c` shows all of it.

// The sizes of the text, in pixels.
#define FLIP_TEXT_LABEL 16
#define FLIP_TEXT_READ 20
#define FLIP_TEXT_TITLE 24

extern const SDL_Color flip_color_text;
extern const SDL_Color flip_color_muted; // can't be used now, or less important
extern const SDL_Color flip_color_gold; // titles, and whatever is in focus
extern const SDL_Color flip_color_ink; // on light ground
extern const SDL_Color flip_color_good;
extern const SDL_Color flip_color_fair;
extern const SDL_Color flip_color_poor;

// ----- Text -----

int flip_text_width(int size, const char* text);
int flip_text_line_height(int size);

// One line with its top left corner here. Returns where it ends.
int flip_text(int x, int y, int size, SDL_Color color, const char* text);

// The same with a dark edge, readable on any ground.
int flip_text_outlined(int x, int y, int size, SDL_Color color, const char* text);

// Cuts off what doesn't fit into this width, and ends it with an ellipsis.
int flip_text_fitted(int x, int y, int width, int size, SDL_Color color, const char* text);

// The same in the text itself, for whoever has to know how wide it gets.
void flip_text_shorten(char* text, int size, int width);

// A line of a longer text.
typedef struct FlipLine {
    const char* start;
    int length;
} FlipLine;

// Breaks a text into lines of at most this width. Returns how many there are,
// even if that's more than `max` allows to be stored. `lines` may be NULL.
int flip_text_wrap(int size, int width, const char* text, FlipLine* lines, int max);

// Draws one of those lines.
int flip_text_line(int x, int y, int size, SDL_Color color, const FlipLine* line);
int flip_text_line_width(int size, const FlipLine* line);

// How tall a text gets at this width, and all of it drawn. Both return its
// height.
int flip_text_block_height(int width, int size, const char* text);
int flip_text_block(int x, int y, int width, int size, SDL_Color color, const char* text);

// ----- Areas -----

void flip_fill(const SDL_Rect* rect, SDL_Color color);
void flip_fill_round(const SDL_Rect* rect, int radius, SDL_Color color);

// Any shape with four corners: top left, top right, bottom left, bottom right.
void flip_fill_shape(const SDL_FPoint corners[4], SDL_Color color);

void flip_line(SDL_FPoint from, SDL_FPoint to, float width, SDL_Color color);

// Darkens the whole screen behind a panel.
void flip_dim(void);

// A panel with a brass edge.
void flip_panel(const SDL_Rect* rect);

// The row of a list that's in focus.
void flip_focus(const SDL_Rect* rect);

// A dark, see-through backdrop for text over the world.
void flip_backdrop(const SDL_Rect* rect);

// The same while it fades: 1 is all of it, 0 nothing.
void flip_backdrop_faded(const SDL_Rect* rect, float strength);

// A bar that's filled from 0 to 1.
void flip_bar(const SDL_Rect* rect, float filled, SDL_Color color);

// A thin line of brass between two parts of a panel.
void flip_rule(int x, int y, int width);

// Shows which part of something long is on the screen: `shown` of `total`,
// starting with `first`. Draws nothing if all of it is.
void flip_scrollbar(const SDL_Rect* track, int first, int shown, int total);

// ----- Buttons -----

// The button as it looks on the Flip, for a line of text of this size. Returns
// where it ends.
int flip_button(int x, int y, int size, FlipButton button);
int flip_button_width(int size, FlipButton button);

// The button and what it does, readable on any ground. Returns where it ends.
int flip_hint(int x, int y, int size, FlipButton button, const char* label);
int flip_hint_width(int size, FlipButton button, const char* label);

// What the buttons do, side by side in the middle, at the bottom of a page or a
// panel. Leaves out hints without a label.
typedef struct FlipHint {
    FlipButton button;
    const char* label;
} FlipHint;

void flip_hints(int y, const FlipHint* hints, int count);

// ----- The game's pictures -----

// Draws a picture from the game, as large as fits into `rect` without
// stretching or enlarging it, in the middle. Returns false if there's none.
bool flip_picture(const SDL_Rect* rect, tig_art_id_t art_id);

// The same for something that can't be used now.
bool flip_picture_dimmed(const SDL_Rect* rect, tig_art_id_t art_id);

// Draws what the engine has drawn into a buffer, such as the picture of a save,
// as large as fits into `rect` without stretching it.
bool flip_picture_buffer(const SDL_Rect* rect, TigVideoBuffer* video_buffer);

// Someone's portrait, by its number (`portrait_get`), filling `rect`. Returns
// false if there's none.
bool flip_portrait(const SDL_Rect* rect, int portrait);

// ----- For flip.c -----

void flip_paint_begin(SDL_Renderer* renderer);
void flip_paint_end(void);

// The graphics driver lost its textures.
void flip_paint_forget_textures(void);

#endif /* ARCANUM_FLIP_PAINT_H_ */
