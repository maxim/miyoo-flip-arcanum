#include "flip/probe_standing.h"

#include <inttypes.h>
#include <string.h>

#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/half.h"
#include "flip/step.h"
#include "flip/things.h"
#include "flip/walk.h"
#include "game/anim.h"
#include "game/anim_private.h"
#include "game/critter.h"
#include "game/gamelib.h"
#include "game/item.h"
#include "game/light.h"
#include "game/location.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/tile.h"

static bool is_used(const AnimRunInfo* run_info)
{
    return (run_info->flags & 0x01) != 0;
}

static void write_doings(FILE* stream, int64_t hero)
{
    int index;

    fprintf(stream, "does=");
    for (index = 0; index < ANIM_RUN_INFO_COUNT; index++) {
        AnimRunInfo* run_info = &anim_run_info[index];

        if (is_used(run_info) && run_info->anim_obj == hero && run_info->goals[0].type != AG_ANIM_FIDGET
            && !anim_goal_nodes[run_info->goals[0].type]->concurrent) {
            fprintf(stream, "%s,", anim_goal_names[run_info->goals[0].type]);
        }
    }
}

static int count_walkers(int64_t hero)
{
    int count = 0;
    int index;

    for (index = 0; index < ANIM_RUN_INFO_COUNT; index++) {
        count += is_used(&anim_run_info[index]) && anim_run_info[index].anim_obj != hero
            && (anim_run_info[index].path.flags & 0x01) == 0;
    }

    return count;
}

// As `anim_goal_pending_active_goals_count` counts them.
static int count_goals(void)
{
    int count = 0;
    int index;
    int goal;

    for (index = 0; index < ANIM_RUN_INFO_COUNT; index++) {
        for (goal = 0; is_used(&anim_run_info[index]) && goal <= anim_run_info[index].current_goal; goal++) {
            const AnimGoalNode* node = anim_goal_nodes[anim_run_info[index].goals[goal].type];

            count += node->priority_level >= 2 && !node->concurrent;
        }
    }

    return count;
}

static int count_others(int64_t hero)
{
    ObjectList critters;
    ObjectNode* node;
    int count = 0;

    object_list_location(flip_place_of(hero), OBJ_TM_CRITTER, &critters);
    for (node = critters.head; node != NULL; node = node->next) {
        count += node->obj != hero && !critter_is_dead(node->obj);
    }
    object_list_destroy(&critters);

    return count;
}

// ----- THE RULE of half.h, in every frame -----

// How much longer than the straight way to the next tile it may be over the hero's place. The
// engine's last picture of a step may lead a few pixels too far.
#define ASTRAY 20.0f

static int broken;
static int beside;
static char broken_by[160];

// At which pace the last step went on after the stick was let go.
static float last_pace;

static void breaks_rule(int64_t hero, const char* what)
{
    int64_t here = flip_place_of(hero);

    broken++;
    snprintf(broken_by, sizeof(broken_by), "%s, at %" PRId64 ",%" PRId64 " and %d,%d", what,
        LOCATION_GET_X(here), LOCATION_GET_Y(here),
        obj_field_int32_get(hero, OBJ_F_OFFSET_X), obj_field_int32_get(hero, OBJ_F_OFFSET_Y));
    tig_debug_printf("The rule is broken: %s\n", broken_by);
}

static bool stands_well(int64_t hero)
{
    int anim = tig_art_id_anim_get(obj_field_int32_get(hero, OBJ_F_CURRENT_AID));

    return obj_field_int32_get(hero, OBJ_F_OFFSET_X) == 0 && obj_field_int32_get(hero, OBJ_F_OFFSET_Y) == 0
        && anim != TIG_ART_ANIM_WALK && anim != TIG_ART_ANIM_RUN;
}

// Between the middles of two tiles, and not beside that way or beyond it. Straight ways also
// cross the corner of a third one.
static bool is_between(int64_t hero, int64_t start, int64_t end)
{
    SDL_Point a = flip_map_point(start);
    SDL_Point b = flip_map_point(end);
    SDL_Point now = flip_engine_point_of(hero);
    float before = flip_ground_distance((float)(now.x - a.x), (float)(now.y - a.y));
    float after = flip_ground_distance((float)(b.x - now.x), (float)(b.y - now.y));

    return before + after <= flip_ground_distance((float)(b.x - a.x), (float)(b.y - a.y)) + ASTRAY;
}

static bool is_walk(const AnimRunInfo* run_info)
{
    return run_info->goals[0].type == AG_MOVE_TO_TILE || run_info->goals[0].type == AG_RUN_TO_TILE;
}

static void watch_pace(int64_t hero)
{
    int index;

    if (flip_walk_pace() == 1.0f || !flip_step_is_on(hero)) {
        return;
    }

    for (index = 0; index < ANIM_RUN_INFO_COUNT; index++) {
        AnimRunInfo* run_info = &anim_run_info[index];

        if (is_used(run_info) && run_info->anim_obj == hero && !is_walk(run_info)) {
            beside++;
            if (flip_pace(run_info, 100) != 100) {
                breaks_rule(hero, anim_goal_names[run_info->goals[0].type]);
            }
        }
    }
}

