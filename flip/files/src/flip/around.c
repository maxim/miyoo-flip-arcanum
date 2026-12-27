#include "flip/around.h"

#include "flip/fight.h"
#include "flip/locks.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/ai.h"
#include "game/critter.h"
#include "game/jumppoint.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/portal.h"
#include "game/script.h"

// ----- What there is to do -----

static bool can_talk(int64_t obj)
{
    unsigned int flags = obj_field_int32_get(obj, OBJ_F_CRITTER_FLAGS);
    bool beast = (flags & (OCF_ANIMAL | OCF_MONSTER)) != 0;

    if (beast && !flip_has_script(obj, SAP_DIALOG)) {
        return false;
    }

    return ai_can_speak(obj, flip_hero(), true) == AI_SPEAK_OK;
}

static FlipVerb verb_for_critter(int64_t obj, bool enemy)
{
    bool speaks_dead = (obj_field_int32_get(obj, OBJ_F_SPELL_FLAGS) & OSF_SPOKEN_WITH_DEAD) != 0;

    if (critter_is_dead(obj) && !speaks_dead) {
        return FLIP_VERB_SEARCH;
    }

    if (enemy) {
        return FLIP_VERB_ATTACK;
    }

    // As in the original, weapons in hand leave nothing to talk about.
    if (flip_in_combat()) {
        return flip_is_ours(obj) ? FLIP_VERB_NONE : FLIP_VERB_ATTACK;
    }

    return can_talk(obj) ? FLIP_VERB_TALK : FLIP_VERB_NONE;
}

static FlipVerb verb_for_portal(int64_t obj)
{
    tig_art_id_t art_id = obj_field_int32_get(obj, OBJ_F_CURRENT_AID);

    if (object_is_busted(obj)) {
        return FLIP_VERB_NONE;
    }

    if (tig_art_portal_id_type_get(art_id) == TIG_ART_PORTAL_TYPE_WINDOW) {
        // Many never open, and the engine marks those as jammed.
        bool opens = (obj_field_int32_get(obj, OBJ_F_PORTAL_FLAGS) & OPF_JAMMED) == 0;

        return opens ? FLIP_VERB_CLIMB : FLIP_VERB_NONE;
    }

    if (portal_is_open(obj)) {
        return FLIP_VERB_CLOSE;
    }

    return flip_lock_can_be_picked(obj) ? FLIP_VERB_PICK : FLIP_VERB_OPEN;
}

static FlipVerb verb_for_scenery(int64_t obj)
{
    tig_art_id_t art_id = obj_field_int32_get(obj, OBJ_F_CURRENT_AID);

    if (tig_art_scenery_id_type_get(art_id) == TIG_ART_SCENERY_TYPE_BEDS) {
        return FLIP_VERB_SLEEP;
    }

    return flip_is_usable_scenery(obj) ? FLIP_VERB_USE : FLIP_VERB_LOOK;
}

static FlipVerb verb_for(const FlipThing* thing, bool enemy)
{
    switch (thing->type) {
    case OBJ_TYPE_PC:
    case OBJ_TYPE_NPC:
        return verb_for_critter(thing->obj, enemy);
    case OBJ_TYPE_PORTAL:
        return verb_for_portal(thing->obj);
    case OBJ_TYPE_CONTAINER:
        return flip_lock_can_be_picked(thing->obj) ? FLIP_VERB_PICK : FLIP_VERB_SEARCH;
    case OBJ_TYPE_SCENERY:
        return verb_for_scenery(thing->obj);
    case OBJ_TYPE_TRAP:
        return FLIP_VERB_NONE;
    default:
        return FLIP_VERB_TAKE;
    }
}

// A chest stays: something can be put into it.
static bool is_emptied(const FlipTarget* target)
{
    return target->verb == FLIP_VERB_SEARCH && flip_is_critter(target->obj) && !flip_has_loot(target->obj);
}

static bool describe(const FlipThing* thing, FlipTarget* target)
{
    target->obj = thing->obj;
    target->loc = thing->loc;
    target->distance = thing->distance;
    target->enemy = flip_is_enemy(thing->obj);
    target->verb = verb_for(thing, target->enemy);
    target->seen = !flip_is_critter(thing->obj) || !flip_is_behind_wall(thing->obj);

    if (target->verb == FLIP_VERB_NONE || (!target->seen && flip_is_out_of_reach(target->obj)) || is_emptied(target)) {
        return false;
    }

    // To take something, the hero has to stand where it lies. Some things lie where a heap
    // or a rock stands too, and nobody ever gets there, in the original neither.
    target->buried = target->verb == FLIP_VERB_TAKE && flip_is_taken_up(thing->loc);
    flip_thing_name(thing->obj, target->name, sizeof(target->name));
    return true;
}

// With the weapon in hand, what's locked can also be broken open, as in the original
// with Alt. That's never what A offers by itself, only L1 gets there.
static bool add_bashing(const FlipTarget* target, FlipTarget* bashing)
{
    if (!flip_in_combat() || !flip_lock_bars(target->obj)) {
        return false;
    }

    *bashing = *target;
    bashing->verb = FLIP_VERB_BASH;
    return true;
}

