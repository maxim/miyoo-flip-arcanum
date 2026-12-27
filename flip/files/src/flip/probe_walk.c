#include "flip/probe_walk.h"

#include <inttypes.h>
#include <string.h>

#include "flip/camera.h"
#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/half.h"
#include "flip/lastsave.h"
#include "flip/place.h"
#include "flip/probe.h"
#include "flip/probe_standing.h"
#include "flip/step.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/anim.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/tile.h"
#include "ui/mainmenu_ui.h"

#define FRAME_SECONDS 0.016f
#define FRAME_MS 16
#define PUSH_SECONDS 3.0f

// Bigger things are walls, where the hero may well stop.
#define SMALL 12

// Standing this long in the end counts as being stuck.
#define STUCK_MS 500

// How far the way around may lead, to be a way around at all.
#define SEARCH 6
#define SEARCH_WIDTH (2 * SEARCH + 1)

typedef struct Push {
    int64_t from;
    int towards;
    bool blocked;
    float ahead;
    float back;
    int still_ms;
    int longest_ms;
    int around;
} Push;

// ----- Pushing the stick -----

// The middle of each direction on the stick, as in walk.c.
static FlipStick stick_for(int towards, float push)
{
    static const float degrees[8] = { 0.0f, 49.5f, 90.0f, 130.5f, 180.0f, 229.5f, 270.0f, 310.5f };
    float angle = degrees[towards] * SDL_PI_F / 180.0f;

    return (FlipStick) { SDL_sinf(angle) * push, -SDL_cosf(angle) * push };
}

// As in the game: what's pressed, then the camera, and then the engine. So whatever comes
// next finds the camera a frame behind. Nothing may depend on that, so `play late` has it the
// other way round.
static bool is_camera_late;

static void play_frame(FlipStick stick, bool run)
{
    flip_walk(stick, run, FRAME_SECONDS);
    if (is_camera_late) {
        flip_place_play_frame();
        flip_camera_tick(FRAME_SECONDS);
    } else {
        flip_camera_tick(FRAME_SECONDS);
        flip_place_play_frame();
    }
    flip_probe_watch();
}

void flip_probe_push(int towards, bool run)
{
    FlipStick none = { 0.0f, 0.0f };

    play_frame(towards >= 0 ? stick_for(towards, run ? 1.0f : 0.6f) : none, run);
}

static void stand_still(void)
{
    FlipStick none = { 0.0f, 0.0f };
    int frame;

    for (frame = 0; frame < 120 && (frame < 2 || flip_is_busy(flip_hero())); frame++) {
        play_frame(none, false);
    }
}

// How far one tile is in front of another, counted in steps this way.
static float tiles_ahead(int64_t from, int64_t to, int towards)
{
    int64_t next = from;
    int dx;
    int dy;

    location_in_dir(from, towards, &next);
    dx = (int)(LOCATION_GET_X(next) - LOCATION_GET_X(from));
    dy = (int)(LOCATION_GET_Y(next) - LOCATION_GET_Y(from));

    return (float)((LOCATION_GET_X(to) - LOCATION_GET_X(from)) * dx + (LOCATION_GET_Y(to) - LOCATION_GET_Y(from)) * dy)
        / (float)(dx * dx + dy * dy);
}

// ----- Whether there would be a way -----

// Through a door is no way around something. The stick only opens those it's pushed
// against.
static bool can_go(int64_t from, int towards)
{
    int64_t door;

    return flip_can_step(from, towards)
        && !object_traversal_check_blocking_door(flip_hero(), from, towards, 0, &door);
}

// The shortest way to somewhere that's two steps further on, and goes on from
// there. It may lead anywhere, unlike the hero's own.
static int find_way_around(int64_t from, int towards)
{
    int64_t queue[SEARCH_WIDTH * SEARCH_WIDTH];
    int steps[SEARCH_WIDTH * SEARCH_WIDTH] = { 0 };
    bool seen[SEARCH_WIDTH * SEARCH_WIDTH] = { false };
    int first = 0;
    int last = 0;
    int direction;

    queue[last++] = from;
    seen[SEARCH * SEARCH_WIDTH + SEARCH] = true;
    while (first < last) {
        int64_t here = queue[first];
        int taken = steps[first++];

        if (tiles_ahead(from, here, towards) >= 2.0f && can_go(here, towards)) {
            return taken;
        }

        for (direction = 0; direction < 8; direction++) {
            int64_t next;
            int column;
            int row;

            if (!can_go(here, direction) || !location_in_dir(here, direction, &next)) {
                continue;
            }

            column = (int)(LOCATION_GET_X(next) - LOCATION_GET_X(from)) + SEARCH;
            row = (int)(LOCATION_GET_Y(next) - LOCATION_GET_Y(from)) + SEARCH;
            if (column < 0 || row < 0 || column >= SEARCH_WIDTH || row >= SEARCH_WIDTH
                || seen[row * SEARCH_WIDTH + column]) {
                continue;
            }

            seen[row * SEARCH_WIDTH + column] = true;
            steps[last] = taken + 1;
            queue[last++] = next;
        }
    }

    return 0;
}

