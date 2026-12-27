#include "flip/probe_turns.h"

#include <inttypes.h>
#include <string.h>

#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/half.h"
#include "flip/lastsave.h"
#include "flip/probe.h"
#include "flip/probe_walk.h"
#include "flip/probe_world.h"
#include "flip/step.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/gsound.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/object.h"
#include "ui/mainmenu_ui.h"

#define FRAME_MS 16

// A bear trap.
#define TRAP 15100
#define TRAP_KIND 30001

// A wolf.
#define SOMEONE 28319

#define MOST_THINGS 120

// What's in the way, or under foot.
#define HIDDEN_TRAP ' '
#define KNOWN_TRAP '~'
#define PERSON '@'

typedef struct Thing {
    int64_t loc;
    char kind;
    bool is_there; // a trap that has gone off isn't
} Thing;

typedef struct Moment {
    int pushed;
    int64_t from;
    int64_t to;
    int64_t on;
    bool leaves_half;
} Moment;

static int64_t start;

// Those that are still there stay for the next walk, as it takes long to lay a trap.
static Thing things[MOST_THINGS];
static int thing_count;
static Thing wanted[MOST_THINGS];
static int wanted_count;

// ----- Traps and people -----

static bool has(int64_t loc, unsigned int types)
{
    ObjectList found;
    ObjectNode* node;
    bool has_one = false;

    object_list_location(loc, types, &found);
    for (node = found.head; node != NULL; node = node->next) {
        has_one = has_one || node->obj != flip_hero();
    }
    object_list_destroy(&found);

    return has_one;
}

static bool is_there(const Thing* thing)
{
    return has(thing->loc, thing->kind == PERSON ? OBJ_TM_CRITTER : OBJ_TM_TRAP);
}

static void clear(int64_t loc)
{
    ObjectList found;
    ObjectNode* node;

    object_list_location(loc, OBJ_TM_TRAP | OBJ_TM_CRITTER, &found);
    for (node = found.head; node != NULL; node = node->next) {
        if (node->obj != flip_hero()) {
            object_destroy(node->obj);
        }
    }
    object_list_destroy(&found);
}

static bool is_among(const Thing* thing, const Thing* others, int count)
{
    int index;

    for (index = 0; index < count; index++) {
        if (others[index].loc == thing->loc && others[index].kind == thing->kind) {
            return true;
        }
    }

    return false;
}

static bool put(const Thing* thing)
{
    return thing->kind == PERSON
        ? flip_probe_put_someone(SOMEONE, thing->loc)
        : flip_probe_put_trap(TRAP, TRAP_KIND, thing->kind == KNOWN_TRAP, thing->loc);
}

static void change_things(void)
{
    int index;

    for (index = 0; index < thing_count; index++) {
        if (!is_among(&things[index], wanted, wanted_count)) {
            clear(things[index].loc);
        }
    }

    for (index = 0; index < wanted_count; index++) {
        bool stays = is_among(&wanted[index], things, thing_count) && is_there(&wanted[index]);

        wanted[index].is_there = stays || put(&wanted[index]);
    }

    SDL_memcpy(things, wanted, sizeof(things));
    thing_count = wanted_count;
}

static int64_t tile_at(int dx, int dy)
{
    return LOCATION_MAKE(LOCATION_GET_X(start) + dx, LOCATION_GET_Y(start) + dy);
}

// Moves on to the words after them.
static char* put_things(char* text)
{
    char* words = strchr(text, '|');
    char* word;

    wanted_count = 0;
    if (words == NULL) {
        change_things();
        return text;
    }

    *words++ = '\0';
    for (word = strtok(text, " "); word != NULL && wanted_count < MOST_THINGS; word = strtok(NULL, " ")) {
        char kind = *word == KNOWN_TRAP || *word == PERSON ? *word++ : HIDDEN_TRAP;
        int dx;
        int dy;

        if (sscanf(word, "%d,%d", &dx, &dy) == 2) {
            wanted[wanted_count++] = (Thing) { tile_at(dx, dy), kind, false };
        }
    }

    change_things();
    return words;
}

// ----- Watching -----

static void write_tile(FILE* stream, int64_t loc, char after)
{
    fprintf(stream, "%d,%d%c", (int)(LOCATION_GET_X(loc) - LOCATION_GET_X(start)),
        (int)(LOCATION_GET_Y(loc) - LOCATION_GET_Y(start)), after);
}

static Moment moment_now(int64_t hero, int pushed)
{
    Moment now = { .pushed = pushed, .on = flip_place_of(hero) };
    FlipStep step;

    now.from = now.on;
    now.to = now.on;
    if (flip_step_get(hero, &step)) {
        now.from = step.start;
        now.to = step.end;
        now.leaves_half = flip_half_is_leaving();
    }

    return now;
}

static bool is_same(const Moment* one, const Moment* other)
{
    return one->pushed == other->pushed && one->from == other->from && one->to == other->to
        && one->on == other->on && one->leaves_half == other->leaves_half;
}

static void watch_traps(FILE* stream, int64_t hero, int frame)
{
    int index;

    for (index = 0; index < thing_count; index++) {
        if (things[index].is_there && things[index].loc == flip_place_of(hero) && !is_there(&things[index])) {
            fprintf(stream, "%d:!", frame);
            write_tile(stream, things[index].loc, ' ');
            things[index].is_there = false;
        }
    }
}