// ----- Looking around -----

// The nearest tile that leads to another place. A wide stair has many.
static bool find_exit(FlipTarget* target)
{
    int64_t here = flip_place_of(flip_hero());
    int64_t x = LOCATION_GET_X(here);
    int64_t y = LOCATION_GET_Y(here);
    JumpPoint jump;
    int nearest = FLIP_NEAR_STILL + 1;
    int dx;
    int dy;

    for (dy = -FLIP_NEAR_STILL; dy <= FLIP_NEAR_STILL; dy++) {
        for (dx = -FLIP_NEAR_STILL; dx <= FLIP_NEAR_STILL; dx++) {
            int distance = SDL_max(SDL_abs(dx), SDL_abs(dy));

            if (distance > 0
                && distance < nearest
                && x + dx >= 0
                && y + dy >= 0
                && jumppoint_get(LOCATION_MAKE(x + dx, y + dy), &jump)) {
                nearest = distance;
                target->loc = jump.loc;
            }
        }
    }

    if (nearest > FLIP_NEAR_STILL) {
        return false;
    }

    target->obj = OBJ_HANDLE_NULL;
    target->verb = FLIP_VERB_ENTER;
    target->enemy = false;
    target->seen = true;
    target->buried = false;
    target->distance = nearest;
    target->name[0] = '\0';
    return true;
}

// Two doors side by side in the same wall. That's how the game's double doors are
// made. Doors around a corner, or one behind the other, are two.
static bool is_pair(const FlipTarget* a, const FlipTarget* b)
{
    tig_art_id_t first = obj_field_int32_get(a->obj, OBJ_F_CURRENT_AID);
    tig_art_id_t second = obj_field_int32_get(b->obj, OBJ_F_CURRENT_AID);
    int rotation = tig_art_id_rotation_get(first);
    int64_t dx = LOCATION_GET_X(a->loc) - LOCATION_GET_X(b->loc);
    int64_t dy = LOCATION_GET_Y(a->loc) - LOCATION_GET_Y(b->loc);

    if (tig_art_portal_id_type_get(first) != TIG_ART_PORTAL_TYPE_DOOR
        || tig_art_portal_id_type_get(second) != TIG_ART_PORTAL_TYPE_DOOR
        || rotation != tig_art_id_rotation_get(second)) {
        return false;
    }

    // Rotations 1 and 5 look along x, so their walls run along y.
    return rotation % 4 == 1
        ? dx == 0 && (dy == 1 || dy == -1)
        : dy == 0 && (dx == 1 || dx == -1);
}

// Whether there's room on both sides of this half. A barrel or a post often stands
// behind one of them.
static bool leads_through(const FlipTarget* door)
{
    int rotation = tig_art_id_rotation_get(obj_field_int32_get(door->obj, OBJ_F_CURRENT_AID));
    int64_t beyond;

    return location_in_dir(door->loc, rotation, &beyond)
        && flip_can_step(door->loc, rotation)
        && flip_can_step(beyond, (rotation + 4) % 8);
}

// An open half says more than a shut one, and one that leads through is more
// use than one that doesn't.
static bool is_better_half(const FlipTarget* half, const FlipTarget* other)
{
    if (half->verb != other->verb) {
        return half->verb == FLIP_VERB_CLOSE;
    }

    return leads_through(half) && !leads_through(other);
}

// A double door is two doors to the engine, and one to everybody else. It's
// open as soon as one half is, so nobody is asked to open the other.
static bool is_other_half(FlipTarget* targets, int count, const FlipTarget* door)
{
    int index;

    if (obj_field_int32_get(door->obj, OBJ_F_TYPE) != OBJ_TYPE_PORTAL) {
        return false;
    }

    for (index = 0; index < count; index++) {
        FlipTarget* other = &(targets[index]);

        if (obj_field_int32_get(other->obj, OBJ_F_TYPE) == OBJ_TYPE_PORTAL
            && is_pair(other, door)) {
            if (is_better_half(door, other)) {
                *other = *door;
            }
            return true;
        }
    }

    return false;
}

int flip_look_around(FlipTarget* targets)
{
    static FlipThing things[FLIP_MAX_THINGS];
    int around = flip_things_around(things, FLIP_MAX_THINGS);
    int count = 0;
    int described;
    int index;

    // Whoever is dead has nothing left to do.
    if (critter_is_dead(flip_hero())) {
        return 0;
    }

    for (index = 0; index < around; index++) {
        if (describe(&(things[index]), &(targets[count])) && !is_other_half(targets, count, &(targets[count]))) {
            count++;
        }
    }

    described = count;
    for (index = 0; index < described && count < FLIP_MAX_TARGETS - 1; index++) {
        count += add_bashing(&(targets[index]), &(targets[count]));
    }

    if (find_exit(&(targets[count]))) {
        count++;
    }

    return count;
}

bool flip_is_same_door(const FlipTarget* target)
{
    return target->obj != OBJ_HANDLE_NULL
        && obj_field_int32_get(target->obj, OBJ_F_TYPE) == OBJ_TYPE_PORTAL
        && verb_for_portal(target->obj) == target->verb;
}