int64_t flip_probe_goal(int64_t hero)
{
    int index;

    for (index = 0; index < ANIM_RUN_INFO_COUNT; index++) {
        if (is_used(&anim_run_info[index]) && anim_run_info[index].anim_obj == hero && is_walk(&anim_run_info[index])) {
            return anim_run_info[index].goals[0].params[AGDATA_TARGET_TILE].loc;
        }
    }

    return flip_place_of(hero);
}

void flip_probe_watch(void)
{
    // Where they stood, and where the engine's walk led to at last.
    static int64_t began_on;
    static int64_t leads_to;
    int64_t hero = flip_hero();
    int64_t next;

    if (hero != OBJ_HANDLE_NULL) {
        watch_pace(hero);
        last_pace = flip_walk_is_ending() ? flip_walk_pace() : last_pace;
    }

    // What the engine does now, and what the picture still belongs to.
    if (hero == OBJ_HANDLE_NULL || !flip_half_is_on()) {
        began_on = 0;
        leads_to = 0;
        return;
    }

    if (began_on == 0) {
        began_on = flip_place_of(hero);
    }

    next = flip_step_place(hero);
    if (!flip_step_is_on(hero)) {
        bool is_there = flip_place_of(hero) == began_on || flip_place_of(hero) == leads_to;

        if (!flip_is_busy(hero) && !(is_there && stands_well(hero))) {
            breaks_rule(hero, "the hero doesn't stand on one of the two tiles");
        } else if (!flip_is_busy(hero)) {
            // In one long frame, one half may end and the next one begin.
            began_on = flip_place_of(hero);
        }
    } else if (location_dist(began_on, next) > 1) {
        breaks_rule(hero, "the walk doesn't lead to a tile beside theirs");
    } else if (!is_between(hero, began_on, next)) {
        breaks_rule(hero, "the hero isn't on the way between two tiles");
    } else {
        leads_to = next;
    }
}

// ----- Answers -----

// Whoever arrives on a tile sets off what's there. One that's still armed under somebody who
// stands means that they never arrived.
static int count_traps(int64_t hero)
{
    ObjectList traps;
    ObjectNode* node;
    int count = 0;

    object_list_location(flip_place_of(hero), OBJ_TM_TRAP, &traps);
    for (node = traps.head; node != NULL; node = node->next) {
        count++;
    }
    object_list_destroy(&traps);

    return count;
}

static void write_standing(FILE* stream, int64_t hero)
{
    SDL_Point engines = flip_engine_point_of(hero);
    SDL_Point picture = flip_map_point_of(hero);
    int64_t here = flip_place_of(hero);
    tig_art_id_t art_id = obj_field_int32_get(hero, OBJ_F_CURRENT_AID);
    int anim = tig_art_id_anim_get(art_id);

    fprintf(stream, "at=%" PRId64 ",%" PRId64 " free=%d others=%d offset=%d,%d half=%d:%d,%d off=%d,%d may=%d looks=%d light=%d legs=%d held=%d armed=%d pack=%d ",
        LOCATION_GET_X(here), LOCATION_GET_Y(here), !tile_is_blocking(here, false), count_others(hero),
        obj_field_int32_get(hero, OBJ_F_OFFSET_X), obj_field_int32_get(hero, OBJ_F_OFFSET_Y),
        flip_half_towards(), picture.x - engines.x, picture.y - engines.y,
        flip_glide_offset(hero).x, flip_glide_offset(hero).y, flip_half_is_allowed(), tig_art_id_rotation_get(art_id), light_obj_grayscale_get(hero),
        anim == TIG_ART_ANIM_RUN ? 2 : anim == TIG_ART_ANIM_WALK || anim == TIG_ART_ANIM_STEALTH_WALK,
        (obj_field_int32_get(hero, OBJ_F_SPELL_FLAGS) & OSF_ENTANGLED) != 0, count_traps(hero),
        obj_field_int32_get(hero, OBJ_F_CRITTER_INVENTORY_NUM));
    write_doings(stream, hero);
    fprintf(stream, "\npeople=%d goals=%d/%d beside=%d pace=%.2f ahead=%.2f broken=%d %s\n", count_walkers(hero), animNumActiveGoals, count_goals(), beside, last_pace, flip_walk_ahead(), broken, broken_by);
}

bool flip_probe_standing(const char* line, FILE* stream)
{
    int64_t hero = flip_hero();

    if (hero == OBJ_HANDLE_NULL) {
        return false;
    }

    if (strcmp(line, "standing") == 0) {
        write_standing(stream, hero);
    } else if (strcmp(line, "relight") == 0) {
        obj_field_int32_set(hero, OBJ_F_RENDER_FLAGS, obj_field_int32_get(hero, OBJ_F_RENDER_FLAGS) & ~ORF_02000000);
        gamelib_invalidate_rect(NULL);
        fprintf(stream, "ok\n");
    } else if (strcmp(line, "vulnerable") == 0) {
        obj_field_int32_set(hero, OBJ_F_FLAGS, obj_field_int32_get(hero, OBJ_F_FLAGS) & ~OF_INVULNERABLE);
        fprintf(stream, "ok\n");
    } else {
        return false;
    }

    return true;
}
