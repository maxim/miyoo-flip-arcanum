#include "flip/hidden.h"

#include <tig/tig.h>

#include "flip/flip.h"
#include "flip/party.h"
#include "flip/still.h"
#include "flip/target.h"
#include "flip/things.h"
#include "game/gamelib.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"

#define CHECK_SECONDS 0.05f

// Whoever stands still is only looked at again this often: a door may have opened
// in front of them. While the world stands still, not even that.
#define LOOK_AGAIN_SECONDS 0.5f

// The party and the target.
#define MAX_WATCHED (FLIP_PARTY_MAX + 1)

// Points of the picture that are looked at. Those next to the body don't count.
#define COLUMNS 5
#define ROWS 7

// For `object_at_screen_pos`: what's seen there, whether or not it can be clicked.
#define FRONT_SEEN 0x04

// How somebody stood there when they were looked at.
typedef struct Pose {
    int64_t place;
    int offset_x;
    int offset_y;
    tig_art_id_t art_id;
    bool is_on_screen;
} Pose;

typedef struct Watched {
    int64_t obj;
    Pose pose;
    bool was_checked;
    bool is_hidden;
    float age; // since the last look
} Watched;

static Watched watched[MAX_WATCHED];
static int watched_count;
static int last_checked;
static float until_check;

// ----- Whether something stands in front of them -----

// Many creatures are drawn larger or smaller than their picture, and the engine reads
// whatever is behind a picture if it's asked for a point outside of it.
static bool is_body_at(int64_t obj, const TigRect* rect, int x, int y)
{
    tig_art_id_t art_id = obj_field_int32_get(obj, OBJ_F_CURRENT_AID);
    TigArtFrameData picture;
    int picture_x;
    int picture_y;

    if (rect->width <= 0 || rect->height <= 0
        || tig_art_frame_data(art_id, &picture) != TIG_OK
        || picture.width <= 0 || picture.height <= 0) {
        return false;
    }

    picture_x = SDL_clamp((x - rect->x) * picture.width / rect->width, 0, picture.width - 1);
    picture_y = SDL_clamp((y - rect->y) * picture.height / rect->height, 0, picture.height - 1);
    return tig_art_hit_test(art_id, picture_x, picture_y) == TIG_OK;
}

// What belongs to the place. People may stand in front of each other, but the player
// always has to find the hero, also behind an ogre.
static bool covers(int64_t obj, int64_t behind)
{
    switch (obj_field_int32_get(obj, OBJ_F_TYPE)) {
    case OBJ_TYPE_PC:
    case OBJ_TYPE_NPC:
        return behind == flip_hero() && obj != behind;
    case OBJ_TYPE_WALL:
    case OBJ_TYPE_PORTAL:
    case OBJ_TYPE_SCENERY:
    case OBJ_TYPE_CONTAINER:
        return true;
    default:
        return false;
    }
}

static bool is_covered_at(int64_t obj, int x, int y)
{
    int64_t front;

    // The body is there, so when nothing is found it's under a roof. Trees can't be
    // clicked, but they hide people all the same.
    return !object_at_screen_pos(x, y, &front, FRONT_SEEN) || covers(front, obj);
}

// Whether a third of them or more can't be seen.
static bool is_behind_something(int64_t obj)
{
    TigRect rect;
    int body = 0;
    int covered = 0;
    int column;
    int row;

    object_get_rect(obj, 0, &rect);
    for (row = 0; row < ROWS; row++) {
        for (column = 0; column < COLUMNS; column++) {
            int x = rect.x + rect.width * (2 * column + 1) / (2 * COLUMNS);
            int y = rect.y + rect.height * (2 * row + 1) / (2 * ROWS);

            if (is_body_at(obj, &rect, x, y)) {
                body++;
                covered += is_covered_at(obj, x, y) ? 1 : 0;
            }
        }
    }

    return covered > 0 && 3 * covered >= body;
}

// ----- Who is watched -----

static void draw_again(int64_t obj)
{
    TigRect rect;

    if (obj_handle_is_valid(obj)) {
        object_get_rect(obj, 0, &rect);
        gamelib_invalidate_rect(&rect);
    }
}

static bool is_in(const int64_t* list, int count, int64_t obj)
{
    int index;

    for (index = 0; index < count; index++) {
        if (list[index] == obj) {
            return true;
        }
    }

    return false;
}

