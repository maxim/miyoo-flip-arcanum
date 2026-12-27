#include "flip/things.h"

#include "flip/camera.h"
#include "flip/fight.h"
#include "flip/glide.h"
#include "flip/view.h"
#include "game/ai.h"
#include "game/critter.h"
#include "game/item.h"
#include "game/location.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/player.h"
#include "game/roof.h"
#include "game/script.h"

#define TILE_WIDTH 80
#define TILE_HEIGHT 40

// Something half outside the screen can still be meant.
#define EDGE 12.0f

#define LOOKED_FOR (OBJ_TM_CRITTER | OBJ_TM_ITEM | OBJ_TM_PORTAL | OBJ_TM_CONTAINER | OBJ_TM_SCENERY | OBJ_TM_TRAP)

int64_t flip_hero(void)
{
    return player_get_local_pc_obj();
}

int64_t flip_place_of(int64_t obj)
{
    return obj_field_int64_get(obj, OBJ_F_LOCATION);
}

SDL_FPoint flip_tile_middle(int64_t loc)
{
    int64_t x;
    int64_t y;

    location_xy(loc, &x, &y);
    return (SDL_FPoint) { (float)(x + TILE_WIDTH / 2), (float)(y + TILE_HEIGHT / 2) };
}

SDL_FPoint flip_feet_of(int64_t obj)
{
    SDL_Point point = flip_map_point_of(obj);
    int64_t x;
    int64_t y;

    location_origin_get(&x, &y);
    return (SDL_FPoint) { (float)(x + point.x), (float)(y + point.y) };
}

bool flip_is_critter(int64_t obj)
{
    return obj != OBJ_HANDLE_NULL && obj_type_is_critter(obj_field_int32_get(obj, OBJ_F_TYPE));
}

bool flip_is_ours(int64_t obj)
{
    return flip_is_critter(obj)
        && (obj == flip_hero() || critter_pc_leader_get(obj) == flip_hero());
}

bool flip_fights_us(int64_t npc)
{
    int64_t opponent;

    if (!flip_is_critter(npc) || obj_field_int32_get(npc, OBJ_F_TYPE) != OBJ_TYPE_NPC
        || (obj_field_int32_get(npc, OBJ_F_NPC_FLAGS) & ONF_FIGHTING) == 0) {
        return false;
    }

    opponent = obj_field_handle_get(npc, OBJ_F_NPC_COMBAT_FOCUS);
    return opponent != OBJ_HANDLE_NULL && obj_handle_is_valid(opponent) && flip_is_ours(opponent);
}

// Monsters. Someone who has something to say isn't one, even if they'd attack
// later.
static bool attacks_on_sight(int64_t npc)
{
    unsigned int flags = obj_field_int32_get(npc, OBJ_F_NPC_FLAGS);

    return (flags & ONF_KOS) != 0
        && (flags & ONF_KOS_OVERRIDE) == 0
        && !flip_has_script(npc, SAP_DIALOG)
        && !critter_faction_same(npc, flip_hero());
}

bool flip_is_enemy(int64_t obj)
{
    return obj != OBJ_HANDLE_NULL
        && obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_NPC
        && !critter_is_dead(obj)
        && !flip_is_ours(obj)
        && (flip_fights_us(obj) || attacks_on_sight(obj));
}

// Only walls and doors hide people. Between trees or over a counter, one can see them.
bool flip_is_behind_wall(int64_t obj)
{
    int64_t block = ai_sight_block(flip_hero(), flip_place_of(obj));
    int type = block != OBJ_HANDLE_NULL ? obj_field_int32_get(block, OBJ_F_TYPE) : -1;

    return type == OBJ_TYPE_WALL || type == OBJ_TYPE_PORTAL;
}

bool flip_is_out_of_reach(int64_t obj)
{
    return flip_is_critter(obj)
        && !flip_is_ours(obj)
        && !flip_fights_us(obj)
        && !(flip_in_combat() && flip_is_enemy(obj))
        && flip_is_behind_wall(obj);
}

bool flip_has_loot(int64_t obj)
{
    int64_t* items;
    int count = item_list_get(obj, &items);
    bool found = false;
    int index;

    // Claws and the like are items too, but nobody can take them.
    for (index = 0; index < count && !found; index++) {
        found = (obj_field_int32_get(items[index], OBJ_F_ITEM_FLAGS) & OIF_NO_DISPLAY) == 0;
    }
    if (count > 0) {
        item_list_free(items);
    }

    return found;
}

bool flip_has_script(int64_t obj, int attachment)
{
    Script script;

    obj_arrayfield_script_get(obj, OBJ_F_SCRIPTS_IDX, attachment, &script);
    return script.num != 0;
}

static bool is_bed(int64_t obj)
{
    return tig_art_scenery_id_type_get(obj_field_int32_get(obj, OBJ_F_CURRENT_AID)) == TIG_ART_SCENERY_TYPE_BEDS;
}

bool flip_is_usable_scenery(int64_t obj)
{
    return is_bed(obj) || flip_has_script(obj, SAP_USE);
}

bool flip_is_readable_scenery(int64_t obj)
{
    return flip_has_script(obj, SAP_EXAMINE);
}

static bool is_within(const SDL_FRect* view, SDL_FPoint point)
{
    return point.x >= view->x - EDGE
        && point.y >= view->y - EDGE
        && point.x < view->x + view->w + EDGE
        && point.y < view->y + view->h + EDGE;
}

bool flip_is_on_screen(SDL_FPoint point)
{
    return is_within(&flip_view, point);
}