// ----- One push -----

static Push push(int64_t from, int towards, float seconds, bool run)
{
    FlipStick stick = stick_for(towards, run ? 1.0f : 0.6f);
    SDL_FPoint before = flip_feet_of(flip_hero());
    int64_t here = from;
    Push push = { .from = from, .towards = towards };
    int still_ms = 0;
    float passed;

    push.blocked = !flip_can_step(from, towards);
    for (passed = 0.0f; passed < seconds; passed += FRAME_SECONDS) {
        SDL_FPoint feet;

        play_frame(stick, run);

        // Seen from the ground, as the camera moves too.
        feet = flip_feet_of(flip_hero());
        here = flip_place_of(flip_hero());
        feet.x -= flip_tile_middle(from).x;
        feet.y -= flip_tile_middle(from).y;
        if (feet.x == before.x && feet.y == before.y) {
            still_ms += 16;
        } else {
            push.longest_ms = SDL_max(push.longest_ms, still_ms);
            // The hero's picture moves every few frames only.
            push.still_ms += still_ms > 100 ? still_ms : 0;
            still_ms = 0;
        }
        before = feet;

        push.back = SDL_max(push.back, -tiles_ahead(from, here, towards));
    }

    push.longest_ms = SDL_max(push.longest_ms, still_ms);
    push.still_ms += still_ms > 100 ? still_ms : 0;
    push.ahead = tiles_ahead(from, here, towards);
    push.around = still_ms > STUCK_MS ? find_way_around(here, towards) : 0;
    stand_still();
    return push;
}

static void write_push(FILE* stream, const Push* push)
{
    int64_t here = flip_place_of(flip_hero());

    fprintf(stream, "from %" PRId64 ",%" PRId64 " towards %d blocked=%d ahead=%.1f back=%.1f still=%d longest=%d around=%d at=%" PRId64 ",%" PRId64 "\n",
        LOCATION_GET_X(push->from), LOCATION_GET_Y(push->from), push->towards, push->blocked,
        push->ahead, push->back, push->still_ms, push->longest_ms, push->around,
        LOCATION_GET_X(here), LOCATION_GET_Y(here));
}

// ----- Short pushes -----

// How long we go on watching after the stick was let go.
#define WATCH_MS 1000

typedef struct Tap {
    int64_t from;
    SDL_FPoint moved; // on the screen
    int stopped_ms;
    int stands_ms;
    float slid;
    float jump;
} Tap;

static bool moves_legs(int64_t obj)
{
    int anim = tig_art_id_anim_get(flip_half_picture(obj, obj_field_int32_get(obj, OBJ_F_CURRENT_AID)));

    return anim == TIG_ART_ANIM_WALK || anim == TIG_ART_ANIM_RUN || anim == TIG_ART_ANIM_STEALTH_WALK;
}

static Tap tap(int towards, int push_ms, int watch_ms, bool run)
{
    FlipStick stick = stick_for(towards, run ? 1.0f : 0.6f);
    FlipStick none = { 0.0f, 0.0f };
    Tap tap = { .from = flip_place_of(flip_hero()) };
    SDL_FPoint start = flip_glide_place();
    SDL_FPoint before = start;
    int passed;

    for (passed = 0; passed < push_ms + watch_ms; passed += FRAME_MS) {
        SDL_FPoint now;
        float way;

        play_frame(passed < push_ms ? stick : none, run);
        now = flip_glide_place();

        // A tile is twice as wide as it's tall, and as far in both directions.
        way = SDL_sqrtf((now.x - before.x) * (now.x - before.x) + 4.0f * (now.y - before.y) * (now.y - before.y));
        tap.jump = SDL_max(tap.jump, way);
        if (way > 0.0f && passed >= push_ms) {
            tap.stopped_ms = passed + 16 - push_ms;
        }
        if (moves_legs(flip_hero())) {
            tap.stands_ms = SDL_max(passed + 16 - push_ms, 0);
        } else {
            tap.slid += way;
        }
        before = now;
    }

    tap.moved = (SDL_FPoint) { before.x - start.x, before.y - start.y };
    return tap;
}

