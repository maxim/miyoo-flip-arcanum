#include "flip/route.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "flip/things.h"
#include "game/critter.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/sector.h"
#include "game/tile.h"
#include "game/townmap.h"
#include "game/trap.h"

// The search is A*: it always goes on from the tile that promises the shortest
// way in all. To find the end of the town, which can be anywhere, it spreads out
// evenly instead.

// The square of tiles it looks at, with the start in its middle. The largest
// town is smaller.
#define SIDE 1024
#define TILES (SIDE * SIDE)
#define SECTOR 64
#define SECTORS_ACROSS (SIDE / SECTOR)

// A step across the corner of a tile is longer.
#define STRAIGHT 10
#define SLANTED 14

// After this many tiles that are no nearer, the place can't be reached: it's
// inside a wall, or behind a locked door.
#define PATIENCE 12000

// A click on a house or a tree means the street beside it.
#define NEAR_ENOUGH 4
#define SHORT_PATIENCE 1500

// When a place can't be reached, the hero stops this many tiles sooner rather than in
// the shallows, where the map can't be opened to go on.
#define OUT_OF_WATER 24

// How many tiles between two looks at the clock.
#define BATCH 64

// Since the last look at the clock something new was looked at, and land may have been
// loaded for it. That takes as long as hundreds of tiles.
static bool looked_at_land;

#define NO_DIRECTION 8

typedef struct Open {
    uint32_t promise; // the length of the way so far and of the rest at least
    uint32_t tile;
} Open;

static struct {
    // By tile: how long the way there is, which step led there, and what's known
    // about it.
    uint32_t* lengths;
    uint8_t* directions;
    uint8_t* known;

    // A heap, the best one first.
    Open* open;
    int open_count;
    int open_size;

    int64_t origin_x;
    int64_t origin_y;
    uint32_t start;
    int64_t goal; // or 0 for the end of the town

    uint32_t nearest;
    uint32_t nearest_left;

    // The same where the map of the land can be opened. By the water it can't.
    uint32_t nearest_open;
    uint32_t nearest_open_left;
    int without_progress;
    bool searching;

    // For the end of the town: whether a sector outside is a good one, and what's
    // known about each sector.
    bool (*leads_on)(int64_t sector);
    uint8_t sectors[SECTORS_ACROSS][SECTORS_ACROSS];
} search;

static int64_t* route;
static int route_length;
static bool arrives;

// ----- Tiles -----

static int64_t loc_of(uint32_t tile)
{
    return LOCATION_MAKE(search.origin_x + tile % SIDE, search.origin_y + tile / SIDE);
}

static bool tile_of(int64_t loc, uint32_t* tile)
{
    int64_t x = LOCATION_GET_X(loc) - search.origin_x;
    int64_t y = LOCATION_GET_Y(loc) - search.origin_y;

    if (x < 0 || x >= SIDE || y < 0 || y >= SIDE) {
        return false;
    }

    *tile = (uint32_t)(y * SIDE + x);
    return true;
}

// The engine's odd directions go along the sides of a tile.
static uint32_t step_length(int direction)
{
    return direction % 2 != 0 ? STRAIGHT : SLANTED;
}

// The shortest way there could be, with nothing in between.
static uint32_t least_left(uint32_t tile)
{
    int64_t loc = loc_of(tile);
    int64_t dx;
    int64_t dy;

    if (search.goal == 0) {
        return 0;
    }

    dx = SDL_abs((int)(LOCATION_GET_X(loc) - LOCATION_GET_X(search.goal)));
    dy = SDL_abs((int)(LOCATION_GET_Y(loc) - LOCATION_GET_Y(search.goal)));

    return (uint32_t)(STRAIGHT * (dx + dy) - (2 * STRAIGHT - SLANTED) * SDL_min(dx, dy));
}

// ----- What's known -----

// Of a tile or a sector: that it has been looked at.
#define KNOWN 0x80

// Of a tile: a bit for each side that can be crossed.
#define KNOWN_SIDE(direction) (1 << ((direction) / 2))

// Of a sector: that it's outside of the town, that one can stand there when
// travelling, and that it's a good one to start from.
#define KNOWN_OUTSIDE 0x01
#define KNOWN_OPEN 0x02
#define KNOWN_LEADS_ON 0x04

