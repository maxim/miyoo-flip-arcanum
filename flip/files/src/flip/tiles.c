#include "flip/tiles.h"

#include <math.h>

#include "flip/paint.h"
#include "flip/things.h"
#include "flip/view.h"

#define HALF_WIDTH 40.0f
#define HALF_HEIGHT 20.0f

#define LINE_WIDTH 2.0f
#define RING_PARTS 28

static SDL_FPoint corner(SDL_FPoint middle, float dx, float dy)
{
    return flip_view_to_screen(middle.x + dx, middle.y + dy);
}

static bool is_far_off(SDL_FPoint middle)
{
    return middle.x < flip_view.x - HALF_WIDTH
        || middle.y < flip_view.y - HALF_HEIGHT
        || middle.x > flip_view.x + flip_view.w + HALF_WIDTH
        || middle.y > flip_view.y + flip_view.h + HALF_HEIGHT;
}

void flip_tile_fill(int64_t loc, SDL_Color color)
{
    SDL_FPoint middle = flip_tile_middle(loc);
    SDL_FPoint corners[4];

    if (is_far_off(middle)) {
        return;
    }

    corners[0] = corner(middle, 0.0f, -HALF_HEIGHT);
    corners[1] = corner(middle, HALF_WIDTH, 0.0f);
    corners[2] = corner(middle, -HALF_WIDTH, 0.0f);
    corners[3] = corner(middle, 0.0f, HALF_HEIGHT);
    flip_fill_shape(corners, color);
}

void flip_tile_edge(int64_t loc, int direction, SDL_Color color)
{
    SDL_FPoint middle = flip_tile_middle(loc);
    SDL_FPoint top;
    SDL_FPoint right;
    SDL_FPoint bottom;
    SDL_FPoint left;

    if (is_far_off(middle)) {
        return;
    }

    top = corner(middle, 0.0f, -HALF_HEIGHT);
    right = corner(middle, HALF_WIDTH, 0.0f);
    bottom = corner(middle, 0.0f, HALF_HEIGHT);
    left = corner(middle, -HALF_WIDTH, 0.0f);

    switch (direction) {
    case 1:
        flip_line(top, right, LINE_WIDTH, color);
        break;
    case 3:
        flip_line(right, bottom, LINE_WIDTH, color);
        break;
    case 5:
        flip_line(bottom, left, LINE_WIDTH, color);
        break;
    case 7:
        flip_line(left, top, LINE_WIDTH, color);
        break;
    default:
        break;
    }
}

void flip_tile_range(int64_t loc, int tiles, SDL_Color color)
{
    // Distances are the same in all eight directions, so it's one big tile.
    float size = (float)(2 * tiles + 1);
    SDL_FPoint middle = flip_tile_middle(loc);
    SDL_FPoint top = corner(middle, 0.0f, -HALF_HEIGHT * size);
    SDL_FPoint right = corner(middle, HALF_WIDTH * size, 0.0f);
    SDL_FPoint bottom = corner(middle, 0.0f, HALF_HEIGHT * size);
    SDL_FPoint left = corner(middle, -HALF_WIDTH * size, 0.0f);

    flip_line(top, right, LINE_WIDTH, color);
    flip_line(right, bottom, LINE_WIDTH, color);
    flip_line(bottom, left, LINE_WIDTH, color);
    flip_line(left, top, LINE_WIDTH, color);
}

void flip_tile_ring(SDL_FPoint middle, float width, SDL_Color color)
{
    SDL_FPoint last = corner(middle, width / 2.0f, 0.0f);
    int part;

    for (part = 1; part <= RING_PARTS; part++) {
        float angle = (float)part * 2.0f * SDL_PI_F / RING_PARTS;
        SDL_FPoint next = corner(middle, cosf(angle) * width / 2.0f, sinf(angle) * width / 4.0f);

        flip_line(last, next, LINE_WIDTH, color);
        last = next;
    }
}