// Whoever arrives on a tile sets off what's there. One that's still armed under somebody who
// stands means that they never arrived.
static void watch_standing(FILE* stream, int64_t hero, int frame)
{
    static int64_t stood_on; // 0 while they walk
    int64_t here = flip_step_is_on(hero) || flip_is_busy(hero) ? 0 : flip_place_of(hero);

    if (here != 0 && (here != stood_on || frame == 0)) {
        fprintf(stream, "%d:%c", frame, has(here, OBJ_TM_TRAP) ? '?' : '=');
        write_tile(stream, here, ' ');
    }
    stood_on = here;
}

static bool is_crowded(void)
{
    int index;

    for (index = 0; index < thing_count; index++) {
        if (things[index].kind != HIDDEN_TRAP) {
            return true;
        }
    }

    return false;
}

// Where the hero is drawn, in pixels from the middle of the first tile.
static SDL_Point drawn_now(void)
{
    int64_t x = LOCATION_GET_X(start);
    int64_t y = LOCATION_GET_Y(start);
    SDL_FPoint place = flip_glide_place();

    return (SDL_Point) {
        (int)SDL_roundf(place.x - (float)(40 * (y - x))),
        (int)SDL_roundf(place.y - (float)(20 * (x + y) + 20)),
    };
}

// And where the engine has them.
static SDL_Point engines_now(int64_t hero)
{
    int64_t loc = flip_place_of(hero);
    int x = (int)(LOCATION_GET_X(loc) - LOCATION_GET_X(start));
    int y = (int)(LOCATION_GET_Y(loc) - LOCATION_GET_Y(start));

    return (SDL_Point) {
        40 * (y - x) + obj_field_int32_get(hero, OBJ_F_OFFSET_X),
        20 * (x + y) + obj_field_int32_get(hero, OBJ_F_OFFSET_Y),
    };
}

static void watch(FILE* stream, int64_t hero, int frame, int pushed, SDL_Point drawn, SDL_Point engines)
{
    static Moment last;
    Moment now = moment_now(hero, pushed);

    if (frame == 0 || !is_same(&now, &last)) {
        fprintf(stream, "%d:%c:", frame, pushed < 0 ? '-' : '0' + pushed);
        write_tile(stream, now.from, '>');
        write_tile(stream, now.to, ':');
        write_tile(stream, now.on, ':');
        fprintf(stream, "%s:%d,%d:%d,%d ", now.leaves_half ? "h" : "", drawn.x, drawn.y, engines.x, engines.y);
        last = now;
    }
    watch_traps(stream, hero, frame);
    watch_standing(stream, hero, frame);
}

// ----- One walk -----

static void go_to_start(void)
{
    char text[64];
    int frame;

    snprintf(text, sizeof(text), "1 %" PRId64 " %" PRId64, LOCATION_GET_X(start), LOCATION_GET_Y(start));
    flip_probe_travel(text);
    for (frame = 0; frame < 4; frame++) {
        flip_probe_push(-1, false);
    }
    flip_walk_reset();
    flip_step_face(flip_hero(), 4);
    flip_glide_reset();
    flip_probe_push(-1, false); // so that they're drawn there
}

// Whether that was one of these, and not a push.
static bool save_or_load(FILE* stream, const char* word)
{
    bool ok;

    if (strcmp(word, "save") == 0) {
        ok = flip_quick_save_run(FLIP_KEY_QUICK_SAVE);
    } else if (strcmp(word, "load") == 0) {
        ok = mainmenu_ui_quick_load();
        gsound_lock(); // a load forgets that
    } else {
        return false;
    }

    fprintf(stream, "%s%s ", word, ok ? "" : "-failed");
    return true;
}

static void walk(FILE* stream, char* words)
{
    int furthest = 0;
    int frame = 0;
    char* word;

    if (is_crowded()) {
        fputs("crowded ", stream);
    }

    for (word = strtok(words, " \n"); word != NULL; word = strtok(NULL, " \n")) {
        int pushed = *word == '-' ? -1 : *word - '0';
        int left_ms;

        if (save_or_load(stream, word)) {
            continue;
        }

        word = strtok(NULL, " \n");
        for (left_ms = word != NULL ? SDL_atoi(word) : 0; left_ms > 0; left_ms -= FRAME_MS) {
            int64_t hero = flip_hero(); // another one after a load
            SDL_Point drawn = drawn_now();
            SDL_Point engines = engines_now(hero);

            flip_probe_push(pushed, false);
            watch(stream, hero, frame++, pushed, drawn, engines);
            furthest = SDL_max(furthest, (int)location_dist(start, flip_place_of(hero)));
        }
        if (word == NULL) {
            break;
        }
    }

    fprintf(stream, "| furthest=%d stands=", furthest);
    write_tile(stream, flip_place_of(flip_hero()), '\n');
}

bool flip_probe_turns(const char* line, FILE* stream)
{
    char path[200];
    char text[3000];
    int64_t x;
    int64_t y;
    FILE* file;

    if (sscanf(line, "turns %199s %" SCNd64 " %" SCNd64, path, &x, &y) != 3 || (file = fopen(path, "r")) == NULL) {
        return false;
    }

    start = LOCATION_MAKE(x, y);
    // The frames go by faster than the footsteps sound, and whenever there are too many of them,
    // the engine writes all of them down.
    gsound_lock();
    while (fgets(text, sizeof(text), file) != NULL) {
        go_to_start();
        walk(stream, put_things(text));
    }
    fclose(file);

    go_to_start();
    wanted_count = 0;
    change_things();
    gsound_unlock();

    return true;
}