// Of a sector, on the way to a place: that the map can't be opened there.
#define KNOWN_BLOCKED 0x08

// It's found out for a patch of tiles at once. The engine keeps only a few
// sectors in memory, and the search is in all parts of a town at the same time,
// so asking tile by tile would load them again and again. A sector is a whole
// number of patches.
#define PATCH 16

// People move out of the way until the hero gets there. Doors open, unless
// they're locked.
static bool is_side_open(int64_t from, int direction)
{
    unsigned int flags = OBJ_TRAVERSAL_WINDOW_BLOCKS | OBJ_TRAVERSAL_IGNORE_CRITTERS;
    int64_t hero = flip_hero();
    int64_t to;

    if (!critter_can_open_portals(hero)) {
        flags |= OBJ_TRAVERSAL_PORTAL_BLOCKS;
    }

    return location_in_dir(from, direction, &to)
        && !tile_is_blocking(to, false)
        && !object_traversal_is_blocked(hero, from, direction, flags, NULL)
        && !trap_known_at(hero, to);
}

static uint8_t sides_of(int64_t loc)
{
    uint8_t sides = 0;
    int direction;

    if (tile_is_blocking(loc, false)) {
        return 0;
    }

    for (direction = 1; direction < 8; direction += 2) {
        if (is_side_open(loc, direction)) {
            sides |= KNOWN_SIDE(direction);
        }
    }

    return sides;
}

// What's known about the open country right beside this sector. Whoever can walk
// from one to the other gets to the same places from both.
static uint8_t known_beside(uint32_t x, uint32_t y)
{
    uint8_t beside[4] = {
        x > 0 ? search.sectors[y][x - 1] : 0,
        x + 1 < SECTORS_ACROSS ? search.sectors[y][x + 1] : 0,
        y > 0 ? search.sectors[y - 1][x] : 0,
        y + 1 < SECTORS_ACROSS ? search.sectors[y + 1][x] : 0,
    };
    int index;

    for (index = 0; index < 4; index++) {
        if ((beside[index] & KNOWN_OPEN) != 0) {
            return beside[index];
        }
    }

    return 0;
}

static uint8_t look_at_sector(uint32_t x, uint32_t y, int64_t sector)
{
    uint8_t beside;

    if (townmap_get(sector) != TOWNMAP_NONE) {
        return KNOWN;
    }
    if (sector_is_blocked(sector)) {
        return KNOWN | KNOWN_OUTSIDE;
    }

    beside = known_beside(x, y);
    if (beside != 0) {
        return beside;
    }

    // This one takes a while.
    if (search.leads_on == NULL || search.leads_on(sector)) {
        return KNOWN | KNOWN_OUTSIDE | KNOWN_OPEN | KNOWN_LEADS_ON;
    }

    return KNOWN | KNOWN_OUTSIDE | KNOWN_OPEN;
}

static uint8_t sector_of(uint32_t tile)
{
    uint32_t x = tile % SIDE / SECTOR;
    uint32_t y = tile / SIDE / SECTOR;

    if (search.sectors[y][x] == 0) {
        looked_at_land = true;
        search.sectors[y][x] = look_at_sector(x, y, sector_id_from_loc(loc_of(tile)));
    }

    return search.sectors[y][x];
}

static bool is_map_blocked(uint32_t tile)
{
    uint8_t* sector = &(search.sectors[tile / SIDE / SECTOR][tile % SIDE / SECTOR]);

    if (*sector == 0) {
        *sector = KNOWN | (sector_is_blocked(sector_id_from_loc(loc_of(tile))) ? KNOWN_BLOCKED : 0);
    }

    return (*sector & KNOWN_BLOCKED) != 0;
}

static void look_at_patch(uint32_t tile)
{
    uint32_t left = tile % SIDE / PATCH * PATCH;
    uint32_t top = tile / SIDE / PATCH * PATCH;
    uint32_t x;
    uint32_t y;

    looked_at_land = true;
    for (y = top; y < top + PATCH; y++) {
        for (x = left; x < left + PATCH; x++) {
            uint32_t index = y * SIDE + x;

            search.known[index] = KNOWN | sides_of(loc_of(index));
        }
    }
}