static void write_taps(FILE* stream, int towards, int push_ms, int count, int gap_ms, bool run)
{
    while (count-- > 0) {
        Tap done = tap(towards, push_ms, count > 0 ? gap_ms : WATCH_MS, run);
        int64_t here = flip_place_of(flip_hero());

        fprintf(stream, "tap %d for %d: right=%.0f down=%.0f stopped=%d stands=%d slid=%.0f jump=%.0f from=%" PRId64 ",%" PRId64 " at=%" PRId64 ",%" PRId64 "\n",
            towards, push_ms, done.moved.x, done.moved.y, done.stopped_ms, done.stands_ms, done.slid, done.jump,
            LOCATION_GET_X(done.from), LOCATION_GET_Y(done.from), LOCATION_GET_X(here), LOCATION_GET_Y(here));
    }
}

// ----- Pushes and saves, to the frame -----

// "1,92967,82581", as a space ends a word there.
static void travel(char* text)
{
    char* comma;

    while ((comma = strchr(text, ',')) != NULL) {
        *comma = ' ';
    }
    flip_probe_travel(text);
}

// How long it takes until the hero is seen to go this way, or -1, and how far they're moved
// in a single frame at most.
typedef struct Turn {
    int towards;
    int passed_ms;
    int turned_ms;
    float jump;
} Turn;

static void watch_turn(Turn* turn, SDL_FPoint before)
{
    SDL_FPoint now = flip_glide_place();
    FlipStick way = stick_for(turn->towards, 1.0f);

    turn->jump = SDL_max(turn->jump, flip_ground_distance(now.x - before.x, now.y - before.y));
    turn->passed_ms += FRAME_MS;
    if (turn->turned_ms < 0 && (now.x - before.x) * way.x + 2.0f * (now.y - before.y) * way.y > 0.5f) {
        turn->turned_ms = turn->passed_ms;
    }
}

// "2 96 - 304 save run 0 16": right for 96 ms, nothing for 304, a quick save, and up for 16
// with the stick all the way.
static void play(FILE* stream, char* text)
{
    float push = 0.6f;
    Turn turn = { 0, 0, -1, 0.0f };
    char* word;

    for (word = strtok(text, " "); word != NULL; word = strtok(NULL, " ")) {
        FlipStick stick = { 0.0f, 0.0f };
        const char* next;
        int left_ms;

        if (strcmp(word, "late") == 0) {
            is_camera_late = true;
            continue;
        }

        if (strcmp(word, "run") == 0) {
            push = 1.0f;
            continue;
        }

        if (strcmp(word, "save") == 0) {
            bool saved = flip_quick_save_run(FLIP_KEY_QUICK_SAVE);
            int64_t next = flip_step_place(flip_hero());
            int64_t end = flip_probe_goal(flip_hero());

            fprintf(stream, "%s in=%" PRId64 ",%" PRId64 " to=%" PRId64 ",%" PRId64 "\n", saved ? "saved" : "failed",
                LOCATION_GET_X(next), LOCATION_GET_Y(next), LOCATION_GET_X(end), LOCATION_GET_Y(end));
            continue;
        }

        if (strcmp(word, "load") == 0) {
            // As the key does that Select + L2 sends.
            fprintf(stream, "%s\n", mainmenu_ui_quick_load() ? "loaded" : "failed");
            continue;
        }

        if (strncmp(word, "travel:", 7) == 0) {
            travel(word + 7);
            continue;
        }

        if (strncmp(word, "turn:", 5) == 0) {
            turn = (Turn) { SDL_atoi(word + 5), 0, -1, 0.0f };
            continue;
        }

        if (*word >= '0' && *word < '8') {
            stick = stick_for(*word - '0', push);
        }
        next = strtok(NULL, " ");
        for (left_ms = next != NULL ? SDL_atoi(next) : 0; left_ms > 0; left_ms -= FRAME_MS) {
            SDL_FPoint before = flip_glide_place();

            play_frame(stick, push == 1.0f);
            watch_turn(&turn, before);
        }
    }
    is_camera_late = false;

    fprintf(stream, "turned=%d jump=%.0f\n", turn.turned_ms, turn.jump);
    flip_probe_standing("standing", stream);
}

// ----- Small things in the way -----

static bool is_solid(int64_t loc);

// Sixteen tiles around the hero: # is in the way. Up on the page is up on the
// left on the screen, and x grows downwards.
static void write_map(FILE* stream)
{
    int64_t here = flip_place_of(flip_hero());
    int dx;
    int dy;

    for (dx = -8; dx <= 8; dx++) {
        for (dy = -8; dy <= 8; dy++) {
            int64_t loc = LOCATION_MAKE(LOCATION_GET_X(here) + dx, LOCATION_GET_Y(here) + dy);

            fputs(dx == 0 && dy == 0 ? " @" : is_solid(loc) ? " #" : " .", stream);
        }
        fputc('\n', stream);
    }
}

