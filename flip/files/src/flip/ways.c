#include "flip/ways.h"

#include "flip/things.h"
#include "game/jumppoint.h"
#include "game/location.h"
#include "game/map.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/sector.h"
#include "game/townmap.h"

#define WAYS_MAX 60

// A wide gate is many tiles next to each other.
#define SAME_WAY 8

static struct {
    int64_t loc;
    int dst_map;
    WmapUiPlace place;
} ways[WAYS_MAX];

static int way_count;

// ----- Ways to other maps -----

static bool is_known_already(const JumpPoint* point)
{
    int index;

    for (index = 0; index < way_count; index++) {
        if (ways[index].dst_map == point->dst_map && location_dist(ways[index].loc, point->loc) <= SAME_WAY) {
            return true;
        }
    }

    return false;
}

static const char* name_of(const JumpPoint* point)
{
    if (wmap_ui_map_is_outside(map_current_map())) {
        return "Way in";
    }

    return wmap_ui_map_is_outside(point->dst_map) ? "Way out" : "Way on";
}

int flip_ways_find(void)
{
    int index;

    way_count = 0;
    for (index = 0; index < jumppoint_count() && way_count < WAYS_MAX; index++) {
        const JumpPoint* point = jumppoint_at(index);
        WmapUiPlace place = { 0 };

        if (is_known_already(point) || !wmap_ui_loc_spot(point->loc, &(place.x), &(place.y))) {
            continue;
        }

        place.name = name_of(point);
        ways[way_count].loc = point->loc;
        ways[way_count].dst_map = point->dst_map;
        ways[way_count].place = place;
        way_count++;
    }

    return way_count;
}

WmapUiPlace flip_way_get(int index)
{
    return ways[index].place;
}

// ----- Signs -----

#define LOOK_SECONDS 0.5f
#define SIGHT 14

static bool is_sign(int64_t obj)
{
    return obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_SCENERY
        && (obj_field_int32_get(obj, OBJ_F_SCENERY_FLAGS) & OSCF_MARKS_TOWNMAP) != 0;
}

static void mark_signs(int64_t here)
{
    LocRect rect = {
        LOCATION_GET_X(here) - SIGHT,
        LOCATION_GET_Y(here) - SIGHT,
        LOCATION_GET_X(here) + SIGHT,
        LOCATION_GET_Y(here) + SIGHT,
    };
    ObjectList objects;
    ObjectNode* node;

    object_list_rect(&rect, OBJ_TM_SCENERY, &objects);
    for (node = objects.head; node != NULL; node = node->next) {
        if (is_sign(node->obj) && flip_thing_is_seen(node->obj)) {
            wmap_ui_mark_townmap(node->obj);
        }
    }
    object_list_destroy(&objects);
}

void flip_ways_tick(float seconds)
{
    static float waited;
    static int64_t looked_from;
    int64_t hero = flip_hero();
    int64_t here;

    waited += seconds;
    if (waited < LOOK_SECONDS || hero == OBJ_HANDLE_NULL) {
        return;
    }
    waited = 0.0f;

    here = flip_place_of(hero);
    if (here != looked_from && townmap_get(sector_id_from_loc(here)) != TOWNMAP_NONE) {
        mark_signs(here);
    }
    looked_from = here;
}