static bool can_cross(uint32_t tile, int direction)
{
    if (search.known[tile] == 0) {
        look_at_patch(tile);
    }

    return (search.known[tile] & KNOWN_SIDE(direction)) != 0;
}

static bool is_goal(uint32_t tile)
{
    return search.goal != 0
        ? loc_of(tile) == search.goal
        : (sector_of(tile) & KNOWN_LEADS_ON) != 0;
}

// Whoever stands outside already, at the wrong end of the town, first has to get back
// to it.
static bool is_way_back(uint32_t tile)
{
    int across = (int)(tile % SIDE / SECTOR) - (int)(search.start % SIDE / SECTOR);
    int down = (int)(tile / SIDE / SECTOR) - (int)(search.start / SIDE / SECTOR);

    return (sector_of(search.start) & KNOWN_OUTSIDE) != 0
        && SDL_abs(across) <= 1
        && SDL_abs(down) <= 1;
}

// Outside of the town it doesn't look any further, or it would go through all of
// the wilderness.
static bool is_outside(uint32_t tile)
{
    return search.goal == 0 && (sector_of(tile) & KNOWN_OUTSIDE) != 0 && !is_way_back(tile);
}

static bool next_tile(uint32_t tile, int direction, uint32_t* next)
{
    int64_t loc;

    return location_in_dir(loc_of(tile), direction, &loc) && tile_of(loc, next);
}

// Across a corner, the engine wants both ways around it to be free.
static bool can_step(uint32_t tile, int direction)
{
    int left = (direction + 7) % 8;
    int right = (direction + 1) % 8;
    uint32_t left_tile;
    uint32_t right_tile;

    if (direction % 2 != 0) {
        return can_cross(tile, direction);
    }

    return next_tile(tile, left, &left_tile)
        && next_tile(tile, right, &right_tile)
        && can_cross(tile, left)
        && can_cross(tile, right)
        && can_cross(left_tile, right)
        && can_cross(right_tile, left);
}

// ----- The heap -----

static bool make_room(void)
{
    int size = search.open_size > 0 ? search.open_size * 2 : 4096;
    Open* open;

    if (search.open_count < search.open_size) {
        return true;
    }

    open = (Open*)SDL_realloc(search.open, (size_t)size * sizeof(*open));
    if (open == NULL) {
        return false;
    }

    search.open = open;
    search.open_size = size;
    return true;
}

static void push(uint32_t tile, uint32_t promise)
{
    int place;

    if (!make_room()) {
        return;
    }

    for (place = search.open_count++; place > 0; place = (place - 1) / 2) {
        Open* above = &(search.open[(place - 1) / 2]);

        if (above->promise <= promise) {
            break;
        }
        search.open[place] = *above;
    }
    search.open[place] = (Open) { promise, tile };
}

static Open pop(void)
{
    Open best = search.open[0];
    Open last = search.open[--search.open_count];
    int place = 0;

    while (true) {
        int below = 2 * place + 1;

        if (below + 1 < search.open_count && search.open[below + 1].promise < search.open[below].promise) {
            below++;
        }
        if (below >= search.open_count || search.open[below].promise >= last.promise) {
            break;
        }
        search.open[place] = search.open[below];
        place = below;
    }
    search.open[place] = last;

    return best;
}

// ----- Searching -----

static void free_search(void)
{
    SDL_free(search.lengths);
    SDL_free(search.directions);
    SDL_free(search.known);
    SDL_free(search.open);
    SDL_zero(search);
}

void flip_route_forget(void)
{
    free_search();
    SDL_free(route);
    route = NULL;
    route_length = 0;
    arrives = false;
}

static void begin(int64_t from, int64_t goal)
{
    flip_route_forget();

    search.lengths = (uint32_t*)SDL_malloc(TILES * sizeof(*search.lengths));
    search.directions = (uint8_t*)SDL_malloc(TILES);
    search.known = (uint8_t*)SDL_calloc(TILES, 1);
    if (search.lengths == NULL || search.directions == NULL || search.known == NULL) {
        free_search();
        return;
    }

    // As long as can be, so any way there is shorter.
    memset(search.lengths, 0xFF, TILES * sizeof(*search.lengths));

    // Rounded, so that the patches fit the sectors.
    search.origin_x = LOCATION_GET_X(from) / SECTOR * SECTOR - SIDE / 2;
    search.origin_y = LOCATION_GET_Y(from) / SECTOR * SECTOR - SIDE / 2;
    search.goal = goal;
    search.searching = tile_of(from, &(search.start));

    search.lengths[search.start] = 0;
    search.directions[search.start] = NO_DIRECTION;
    search.nearest = search.start;
    search.nearest_left = least_left(search.start);
    search.nearest_open = search.start;
    search.nearest_open_left = search.nearest_left;
    push(search.start, search.nearest_left);
}