static bool is_solid(int64_t loc)
{
    int direction;

    if (tile_is_blocking(loc, false)) {
        return true;
    }

    for (direction = 1; direction < 8; direction += 2) {
        int64_t beside;

        if (location_in_dir(loc, direction, &beside) && flip_can_step(beside, (direction + 4) % 8)) {
            return false;
        }
    }
    return true;
}

static bool is_among(const int64_t* tiles, int count, int64_t loc)
{
    int index;

    for (index = 0; index < count; index++) {
        if (tiles[index] == loc) {
            return true;
        }
    }
    return false;
}

// How many solid tiles touch each other here, or 0 if they're too many.
static int find_thing(int64_t loc, int64_t* tiles)
{
    int count = 1;
    int index;
    int direction;

    tiles[0] = loc;
    for (index = 0; index < count; index++) {
        for (direction = 0; direction < 8; direction++) {
            int64_t next;

            if (!location_in_dir(tiles[index], direction, &next) || is_among(tiles, count, next) || !is_solid(next)) {
                continue;
            }
            if (count == SMALL) {
                return 0;
            }
            tiles[count++] = next;
        }
    }

    return count;
}

// A free tile next to some small thing, or 0.
static int64_t find_start(Uint64* seed, int64_t middle, int away)
{
    int64_t tiles[SMALL];
    int tries;

    for (tries = 0; tries < 20000; tries++) {
        int64_t loc = LOCATION_MAKE(LOCATION_GET_X(middle) + SDL_rand_r(seed, 2 * away + 1) - away,
            LOCATION_GET_Y(middle) + SDL_rand_r(seed, 2 * away + 1) - away);
        int direction = SDL_rand_r(seed, 8);
        int64_t beside;
        int count;

        if (!is_solid(loc)) {
            continue;
        }

        count = find_thing(loc, tiles);
        if (count > 0
            && location_in_dir(tiles[SDL_rand_r(seed, count)], direction, &beside)
            && !is_solid(beside)) {
            return beside;
        }
    }

    return 0;
}

// Nobody should get into the way, or into a fight.
static void send_everyone_away(void)
{
    ObjectList people;
    ObjectNode* node;
    int64_t here = flip_place_of(flip_hero());
    LocRect around = {
        .x1 = LOCATION_GET_X(here) - 40,
        .y1 = LOCATION_GET_Y(here) - 40,
        .x2 = LOCATION_GET_X(here) + 40,
        .y2 = LOCATION_GET_Y(here) + 40,
    };

    object_list_rect(&around, OBJ_TM_NPC, &people);
    for (node = people.head; node != NULL; node = node->next) {
        object_destroy(node->obj);
    }
    object_list_destroy(&people);
}

static void push_around(FILE* stream, const char* text)
{
    unsigned int start = 1;
    int count = 1;
    int away = 30;
    int64_t middle = flip_place_of(flip_hero());
    Uint64 seed;

    sscanf(text, "%u %d %d", &start, &count, &away);
    seed = start;
    for (; count > 0; count--) {
        int64_t from = find_start(&seed, middle, away);
        int towards;

        if (from == 0) {
            fprintf(stream, "nothing small here\n");
            break;
        }

        for (towards = 0; towards < 8; towards++) {
            Push done;

            object_move_to(flip_hero(), from, 0, 0);
            send_everyone_away();
            stand_still();
            done = push(from, towards, PUSH_SECONDS, true);
            write_push(stream, &done);
        }
    }

    object_move_to(flip_hero(), middle, 0, 0);
}

bool flip_probe_walk(const char* line, FILE* stream)
{
    int towards;
    float seconds;
    int push_ms;
    int count = 1;
    int gap_ms = 0;

    if (flip_hero() == OBJ_HANDLE_NULL) {
        return false;
    }

    if (sscanf(line, "push %d %f", &towards, &seconds) == 2 && towards >= 0 && towards < 8) {
        Push done = push(flip_place_of(flip_hero()), towards, seconds, strstr(line, "run") != NULL);

        write_push(stream, &done);
    } else if (sscanf(line, "tap %d %d %d %d", &towards, &push_ms, &count, &gap_ms) >= 2 && towards >= 0 && towards < 8) {
        write_taps(stream, towards, push_ms, count, gap_ms, strstr(line, "run") != NULL);
    } else if (strncmp(line, "play ", 5) == 0) {
        char text[200];

        SDL_strlcpy(text, line + 5, sizeof(text));
        play(stream, text);
    } else if (strcmp(line, "tiles") == 0) {
        write_map(stream);
    } else if (strncmp(line, "push-around", 11) == 0) {
        push_around(stream, line + 11);
    } else {
        return false;
    }

    return true;
}
