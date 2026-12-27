#include "flip/picture.h"

#include "game/portrait.h"

// Enough for a screen full of icons, and a few megabytes at most.
#define MAX_PICTURES 96

typedef enum PictureKind {
    PICTURE_ART,
    PICTURE_PORTRAIT,
} PictureKind;

typedef struct Picture {
    PictureKind kind;

    // The art's id, or the portrait's number.
    unsigned int id;

    // How many times it was made half as large.
    int halvings;
    SDL_Texture* texture;
    Uint64 last_used;
} Picture;

static Picture pictures[MAX_PICTURES];
static Uint64 uses;

// Lets the engine draw the picture, because it knows all its formats and
// palettes.
static TigVideoBuffer* draw_buffer(tig_art_id_t art_id, tig_color_t background)
{
    TigArtFrameData frame;
    TigVideoBufferCreateInfo create_info = { 0 };
    TigArtBlitInfo blit_info = { 0 };
    TigVideoBuffer* buffer;
    TigRect rect;

    if (tig_art_exists(art_id) != TIG_OK || tig_art_frame_data(art_id, &frame) != TIG_OK) {
        return NULL;
    }

    create_info.flags = TIG_VIDEO_BUFFER_CREATE_SYSTEM_MEMORY;
    create_info.width = frame.width;
    create_info.height = frame.height;
    create_info.background_color = background;
    if (tig_video_buffer_create(&create_info, &buffer) != TIG_OK) {
        return NULL;
    }

    rect = (TigRect) { 0, 0, frame.width, frame.height };
    tig_video_buffer_fill(buffer, &rect, background);

    blit_info.art_id = art_id;
    blit_info.src_rect = &rect;
    blit_info.dst_video_buffer = buffer;
    blit_info.dst_rect = &rect;
    tig_art_blit(&blit_info);

    return buffer;
}

static Uint32 pixel_at(const TigVideoBufferData* data, int x, int y)
{
    const Uint8* row = (const Uint8*)data->pixels + y * data->pitch;

    return ((const Uint32*)row)[x] & 0xFFFFFF;
}

// The engine leaves out the see-through parts, so what differs between a black
// and a white background is see-through.
static SDL_Surface* cut_out(TigVideoBuffer* on_black, TigVideoBuffer* on_white)
{
    TigVideoBufferData black;
    TigVideoBufferData white;
    SDL_Surface* surface;
    int x;
    int y;

    tig_video_buffer_data(on_black, &black);
    tig_video_buffer_data(on_white, &white);

    surface = SDL_CreateSurface(black.width, black.height, SDL_PIXELFORMAT_ARGB8888);
    if (surface == NULL) {
        return NULL;
    }

    for (y = 0; y < black.height; y++) {
        Uint32* row = (Uint32*)((Uint8*)surface->pixels + y * surface->pitch);

        for (x = 0; x < black.width; x++) {
            Uint32 color = pixel_at(&black, x, y);
            bool solid = color == pixel_at(&white, x, y);

            row[x] = solid ? 0xFF000000 | color : 0;
        }
    }

    return surface;
}

// The average of four pixels. See-through ones have no color to add.
static Uint32 average(const Uint32* upper, const Uint32* lower)
{
    const Uint32 pixels[4] = { upper[0], upper[1], lower[0], lower[1] };
    Uint32 alpha = 0;
    Uint32 red = 0;
    Uint32 green = 0;
    Uint32 blue = 0;
    int index;

    for (index = 0; index < 4; index++) {
        Uint32 weight = pixels[index] >> 24;

        alpha += weight;
        red += weight * ((pixels[index] >> 16) & 0xFF);
        green += weight * ((pixels[index] >> 8) & 0xFF);
        blue += weight * (pixels[index] & 0xFF);
    }

    if (alpha == 0) {
        return 0;
    }

    return (alpha / 4) << 24 | (red / alpha) << 16 | (green / alpha) << 8 | (blue / alpha);
}

// The graphics card only looks at every few pixels when it makes something much
// smaller, so thin things like a rifle would fall apart.
static SDL_Surface* halve(SDL_Surface* surface)
{
    SDL_Surface* half = SDL_CreateSurface(surface->w / 2, surface->h / 2, SDL_PIXELFORMAT_ARGB8888);
    int x;
    int y;

    if (half == NULL) {
        return surface;
    }

    for (y = 0; y < half->h; y++) {
        const Uint32* upper = (const Uint32*)((const Uint8*)surface->pixels + 2 * y * surface->pitch);
        const Uint32* lower = (const Uint32*)((const Uint8*)upper + surface->pitch);
        Uint32* row = (Uint32*)((Uint8*)half->pixels + y * half->pitch);

        for (x = 0; x < half->w; x++) {
            row[x] = average(upper + 2 * x, lower + 2 * x);
        }
    }

    SDL_DestroySurface(surface);
    return half;
}