void flip_route_begin(int64_t from, int64_t to)
{
    begin(from, to);
}

void flip_route_begin_out_of_town(int64_t from, bool (*leads_on)(int64_t sector))
{
    begin(from, 0);
    search.leads_on = leads_on;
}

static void look_around(uint32_t tile)
{
    int direction;

    for (direction = 0; direction < 8; direction++) {
        uint32_t length = search.lengths[tile] + step_length(direction);
        uint32_t next;

        if (!next_tile(tile, direction, &next) || search.lengths[next] <= length || !can_step(tile, direction)) {
            continue;
        }

        search.lengths[next] = length;
        search.directions[next] = (uint8_t)direction;
        push(next, length + least_left(next));
    }
}

// The tile from which this one was reached.
static uint32_t tile_before(uint32_t tile)
{
    int64_t loc;

    location_in_dir(loc_of(tile), (search.directions[tile] + 4) % 8, &loc);
    tile_of(loc, &tile);

    return tile;
}

static void write_route(uint32_t end)
{
    uint32_t tile;
    int count = 0;
    int index;

    for (tile = end; tile != search.start; tile = tile_before(tile)) {
        count++;
    }

    route = count > 0 ? (int64_t*)SDL_malloc((size_t)count * sizeof(*route)) : NULL;
    if (route == NULL) {
        return;
    }

    route_length = count;
    tile = end;
    for (index = count - 1; index >= 0; index--) {
        route[index] = loc_of(tile);
        tile = tile_before(tile);
    }
}

static void finish(uint32_t end, bool is_there)
{
    arrives = is_there;
    write_route(end);
    free_search();
}

static bool goal_is_a_place(void)
{
    return search.goal != 0;
}

static bool has_given_up(void)
{
    if (!goal_is_a_place()) {
        return false;
    }

    return search.without_progress > PATIENCE
        || (search.nearest_left <= NEAR_ENOUGH * STRAIGHT && search.without_progress > SHORT_PATIENCE);
}

static void take_next(void)
{
    Open best = pop();
    uint32_t left = least_left(best.tile);

    // Since it was added, a shorter way there has been found and gone.
    if (best.promise > search.lengths[best.tile] + left) {
        return;
    }

    if (is_goal(best.tile)) {
        finish(best.tile, true);
        return;
    }

    search.without_progress++;
    if (left < search.nearest_left) {
        search.nearest = best.tile;
        search.nearest_left = left;
        search.without_progress = 0;
    }
    if (goal_is_a_place() && left < search.nearest_open_left && !is_map_blocked(best.tile)) {
        search.nearest_open = best.tile;
        search.nearest_open_left = left;
    }

    if (!is_outside(best.tile)) {
        look_around(best.tile);
    }
}

// Nothing leads there.
static void settle_for_less(void)
{
    bool is_open_near = search.nearest_open_left <= search.nearest_left + OUT_OF_WATER * STRAIGHT;

    if (goal_is_a_place()) {
        finish(is_open_near ? search.nearest_open : search.nearest, false);
    } else {
        finish(search.start, false);
    }
}

bool flip_route_search(int milliseconds)
{
    Uint64 end = SDL_GetTicks() + (Uint64)milliseconds;
    int count = 0;

    while (search.searching) {
        if (search.open_count == 0 || has_given_up()) {
            settle_for_less();
            break;
        }

        looked_at_land = false;
        take_next();
        if ((looked_at_land || ++count % BATCH == 0) && SDL_GetTicks() >= end) {
            return false;
        }
    }

    return true;
}

// ----- What was found -----

int flip_route_length(void)
{
    return route_length;
}

int64_t flip_route_tile(int index)
{
    return route[index];
}

bool flip_route_arrives(void)
{
    return arrives;
}
