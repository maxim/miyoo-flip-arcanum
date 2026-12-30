#ifndef ARCANUM_FLIP_FONT_H_
#define ARCANUM_FLIP_FONT_H_

#include <SDL3/SDL.h>

// Turns the font into one texture that holds every letter in every size, and
// the few shapes we draw with. Only paint.c needs this.

typedef struct FlipGlyph {
    // Where it is in the texture.
    SDL_Rect source;

    // From where the pen is, on the line the letters stand on, to its top left.
    int left;
    int top;
} FlipGlyph;

typedef struct FlipFontMetrics {
    // From the top of a line to where the letters stand, and to the next line.
    int ascent;
    int line_height;
} FlipFontMetrics;

#define FLIP_FONT_MIN_RADIUS 2
#define FLIP_FONT_MAX_RADIUS 14

FlipFontMetrics flip_font_metrics(int size);

// The letter for one of Unicode's codepoints, or a question mark if we don't have it.
unsigned char flip_font_letter(Uint32 codepoint);

// How far the pen moves for a letter, given the one after it. Letters are in
// Windows-1252, like all of the game's texts.
float flip_font_advance(int size, unsigned char letter, unsigned char next);

// `half` picks the version that sits half a pixel further to the right, so
// letters can be spaced evenly.
const FlipGlyph* flip_font_glyph(int size, unsigned char letter, bool half);

// A filled circle with a smooth edge, 2 * radius wide.
SDL_Rect flip_font_disc(int radius);

// A few solid pixels, for plain areas.
SDL_FPoint flip_font_solid(void);

// The texture, white with the shapes in its alpha. Made on first use.
SDL_Texture* flip_font_texture(SDL_Renderer* renderer);
SDL_Point flip_font_texture_size(void);

// The graphics driver lost its textures.
void flip_font_forget_texture(void);

#endif /* ARCANUM_FLIP_FONT_H_ */