static SDL_Texture* make_art_texture(SDL_Renderer* renderer, tig_art_id_t art_id, int halvings)
{
    TigVideoBuffer* on_black = draw_buffer(art_id, tig_color_make(0, 0, 0));
    TigVideoBuffer* on_white = draw_buffer(art_id, tig_color_make(255, 255, 255));
    SDL_Surface* surface = NULL;
    SDL_Texture* texture = NULL;

    if (on_black != NULL && on_white != NULL) {
        tig_video_buffer_lock(on_black);
        tig_video_buffer_lock(on_white);
        surface = cut_out(on_black, on_white);
        tig_video_buffer_unlock(on_white);
        tig_video_buffer_unlock(on_black);
    }

    for (; surface != NULL && halvings > 0; halvings--) {
        surface = halve(surface);
    }

    if (surface != NULL) {
        texture = SDL_CreateTextureFromSurface(renderer, surface);
        SDL_DestroySurface(surface);
    }

    if (on_white != NULL) {
        tig_video_buffer_destroy(on_white);
    }
    if (on_black != NULL) {
        tig_video_buffer_destroy(on_black);
    }

    return texture;
}

static TigVideoBuffer* portrait_buffer(int portrait)
{
    TigVideoBuffer* buffer = NULL;
    char path[TIG_MAX_PATH];

    portrait_path(portrait, path, sizeof(path), 128);
    if (path[0] != '\0') {
        buffer = portrait_buffer_get(path);
    }

    if (buffer == NULL) {
        portrait_path(portrait, path, sizeof(path), 64);
        if (path[0] != '\0') {
            buffer = portrait_buffer_get(path);
        }
    }

    return buffer;
}

static SDL_Texture* make_portrait_texture(SDL_Renderer* renderer, int portrait)
{
    // The engine keeps this one.
    TigVideoBuffer* buffer = portrait_buffer(portrait);
    TigVideoBufferData data;
    SDL_Surface* surface;
    SDL_Texture* texture = NULL;

    if (buffer == NULL || tig_video_buffer_lock(buffer) != TIG_OK) {
        return NULL;
    }

    if (tig_video_buffer_data(buffer, &data) == TIG_OK) {
        surface = SDL_CreateSurfaceFrom(data.width, data.height, SDL_PIXELFORMAT_XRGB8888, data.pixels, data.pitch);
        if (surface != NULL) {
            texture = SDL_CreateTextureFromSurface(renderer, surface);
            SDL_DestroySurface(surface);
        }
    }

    tig_video_buffer_unlock(buffer);
    return texture;
}

static SDL_Texture* find_or_make(SDL_Renderer* renderer, PictureKind kind, unsigned int id, int halvings)
{
    Picture* oldest = &(pictures[0]);
    int index;

    uses++;

    for (index = 0; index < MAX_PICTURES; index++) {
        Picture* picture = &(pictures[index]);

        if (picture->last_used != 0 && picture->kind == kind && picture->id == id && picture->halvings == halvings) {
            picture->last_used = uses;
            return picture->texture;
        }

        if (picture->last_used < oldest->last_used) {
            oldest = picture;
        }
    }

    // One that doesn't exist is kept too, so we don't look for it every time.
    SDL_DestroyTexture(oldest->texture);
    oldest->kind = kind;
    oldest->id = id;
    oldest->halvings = halvings;
    oldest->texture = kind == PICTURE_ART
        ? make_art_texture(renderer, (tig_art_id_t)id, halvings)
        : make_portrait_texture(renderer, (int)id);
    oldest->last_used = uses;
    return oldest->texture;
}

// How often it can be halved and still be at least as large as it's drawn.
static int halvings_for(tig_art_id_t art_id, int width, int height)
{
    TigArtFrameData frame;
    int halvings = 0;

    if (tig_art_frame_data(art_id, &frame) != TIG_OK) {
        return 0;
    }

    while ((frame.width >> halvings) >= 2 * width || (frame.height >> halvings) >= 2 * height) {
        // Nothing would be left of something thin.
        if (SDL_min(frame.width, frame.height) >> halvings < 4) {
            break;
        }
        halvings++;
    }

    return halvings;
}

SDL_Texture* flip_picture_texture(SDL_Renderer* renderer, tig_art_id_t art_id, int width, int height)
{
    return find_or_make(renderer, PICTURE_ART, (unsigned int)art_id, halvings_for(art_id, width, height));
}

SDL_Texture* flip_picture_portrait(SDL_Renderer* renderer, int portrait)
{
    return find_or_make(renderer, PICTURE_PORTRAIT, (unsigned int)portrait, 0);
}

void flip_picture_forget_textures(void)
{
    int index;

    for (index = 0; index < MAX_PICTURES; index++) {
        SDL_DestroyTexture(pictures[index].texture);
        pictures[index] = (Picture) { 0 };
    }
}
