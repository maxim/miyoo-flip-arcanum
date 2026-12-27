#include "flip/enlarge.h"

#include <math.h>

#include <tig/tig.h>

#include "flip/view.h"

// Enough for every zoom: twice what's shown just past 1:1, with one more pixel on each
// side that's only partly in view.
#define SHEET_WIDTH (2 * (FLIP_SCREEN_WIDTH + 2))
#define SHEET_HEIGHT (2 * (FLIP_SCREEN_HEIGHT + 2))

static SDL_Texture* sheet;
static bool has_failed;

static bool make_sheet(SDL_Renderer* renderer)
{
    if (sheet != NULL || has_failed) {
        return sheet != NULL;
    }

    sheet = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, SHEET_WIDTH, SHEET_HEIGHT);
    if (sheet == NULL) {
        tig_debug_printf("Flip: no sharp zoom: %s\n", SDL_GetError());
        has_failed = true;
        return false;
    }

    SDL_SetTextureBlendMode(sheet, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(sheet, SDL_SCALEMODE_LINEAR);
    return true;
}

// The whole pixels that are in view, also in part.
static SDL_FRect whole_pixels(const SDL_FRect* view)
{
    SDL_FRect pixels = { floorf(view->x), floorf(view->y), 0.0f, 0.0f };

    pixels.w = ceilf(view->x + view->w) - pixels.x;
    pixels.h = ceilf(view->y + view->h) - pixels.y;
    return pixels;
}

static void double_picture(SDL_Renderer* renderer, SDL_Texture* picture, const SDL_FRect* pixels)
{
    SDL_FRect place = { 0.0f, 0.0f, pixels->w * 2.0f, pixels->h * 2.0f };

    SDL_SetRenderTarget(renderer, sheet);
    SDL_RenderTexture(renderer, picture, pixels, &place);
    SDL_SetRenderTarget(renderer, NULL);
}

SDL_Texture* flip_enlarge(SDL_Renderer* renderer, SDL_Texture* picture, SDL_FRect* view)
{
    SDL_FRect pixels;

    if (view->w >= FLIP_SCREEN_WIDTH || !make_sheet(renderer)) {
        SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_LINEAR);
        return picture;
    }

    // At exactly twice the size, nothing is left to do for linear.
    SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_NEAREST);
    if (view->w * 2.0f == FLIP_SCREEN_WIDTH) {
        return picture;
    }

    pixels = whole_pixels(view);
    double_picture(renderer, picture, &pixels);

    view->x = (view->x - pixels.x) * 2.0f;
    view->y = (view->y - pixels.y) * 2.0f;
    view->w *= 2.0f;
    view->h *= 2.0f;
    return sheet;
}

void flip_enlarge_forget(void)
{
    SDL_DestroyTexture(sheet);
    sheet = NULL;
    has_failed = false;
}