// The camera moves over for what's too far away for the screen, as long as the
// hero fits on it too.
static bool is_near_hero(SDL_FPoint point)
{
    SDL_FPoint hero = flip_feet_of(flip_hero());

    return SDL_fabsf(point.x - hero.x) <= FLIP_CAMERA_REACH_X
        && SDL_fabsf(point.y - hero.y) <= FLIP_CAMERA_REACH_Y;
}

// Zooming in takes nobody away: whoever would be on the screen at 1:1 still counts.
static bool can_be_shown(SDL_FPoint point)
{
    SDL_FRect wide = flip_view_wide();

    return is_within(&wide, point) || is_near_hero(point);
}

// The hero notices sneaking people and invisible ones only as the engine
// allows, and then it draws them.
static bool is_hidden(int64_t obj)
{
    unsigned int flags = obj_field_int32_get(obj, OBJ_F_FLAGS);

    if ((flags & (OF_DESTROYED | OF_OFF | OF_DONTDRAW | OF_CLICK_THROUGH | OF_INVENTORY)) != 0) {
        return true;
    }

    return (flags & OF_INVISIBLE) != 0 && !magictech_check_env_sf(OSF_DETECTING_INVISIBLE);
}

static bool is_under_roof(int64_t obj)
{
    TigRect rect;

    object_get_rect(obj, 0, &rect);
    return roof_hit_test(rect.x + rect.width / 2, rect.y + rect.height / 2);
}

bool flip_thing_is_seen(int64_t obj)
{
    return obj != OBJ_HANDLE_NULL
        && !is_hidden(obj)
        && can_be_shown(flip_feet_of(obj))
        && !is_under_roof(obj);
}

bool flip_is_taken_up(int64_t loc)
{
    ObjectList solids;
    ObjectNode* node;
    bool taken = false;

    object_list_location(loc, OBJ_TM_CONTAINER | OBJ_TM_SCENERY, &solids);
    for (node = solids.head; node != NULL && !taken; node = node->next) {
        taken = (obj_field_int32_get(node->obj, OBJ_F_FLAGS) & (OF_NO_BLOCK | OF_OFF | OF_DESTROYED)) == 0;
    }
    object_list_destroy(&solids);

    return taken;
}

void flip_trim_end(char* text)
{
    size_t length;

    for (length = strlen(text); length > 0 && text[length - 1] == ' '; length--) {
        text[length - 1] = '\0';
    }
}

void flip_thing_name(int64_t obj, char* name, size_t size)
{
    char buffer[1000] = "";

    object_examine(obj, flip_hero(), buffer);
    flip_trim_end(buffer);
    SDL_strlcpy(name, buffer, size);
}

// There can be hundreds of trees and stones, so they go first.
static bool is_scenery_only(int64_t obj, int type)
{
    return type == OBJ_TYPE_SCENERY && !flip_is_usable_scenery(obj) && !flip_is_readable_scenery(obj);
}

static bool describe(int64_t obj, int64_t hero, FlipThing* thing)
{
    thing->obj = obj;
    thing->type = obj_field_int32_get(obj, OBJ_F_TYPE);

    if (obj == hero || is_scenery_only(obj, thing->type) || !flip_thing_is_seen(obj)) {
        return false;
    }

    thing->loc = flip_place_of(obj);
    thing->feet = flip_feet_of(obj);
    thing->distance = (int)location_dist(flip_place_of(hero), thing->loc);
    return true;
}

static int by_distance(const void* a, const void* b)
{
    const FlipThing* first = a;
    const FlipThing* second = b;

    if (first->distance != second->distance) {
        return first->distance - second->distance;
    }

    // Always in the same order, or the prompt would jump between two of them.
    return first->obj < second->obj ? -1 : first->obj > second->obj;
}

// A part of the map this wide touches at most four of its sectors. Neither the pointer nor a
// fight takes the camera so far away from the hero that it takes more, see `look` in camera.c.
#define WIDEST_AREA 64

static bool is_small_enough(const LocRect* tiles)
{
    return tiles->x2 - tiles->x1 <= WIDEST_AREA && tiles->y2 - tiles->y1 <= WIDEST_AREA;
}

// Everything `can_be_shown` might allow. If the picture is somewhere else entirely, only what's
// around the hero counts: all the map in between would have to be loaded.
static bool area_to_search(int64_t hero, LocRect* tiles)
{
    SDL_FPoint middle = flip_feet_of(hero);
    SDL_FRect wide = flip_view_wide();
    TigRect both = { (int)wide.x, (int)wide.y, (int)wide.w, (int)wide.h };
    TigRect near_hero = {
        (int)middle.x - FLIP_CAMERA_REACH_X,
        (int)middle.y - FLIP_CAMERA_REACH_Y,
        2 * FLIP_CAMERA_REACH_X,
        2 * FLIP_CAMERA_REACH_Y,
    };

    tig_rect_union(&both, &near_hero, &both);
    return (location_screen_rect_to_loc_rect(&both, tiles) && is_small_enough(tiles))
        || location_screen_rect_to_loc_rect(&near_hero, tiles);
}

int flip_things_around(FlipThing* things, int max)
{
    LocRect tiles;
    ObjectList objects;
    ObjectNode* node;
    int64_t hero = flip_hero();
    int count = 0;

    if (hero == OBJ_HANDLE_NULL || !area_to_search(hero, &tiles)) {
        return 0;
    }

    object_list_rect(&tiles, LOOKED_FOR, &objects);
    for (node = objects.head; node != NULL && count < max; node = node->next) {
        if (describe(node->obj, hero, &(things[count]))) {
            count++;
        }
    }
    object_list_destroy(&objects);

    SDL_qsort(things, count, sizeof(*things), by_distance);
    return count;
}
