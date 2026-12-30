#include "flip/font.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// This is a library we don't change, so its warnings aren't ours.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "flip/stb_truetype.h"
#pragma GCC diagnostic pop

#include "flip/paint.h"

#define FIRST_LETTER 32
#define LETTER_COUNT (256 - FIRST_LETTER)
#define SIZE_COUNT 3

#define ATLAS_WIDTH 1024
#define ATLAS_MAX_HEIGHT 1024

#define SOLID_SIZE 4

// From one line to the next, as a part of the text's size.
#define LINE_HEIGHT 1.3f

#define KERN_UNKNOWN INT16_MIN

extern const unsigned char flip_font_data[];

typedef struct Face {
    float scale;
    FlipFontMetrics metrics;
    float advances[LETTER_COUNT];
    FlipGlyph glyphs[LETTER_COUNT][2];
} Face;

static const int sizes[SIZE_COUNT] = { FLIP_TEXT_LABEL, FLIP_TEXT_READ, FLIP_TEXT_TITLE };

static stbtt_fontinfo font;
static Face faces[SIZE_COUNT];
static SDL_Rect discs[FLIP_FONT_MAX_RADIUS + 1];
static SDL_Rect solid;

// Looked up as they're needed, because there are many and it's slow.
static int16_t kerns[LETTER_COUNT][LETTER_COUNT];

// How much of each pixel is covered. Filled row by row, from top to bottom.
static Uint8* coverage;
static int row_x;
static int row_y;
static int row_height;

static SDL_Texture* texture;

// Windows-1252 is Latin-1, except for these.
static const Uint16 codepoints_80[32] = {
    // clang-format off
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
    // clang-format on
};

static int codepoint(unsigned char letter)
{
    if (letter >= 0x80 && letter < 0xA0) {
        return codepoints_80[letter - 0x80];
    }

    return letter;
}

unsigned char flip_font_letter(Uint32 wanted)
{
    int letter;

    for (letter = FIRST_LETTER; letter < 256; letter++) {
        if (codepoint((unsigned char)letter) == (int)wanted) {
            return (unsigned char)letter;
        }
    }

    return '?';
}

// Anything that can't be seen takes the place of a space.
static int letter_index(unsigned char letter)
{
    return letter < FIRST_LETTER ? 0 : letter - FIRST_LETTER;
}

// Finds room for a shape, with an empty border so neighbors don't bleed in.
static SDL_Rect take_room(int width, int height)
{
    SDL_Rect rect;

    if (row_x + width + 1 > ATLAS_WIDTH) {
        row_x = 1;
        row_y += row_height + 1;
        row_height = 0;
    }

    SDL_assert_release(row_y + height + 1 <= ATLAS_MAX_HEIGHT);

    rect = (SDL_Rect) { row_x, row_y, width, height };
    row_x += width + 1;
    row_height = SDL_max(row_height, height);
    return rect;
}

static Uint8* pixel(int x, int y)
{
    return coverage + y * ATLAS_WIDTH + x;
}

static void draw_glyph(Face* face, int index, bool half)
{
    FlipGlyph* glyph = &(face->glyphs[index][half]);
    int id = stbtt_FindGlyphIndex(&font, codepoint((unsigned char)(index + FIRST_LETTER)));
    float shift = half ? 0.5f : 0.0f;
    int right;
    int bottom;

    stbtt_GetGlyphBitmapBoxSubpixel(&font, id, face->scale, face->scale, shift, 0.0f,
        &(glyph->left), &(glyph->top), &right, &bottom);

    if (right <= glyph->left || bottom <= glyph->top) {
        return;
    }

    glyph->source = take_room(right - glyph->left, bottom - glyph->top);
    stbtt_MakeGlyphBitmapSubpixel(&font,
        pixel(glyph->source.x, glyph->source.y),
        glyph->source.w,
        glyph->source.h,
        ATLAS_WIDTH,
        face->scale,
        face->scale,
        shift,
        0.0f,
        id);
}

// Makes small letters a whole number of pixels tall, so their tops are sharp.
static float sharp_scale(int size)
{
    float scale = stbtt_ScaleForMappingEmToPixels(&font, (float)size);
    int left;
    int bottom;
    int right;
    int top;

    stbtt_GetCodepointBox(&font, 'x', &left, &bottom, &right, &top);
    return roundf((float)top * scale) / (float)top;
}

