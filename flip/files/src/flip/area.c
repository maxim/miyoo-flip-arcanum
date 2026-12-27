#include "flip/area.h"

#include "flip/paint.h"
#include "flip/things.h"
#include "flip/tiles.h"
#include "game/critter.h"
#include "game/feature.h"
#include "game/location.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/spell_rules.h"

// As `magictech_blast_params` does it: spells spare our own people, but the
// blast of a grenade doesn't.
static TargetParams params_of(int spell)
{
    TargetParams params = magictech_spells[spell].target_params[0];

    if (feature_enabled(FEATURE_GRENADE_BLASTS) && spell_rules_is_blast(spell)) {
        params.tgt &= ~TGT_NON_PARTY_CRITTERS;
    }

    return params;
}

static void add(FlipArea* area, int64_t obj)
{
    if (area->hit_count == FLIP_AREA_MOST || !flip_is_critter(obj) || critter_is_dead(obj)) {
        return;
    }

    area->hit[area->hit_count++] = obj;
    if (flip_is_ours(obj)) {
        area->friends++;
    }
}

static void find_hit(int spell, int64_t item, const TargetDescriptor* target, FlipArea* area)
{
    static TargetList list;
    TargetContext context;
    TargetParams params = params_of(spell);
    int64_t hero = flip_hero();
    int index;

    target_context_init(&context, NULL, hero);
    context.params = &params;
    context.targets = &list;
    context.attacker_obj = hero;
    if (item != OBJ_HANDLE_NULL) {
        context.self_obj = item;
    }

    if (target->is_loc) {
        context.orig_target_loc = target->loc;
    } else {
        context.orig_target_obj = target->obj;
    }

    target_context_build_list(&context);
    for (index = 0; index < list.cnt; index++) {
        if (list.entries[index].obj != OBJ_HANDLE_NULL) {
            add(area, list.entries[index].obj);
        }
    }
}

void flip_area_find(int spell, int64_t item, const TargetDescriptor* target, FlipArea* area)
{
    SDL_zerop(area);
    area->middle = target->is_loc ? target->loc : flip_place_of(target->obj);

    if (spell < 0 || spell >= MT_SPELL_COUNT) {
        return;
    }

    area->radius = magictech_aoe_radius_get(spell);
    if (area->radius > 0) {
        find_hit(spell, item, target, area);
    }
}

void flip_area_draw(const FlipArea* area)
{
    static const SDL_Color tint = { 232, 120, 40, 52 };
    static const SDL_Color edge = { 232, 120, 40, 200 };
    static const SDL_Color friend_tint = { 230, 40, 30, 130 };
    int64_t x = LOCATION_GET_X(area->middle);
    int64_t y = LOCATION_GET_Y(area->middle);
    int index;
    int dx;
    int dy;

    if (area->radius == 0) {
        return;
    }

    for (dy = -area->radius; dy <= area->radius; dy++) {
        for (dx = -area->radius; dx <= area->radius; dx++) {
            flip_tile_fill(LOCATION_MAKE(x + dx, y + dy), tint);
        }
    }
    flip_tile_range(area->middle, area->radius, edge);

    for (index = 0; index < area->hit_count; index++) {
        if (flip_is_ours(area->hit[index])) {
            flip_tile_fill(flip_place_of(area->hit[index]), friend_tint);
            flip_tile_ring(flip_feet_of(area->hit[index]), 60.0f, flip_color_poor);
        }
    }
}
