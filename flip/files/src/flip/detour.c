#include "flip/detour.h"

#include <SDL3/SDL.h>

#include "game/location.h"

// The search looks at the tiles around the hero, cheapest first, until one is
// good enough. These are the limits, in tiles: to the side and back.
#define ASIDE 4
#define BACK 2
#define REACH 6
#define WIDTH (2 * REACH + 1)
#define TILES (WIDTH * WIDTH)
#define MIDDLE (REACH * WIDTH + REACH)

// In tenths of a tile.
#define COST_STRAIGHT 10
#define COST_SLANTED 14
#define COST_BACK 6
#define COST_OTHER_SIDE 1
#define COST_FRIEND 15
#define MOST 85

typedef struct Tile {
    int cost; // 0 for one that wasn't reached
    int steps;
    int came; // in this direction
    bool done;
} Tile;

typedef struct Search {
    int64_t from;
    int wanted;
    int side;
    FlipWayFunc way;
    Tile tiles[TILES];
} Search;

// One step in each of the engine's directions, along x and y.
static const int step_x[8] = { -1, -1, -1, 0, 1, 1, 1, 0 };
static const int step_y[8] = { -1, 0, 1, 1, 1, 0, -1, -1 };

static int column_of(int tile)
{
    return tile % WIDTH - REACH;
}

static int row_of(int tile)
{
    return tile / WIDTH - REACH;
}

static int64_t place_of(const Search* search, int tile)
{
    return LOCATION_MAKE(LOCATION_GET_X(search->from) + column_of(tile), LOCATION_GET_Y(search->from) + row_of(tile));
}

// How far it lies ahead, in half tiles.
static int ahead(const Search* search, int tile)
{
    int along = column_of(tile) * step_x[search->wanted] + row_of(tile) * step_y[search->wanted];

    return search->wanted % 2 == 0 ? along : 2 * along;
}

// And to the side, also in half tiles.
static int aside(const Search* search, int tile)
{
    int across = column_of(tile) * step_y[search->wanted] - row_of(tile) * step_x[search->wanted];

    return SDL_abs(search->wanted % 2 == 0 ? across : 2 * across);
}

// Two free tiles straight on, so it isn't just a dent in the same thing.
static bool goes_on(const Search* search, int tile)
{
    int64_t place = place_of(search, tile);
    int64_t next;

    return search->way(place, search->wanted) == FLIP_WAY_FREE
        && location_in_dir(place, search->wanted, &next)
        && search->way(next, search->wanted) == FLIP_WAY_FREE;
}

static int cost_of_step(const Search* search, int towards, FlipWay way)
{
    int turn = (towards - search->wanted + 12) % 8 - 4;
    int cost = towards % 2 == 0 ? COST_SLANTED : COST_STRAIGHT;

    if (SDL_abs(turn) >= 3) {
        cost += COST_BACK;
    }
    if (turn * search->side < 0) {
        cost += COST_OTHER_SIDE;
    }
    if (way == FLIP_WAY_FRIEND) {
        cost += COST_FRIEND;
    }

    return cost;
}

static void look_beside(Search* search, int tile, int towards)
{
    int column = column_of(tile) + step_x[towards];
    int row = row_of(tile) + step_y[towards];
    int next = (row + REACH) * WIDTH + column + REACH;
    FlipWay way;
    int cost;

    if (SDL_abs(column) > REACH || SDL_abs(row) > REACH || search->tiles[next].done
        || ahead(search, next) < -2 * BACK || aside(search, next) > 2 * ASIDE
        || search->tiles[tile].steps == FLIP_DETOUR_STEPS) {
        return;
    }

    way = search->way(place_of(search, tile), towards);
    if (way == FLIP_WAY_SHUT) {
        return;
    }

    cost = search->tiles[tile].cost + cost_of_step(search, towards, way);
    if (cost <= MOST && (search->tiles[next].cost == 0 || cost < search->tiles[next].cost)) {
        search->tiles[next].cost = cost;
        search->tiles[next].steps = search->tiles[tile].steps + 1;
        search->tiles[next].came = towards;
    }
}

static int cheapest(const Search* search)
{
    int best = -1;
    int tile;

    for (tile = 0; tile < TILES; tile++) {
        const Tile* one = &(search->tiles[tile]);

        if (one->cost > 0 && !one->done && (best < 0 || one->cost < search->tiles[best].cost)) {
            best = tile;
        }
    }

    return best;
}

static void write_way(const Search* search, int tile, FlipDetour* detour)
{
    int index;

    detour->cost = search->tiles[tile].cost;
    detour->count = search->tiles[tile].steps;
    for (index = detour->count - 1; index >= 0; index--) {
        int came = search->tiles[tile].came;

        detour->steps[index] = came;
        tile -= step_y[came] * WIDTH + step_x[came];
    }
}

bool flip_detour_find(int64_t from, int wanted, int side, FlipWayFunc way, FlipDetour* detour)
{
    Search search = { .from = from, .wanted = wanted, .side = side, .way = way };
    int tile = MIDDLE;
    int direction;

    while (tile >= 0) {
        search.tiles[tile].done = true;
        if (tile != MIDDLE && ahead(&search, tile) > 0 && goes_on(&search, tile)) {
            write_way(&search, tile, detour);
            return true;
        }

        for (direction = 0; direction < 8; direction++) {
            look_beside(&search, tile, direction);
        }
        tile = cheapest(&search);
    }

    return false;
}