static void make_face(Face* face, int size)
{
    int ascent;
    int descent;
    int line_gap;
    float spare;
    int index;

    face->scale = sharp_scale(size);
    stbtt_GetFontVMetrics(&font, &ascent, &descent, &line_gap);

    // The font asks for more room between lines than we can spare.
    face->metrics.line_height = (int)roundf((float)size * LINE_HEIGHT);
    spare = (float)face->metrics.line_height - (float)(ascent - descent) * face->scale;
    face->metrics.ascent = (int)roundf((float)ascent * face->scale + spare / 2.0f);

    for (index = 0; index < LETTER_COUNT; index++) {
        int advance;
        int bearing;

        stbtt_GetCodepointHMetrics(&font, codepoint((unsigned char)(index + FIRST_LETTER)), &advance, &bearing);
        face->advances[index] = (float)advance * face->scale;

        draw_glyph(face, index, false);
        draw_glyph(face, index, true);
    }
}

static void make_disc(int radius)
{
    SDL_Rect rect = take_room(radius * 2, radius * 2);
    int x;
    int y;

    for (y = 0; y < rect.h; y++) {
        for (x = 0; x < rect.w; x++) {
            float dx = (float)x + 0.5f - (float)radius;
            float dy = (float)y + 0.5f - (float)radius;
            float inside = (float)radius + 0.5f - sqrtf(dx * dx + dy * dy);

            *pixel(rect.x + x, rect.y + y) = (Uint8)(SDL_clamp(inside, 0.0f, 1.0f) * 255.0f);
        }
    }

    discs[radius] = rect;
}

static void make_solid(void)
{
    int y;

    solid = take_room(SOLID_SIZE, SOLID_SIZE);
    for (y = 0; y < SOLID_SIZE; y++) {
        memset(pixel(solid.x, solid.y + y), 255, SOLID_SIZE);
    }
}

// Reads the font and draws everything once, the first time it's needed.
static void load(void)
{
    int index;
    int other;

    if (coverage != NULL) {
        return;
    }

    coverage = SDL_calloc(ATLAS_WIDTH, ATLAS_MAX_HEIGHT);
    row_x = 1;
    row_y = 1;
    row_height = 0;

    stbtt_InitFont(&font, flip_font_data, 0);

    for (index = 0; index < LETTER_COUNT; index++) {
        for (other = 0; other < LETTER_COUNT; other++) {
            kerns[index][other] = KERN_UNKNOWN;
        }
    }

    make_solid();
    for (index = FLIP_FONT_MIN_RADIUS; index <= FLIP_FONT_MAX_RADIUS; index++) {
        make_disc(index);
    }
    for (index = 0; index < SIZE_COUNT; index++) {
        make_face(&(faces[index]), sizes[index]);
    }
}

static Face* find_face(int size)
{
    int index = 0;

    load();
    while (index < SIZE_COUNT - 1 && sizes[index] < size) {
        index++;
    }

    return &(faces[index]);
}

FlipFontMetrics flip_font_metrics(int size)
{
    return find_face(size)->metrics;
}

static int kern(unsigned char letter, unsigned char next)
{
    int16_t* value = &(kerns[letter_index(letter)][letter_index(next)]);

    if (*value == KERN_UNKNOWN) {
        *value = (int16_t)stbtt_GetCodepointKernAdvance(&font, codepoint(letter), codepoint(next));
    }

    return *value;
}

float flip_font_advance(int size, unsigned char letter, unsigned char next)
{
    Face* face = find_face(size);
    float advance = face->advances[letter_index(letter)];

    if (next >= FIRST_LETTER) {
        advance += (float)kern(letter, next) * face->scale;
    }

    return advance;
}

const FlipGlyph* flip_font_glyph(int size, unsigned char letter, bool half)
{
    return &(find_face(size)->glyphs[letter_index(letter)][half]);
}

SDL_Rect flip_font_disc(int radius)
{
    load();
    return discs[SDL_clamp(radius, FLIP_FONT_MIN_RADIUS, FLIP_FONT_MAX_RADIUS)];
}

SDL_FPoint flip_font_solid(void)
{
    load();
    return (SDL_FPoint) { (float)solid.x + SOLID_SIZE / 2.0f, (float)solid.y + SOLID_SIZE / 2.0f };
}

SDL_Point flip_font_texture_size(void)
{
    load();
    return (SDL_Point) { ATLAS_WIDTH, row_y + row_height + 1 };
}

SDL_Texture* flip_font_texture(SDL_Renderer* renderer)
{
    SDL_Point size = flip_font_texture_size();
    Uint32* pixels;
    int index;

    if (texture != NULL) {
        return texture;
    }

    pixels = SDL_malloc((size_t)(size.x * size.y) * sizeof(*pixels));
    for (index = 0; index < size.x * size.y; index++) {
        pixels[index] = ((Uint32)coverage[index] << 24) | 0xFFFFFF;
    }

    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, size.x, size.y);
    if (texture != NULL) {
        SDL_UpdateTexture(texture, NULL, pixels, size.x * (int)sizeof(*pixels));
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    }

    SDL_free(pixels);
    return texture;
}

void flip_font_forget_texture(void)
{
    SDL_DestroyTexture(texture);
    texture = NULL;
}