static Watched* find_watched(int64_t obj)
{
    int index;

    for (index = 0; index < watched_count; index++) {
        if (watched[index].obj == obj) {
            return &(watched[index]);
        }
    }

    return NULL;
}

static int find_wanted(int64_t* wanted)
{
    const FlipTarget* target = flip_target();
    int count = flip_party(wanted);

    // A door is part of the wall it's in.
    if (target != NULL && target->obj != OBJ_HANDLE_NULL && !is_in(wanted, count, target->obj)
        && obj_field_int32_get(target->obj, OBJ_F_TYPE) != OBJ_TYPE_PORTAL) {
        wanted[count++] = target->obj;
    }

    return count;
}

// Keeps what's known of those who are still wanted.
static void update_watched(void)
{
    int64_t wanted[MAX_WATCHED];
    Watched now[MAX_WATCHED];
    int count = find_wanted(wanted);
    int index;

    for (index = 0; index < count; index++) {
        const Watched* before = find_watched(wanted[index]);

        now[index] = before != NULL ? *before : (Watched) { .obj = wanted[index] };
    }

    for (index = 0; index < watched_count; index++) {
        if (watched[index].is_hidden && !is_in(wanted, count, watched[index].obj)) {
            draw_again(watched[index].obj);
        }
    }

    SDL_memcpy(watched, now, sizeof(now[0]) * (size_t)count);
    watched_count = count;
}

// ----- Looking at them -----

// The frame of the picture doesn't matter: people move a little all the time.
static Pose pose_of(int64_t obj)
{
    return (Pose) {
        .place = obj_field_int64_get(obj, OBJ_F_LOCATION),
        .offset_x = obj_field_int32_get(obj, OBJ_F_OFFSET_X),
        .offset_y = obj_field_int32_get(obj, OBJ_F_OFFSET_Y),
        .art_id = tig_art_id_frame_set(obj_field_int32_get(obj, OBJ_F_CURRENT_AID), 0),
        .is_on_screen = flip_is_on_screen(flip_feet_of(obj)),
    };
}

static bool is_same_pose(const Pose* a, const Pose* b)
{
    return a->place == b->place
        && a->offset_x == b->offset_x
        && a->offset_y == b->offset_y
        && a->art_id == b->art_id
        && a->is_on_screen == b->is_on_screen;
}

static bool needs_check(const Watched* one, const Pose* pose)
{
    return !one->was_checked
        || !is_same_pose(&(one->pose), pose)
        || (one->age >= LOOK_AGAIN_SECONDS && !flip_is_still());
}

static void check(Watched* one, const Pose* pose)
{
    bool is_hidden = pose->is_on_screen && is_behind_something(one->obj);

    if (is_hidden != one->is_hidden) {
        draw_again(one->obj);
    }

    one->pose = *pose;
    one->was_checked = true;
    one->is_hidden = is_hidden;
    one->age = 0.0f;
}

// Looks at one of them each time, as it takes a while to find what's in front.
static void check_next(void)
{
    int index;

    for (index = 1; index <= watched_count; index++) {
        int turn = (last_checked + index) % watched_count;
        Pose pose = pose_of(watched[turn].obj);

        if (needs_check(&(watched[turn]), &pose)) {
            check(&(watched[turn]), &pose);
            last_checked = turn;
            return;
        }
    }
}

static void grow_older(float seconds)
{
    int index;

    for (index = 0; index < watched_count; index++) {
        watched[index].age += seconds;
    }
}

void flip_hidden_tick(float seconds)
{
    grow_older(seconds);

    until_check -= seconds;
    if (until_check <= 0.0f && flip_hero() != OBJ_HANDLE_NULL) {
        until_check = CHECK_SECONDS;
        update_watched();
        check_next();
    }
}

bool flip_is_hidden_from_view(int64_t obj)
{
    const Watched* one = find_watched(obj);

    return one != NULL && one->is_hidden;
}

void flip_hidden_reset(void)
{
    watched_count = 0;
    last_checked = 0;
    until_check = 0.0f;
}

// ----- For the engine -----

int64_t flip_shines_through(int index)
{
    int at;

    for (at = 0; at < watched_count; at++) {
        if (watched[at].is_hidden && index-- == 0) {
            return watched[at].obj;
        }
    }

    return OBJ_HANDLE_NULL;
}
