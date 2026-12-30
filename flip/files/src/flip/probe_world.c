#include "flip/probe_world.h"

#include <inttypes.h>
#include <string.h>

#include "flip/aim.h"
#include "flip/camera.h"
#include "flip/fight.h"
#include "flip/fightlog.h"
#include "flip/flip.h"
#include "flip/glide.h"
#include "flip/half.h"
#include "flip/seeing.h"
#include "flip/stall.h"
#include "flip/step.h"
#include "flip/story.h"
#include "flip/strip.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/view.h"
#include "flip/walk.h"
#include "flip/weapons.h"
#include "game/ai.h"
#include "game/anim.h"
#include "game/area.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/effect.h"
#include "game/feature.h"
#include "game/item.h"
#include "game/location.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/proto.h"
#include "game/reload.h"
#include "game/rt_budget.h"
#include "game/script.h"
#include "game/sector.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/tile.h"
#include "game/trap.h"
#include "ui/item_ui.h"
#include "ui/skill_ui.h"
#include "ui/spell_ui.h"

// ----- What there is -----

static void write_hero(FILE* stream)
{
    int64_t hero = flip_hero();
    int64_t weapon = item_wield_get(hero, ITEM_INV_LOC_WEAPON);
    int64_t loc = flip_place_of(hero);
    int64_t end = flip_step_place(hero);
    SDL_FPoint feet = flip_view_to_screen(flip_feet_of(hero).x, flip_feet_of(hero).y);
    char name[64] = "nothing";

    if (weapon != OBJ_HANDLE_NULL) {
        flip_thing_name(weapon, name, sizeof(name));
    }

    // `to` is where the step ends: on the way the hero may cross the corner of
    // another tile.
    fprintf(stream, "at=%" PRId64 ",%" PRId64 " to=%" PRId64 ",%" PRId64 " screen=%.0f,%.0f\n",
        LOCATION_GET_X(loc), LOCATION_GET_Y(loc), LOCATION_GET_X(end), LOCATION_GET_Y(end), feet.x, feet.y);
    fprintf(stream, "health=%d/%d fatigue=%d/%d weapon=%s\n",
        object_hp_current(hero), object_hp_max(hero),
        critter_fatigue_current(hero), critter_fatigue_max(hero), name);
    fprintf(stream, "combat=%d turns=%d ours=%d points=%d/%d step=%d reach=%d\n",
        combat_critter_is_combat_mode_active(hero),
        flip_fight_is_on(), flip_fight_is_our_turn(),
        flip_fight_points(), flip_fight_points_at_start(),
        flip_fight_step_cost(), flip_fight_reach_count());
    fprintf(stream, "walking=%d busy=%d waiting=%d away=%d prone=%d sneaking=%d part=%s\n",
        flip_is_walking(), flip_is_busy(hero), flip_target_is_waiting(),
        flip_camera_is_away(), critter_is_prone(hero), critter_is_concealed(hero),
        flip_fight_part_name(flip_fight_part()));
    fprintf(stream, "half=%d drawn=%.0f,%.0f\n",
        flip_half_towards(), flip_glide_place().x, flip_glide_place().y);
}

static void write_target(FILE* stream, const FlipTarget* target)
{
    bool shown = target->obj == OBJ_HANDLE_NULL || flip_is_on_screen(flip_feet_of(target->obj));

    fprintf(stream, "%s %s distance=%d enemy=%d shown=%d at=%" PRId64 ",%" PRId64 " obj=%" PRIx64 "\n",
        flip_verb_name(target->verb), target->name, target->distance, target->enemy, shown,
        LOCATION_GET_X(target->loc), LOCATION_GET_Y(target->loc), target->obj);
}

static void write_prompt(FILE* stream)
{
    const FlipTarget* target = flip_target();
    char text[256];

    flip_strip_text(text, sizeof(text));
    fprintf(stream, "prompt=%s\n", text);
    flip_strip_tags_text(text, sizeof(text));
    fprintf(stream, "%s\n", text);
    if (target == NULL) {
        fprintf(stream, "nothing\n");
        return;
    }

    write_target(stream, target);
    if (target->obj != OBJ_HANDLE_NULL && flip_is_critter(target->obj)) {
        fprintf(stream, "health=%d/%d dead=%d\n",
            object_hp_current(target->obj), object_hp_max(target->obj), critter_is_dead(target->obj));
    }
}

static void write_targets(FILE* stream)
{
    const FlipTarget* target;
    int index;

    for (index = 0; (target = flip_target_at(index)) != NULL; index++) {
        write_target(stream, target);
    }
}

// What's in the way around the hero: one line for each direction.
static void write_ways(FILE* stream)
{
    int64_t here = flip_place_of(flip_hero());
    int direction;

    for (direction = 0; direction < 8; direction++) {
        ObjectList objects;
        ObjectNode* node;
        int64_t next;

        if (!location_in_dir(here, direction, &next)) {
            continue;
        }

        fprintf(stream, "%d %s", direction, flip_can_step(here, direction) ? "free" : "blocked");
        fprintf(stream, "%s", tile_is_blocking(next, false) ? " ground" : "");
        object_list_location(next, OBJ_TM_ALL, &objects);
        for (node = objects.head; node != NULL; node = node->next) {
            char name[64];

            flip_thing_name(node->obj, name, sizeof(name));
            fprintf(stream, " [%s type=%d flags=%x]", name,
                obj_field_int32_get(node->obj, OBJ_F_TYPE), obj_field_int32_get(node->obj, OBJ_F_FLAGS));
        }
        object_list_destroy(&objects);
        fprintf(stream, "\n");
    }
}

static void write_friends(FILE* stream)
{
    ObjectList followers;
    ObjectNode* node;

    object_list_all_followers(flip_hero(), &followers);
    for (node = followers.head; node != NULL; node = node->next) {
        int64_t loc = flip_place_of(node->obj);
        char name[64];

        flip_thing_name(node->obj, name, sizeof(name));
        fprintf(stream, "%s at=%" PRId64 ",%" PRId64 " health=%d/%d fatigue=%d/%d busy=%d combat=%d obj=%" PRIx64 "\n",
            name, LOCATION_GET_X(loc), LOCATION_GET_Y(loc),
            object_hp_current(node->obj), object_hp_max(node->obj),
            critter_fatigue_current(node->obj), critter_fatigue_max(node->obj),
            flip_is_busy(node->obj), combat_critter_is_combat_mode_active(node->obj), node->obj);
    }
    object_list_destroy(&followers);
}

static void write_effects(FILE* stream, int64_t obj, int effect)
{
    char name[64];

    flip_thing_name(obj, name, sizeof(name));
    fprintf(stream, "%s effects=%d dexterity=%d/%d\n", name, effect_count_effects_of_type(obj, effect),
        stat_level_get(obj, STAT_DEXTERITY), stat_base_get(obj, STAT_DEXTERITY));
}

// How often each of the party has this effect, by its number in rules/effect.mes.
static void write_party_effects(FILE* stream, int effect)
{
    ObjectList followers;
    ObjectNode* node;

    write_effects(stream, flip_hero(), effect);
    object_list_all_followers(flip_hero(), &followers);
    for (node = followers.head; node != NULL; node = node->next) {
        write_effects(stream, node->obj, effect);
    }
    object_list_destroy(&followers);
}

static void write_areas(FILE* stream)
{
    int area;

    for (area = 0; area < area_count(); area++) {
        int64_t loc = area_get_location(area);
        const char* name = area_get_name(area);

        fprintf(stream, "%d %" PRId64 " %" PRId64 " %s\n", area,
            LOCATION_GET_X(loc), LOCATION_GET_Y(loc), name != NULL ? name : "");
    }
}

#define NEAR_SECTORS 20

// A step into one of these, and the world map can't be opened any more.
static void write_blocked(FILE* stream)
{
    int64_t here = sector_id_from_loc(obj_field_int64_get(flip_hero(), OBJ_F_LOCATION));
    int dx;
    int dy;

    for (dy = -NEAR_SECTORS; dy <= NEAR_SECTORS; dy++) {
        for (dx = -NEAR_SECTORS; dx <= NEAR_SECTORS; dx++) {
            int64_t x = SECTOR_X(here) + dx;
            int64_t y = SECTOR_Y(here) + dy;

            if (sector_is_blocked(SECTOR_MAKE(x, y))) {
                fprintf(stream, "%" PRId64 " %" PRId64 "\n", x * 64 + 32, y * 64 + 32);
            }
        }
    }
}

static void write_log(FILE* stream)
{
    char text[1024];

    flip_fightlog_text(text, sizeof(text));
    fprintf(stream, "%s\n", text);
}

// ----- Making something happen -----

static bool create(int description, int64_t loc, int64_t* obj)
{
    return proto_is_valid(description)
        && object_create(proto_get_by_description(description), loc, obj);
}

static void spawn(FILE* stream, const char* text)
{
    int64_t here = flip_place_of(flip_hero());
    int64_t obj;
    int description;
    int dx;
    int dy;
    char wish[16] = "";

    if (sscanf(text, "%d %d %d %15s", &description, &dx, &dy, wish) < 3
        || !create(description, LOCATION_MAKE(LOCATION_GET_X(here) + dx, LOCATION_GET_Y(here) + dy), &obj)) {
        fprintf(stream, "can't\n");
        return;
    }

    if (strcmp(wish, "fight") == 0) {
        ai_attack(obj, flip_hero(), LOUDNESS_LOUD, 0);
    } else if (strcmp(wish, "ours") == 0) {
        critter_follow(obj, flip_hero(), true);
    } else if (strcmp(wish, "dead") == 0) {
        critter_kill(obj);
    }
    fprintf(stream, "obj=%" PRIx64 "\n", obj);
}

// What the hero can't act with. "off" ends what lasts, such as being paralysed.
static void trouble_hero(FILE* stream, const char* kind)
{
    int64_t hero = flip_hero();
    unsigned int flags = obj_field_int32_get(hero, OBJ_F_CRITTER_FLAGS);
    unsigned int spell_flags = obj_field_int32_get(hero, OBJ_F_SPELL_FLAGS);

    if (strcmp(kind, "stun") == 0) {
        // As a blow does it.
        flags |= anim_goal_animate_stunned(hero) ? OCF_STUNNED : 0;
        flags |= obj_field_int32_get(hero, OBJ_F_CRITTER_FLAGS);
    } else if (strcmp(kind, "paralyse") == 0) {
        flags |= OCF_PARALYZED;
    } else if (strcmp(kind, "stone") == 0) {
        spell_flags |= OSF_STONED;
    } else if (strcmp(kind, "down") == 0) {
        fprintf(stream, "%d\n", anim_goal_knockdown(hero));
        return;
    } else if (strcmp(kind, "dead") == 0) {
        critter_kill(hero);
        fprintf(stream, "ok\n");
        return;
    } else {
        flags &= ~(OCF_PARALYZED | OCF_STUNNED);
        spell_flags &= ~OSF_STONED;
    }

    obj_field_int32_set(hero, OBJ_F_CRITTER_FLAGS, flags);
    obj_field_int32_set(hero, OBJ_F_SPELL_FLAGS, spell_flags);
    fprintf(stream, "ok\n");
}

// As somebody else's that nobody has noticed, nor can.
static void hide_traps_at(int64_t loc)
{
    ObjectList traps;
    ObjectNode* node;

    object_list_location(loc, OBJ_TM_TRAP, &traps);
    for (node = traps.head; node != NULL; node = node->next) {
        object_flags_unset(node->obj, OF_TRAP_PC | OF_TRAP_SPOTTED);
        obj_field_int32_set(node->obj, OBJ_F_TRAP_DIFFICULTY, 1000);
    }
    object_list_destroy(&traps);
}

// A harmless one goes off like any other, and that's all.
static bool put_trap(int description, int kind, bool is_harmless, int64_t loc)
{
    int64_t item;
    Script script;

    if (!create(description, flip_place_of(flip_hero()), &item)) {
        return false;
    }

    if (kind != 0) {
        obj_arrayfield_script_get(item, OBJ_F_SCRIPTS_IDX, SAP_USE, &script);
        script.num = kind;
        if (is_harmless) {
            script.hdr.counters = 0; // how much it hurts, and its spell
        }
        obj_arrayfield_script_set(item, OBJ_F_SCRIPTS_IDX, SAP_USE, &script);
    }

    return trap_use_at_loc(flip_hero(), item, loc);
}

bool flip_probe_put_trap(int description, int kind, bool is_known, int64_t loc)
{
    bool ok = put_trap(description, kind, true, loc);

    if (!is_known) {
        hide_traps_at(loc);
    }
    return ok;
}

bool flip_probe_put_someone(int description, int64_t loc)
{
    int64_t obj;

    if (!create(description, loc, &obj)) {
        return false;
    }

    obj_field_int32_set(obj, OBJ_F_CRITTER_FLAGS, obj_field_int32_get(obj, OBJ_F_CRITTER_FLAGS) | OCF_PARALYZED);
    return true;
}

// A trap the hero has set, so they know of it.
static void set_trap(FILE* stream, const char* text)
{
    int64_t here = flip_place_of(flip_hero());
    int description;
    int dx;
    int dy;
    int kind = 0;

    if (sscanf(text, "%d %d %d %d", &description, &dx, &dy, &kind) < 3) {
        fprintf(stream, "can't\n");
        return;
    }

    here = LOCATION_MAKE(LOCATION_GET_X(here) + dx, LOCATION_GET_Y(here) + dy);
    fprintf(stream, put_trap(description, kind, false, here) ? "ok\n" : "can't\n");
    if (strstr(text, "hidden") != NULL) {
        hide_traps_at(here);
    }
}

// And whoever is caught in one is free.
static void remove_traps(FILE* stream)
{
    int64_t here = flip_place_of(flip_hero());
    int dx;
    int dy;

    for (dx = -4; dx <= 4; dx++) {
        for (dy = -4; dy <= 4; dy++) {
            ObjectList traps;
            ObjectNode* node;

            object_list_location(LOCATION_MAKE(LOCATION_GET_X(here) + dx, LOCATION_GET_Y(here) + dy), OBJ_TM_TRAP, &traps);
            for (node = traps.head; node != NULL; node = node->next) {
                object_destroy(node->obj);
            }
            object_list_destroy(&traps);
        }
    }
    obj_field_int32_set(flip_hero(), OBJ_F_SPELL_FLAGS, obj_field_int32_get(flip_hero(), OBJ_F_SPELL_FLAGS) & ~OSF_ENTANGLED);
    fprintf(stream, "ok\n");
}

// As if the hero had just been put somewhere else and the picture were still where it was, this
// many tiles up from them.
static void look_from(FILE* stream, int tiles)
{
    static FlipThing things[FLIP_MAX_THINGS];
    int64_t here = flip_place_of(flip_hero());

    location_origin_set(LOCATION_MAKE(LOCATION_GET_X(here) - tiles, LOCATION_GET_Y(here) - tiles));
    fprintf(stream, "around=%d\n", flip_things_around(things, FLIP_MAX_THINGS));
    location_origin_set(here);
}

static int64_t find_in_pack(int description)
{
    int64_t hero = flip_hero();
    int count = obj_field_int32_get(hero, OBJ_F_CRITTER_INVENTORY_NUM);
    int index;

    for (index = 0; index < count; index++) {
        int64_t item = obj_arrayfield_handle_get(hero, OBJ_F_CRITTER_INVENTORY_LIST_IDX, index);

        if (proto_get_description(item) == description) {
            return item;
        }
    }

    return OBJ_HANDLE_NULL;
}

// Starts what a panel or the inventory would.
static bool start(const char* line)
{
    int number;

    if (sscanf(line, "cast %d", &number) == 1) {
        spell_ui_activate(flip_hero(), number);
    } else if (sscanf(line, "skill %d", &number) == 1) {
        skill_ui_begin(flip_hero(), number);
    } else if (sscanf(line, "use %d", &number) == 1) {
        item_ui_activate(flip_hero(), find_in_pack(number));
    } else if (sscanf(line, "throw %d", &number) == 1) {
        flip_aim_throw(find_in_pack(number));
    } else {
        return false;
    }

    return true;
}

// Bullets are one item with a number, everything else is one item each.
static bool give_one(int description, int quantity)
{
    int64_t item;

    if (!create(description, flip_place_of(flip_hero()), &item)) {
        return false;
    }

    if (quantity > 1) {
        obj_field_int32_set(item, OBJ_F_AMMO_QUANTITY, quantity);
    }

    return item_transfer(item, flip_hero());
}

static bool is_ammo(int description)
{
    return proto_is_valid(description)
        && obj_field_int32_get(proto_get_by_description(description), OBJ_F_TYPE) == OBJ_TYPE_AMMO;
}

static void give(FILE* stream, const char* text)
{
    int description;
    int quantity = 1;
    bool given = true;

    if (sscanf(text, "%d %d", &description, &quantity) < 1) {
        fprintf(stream, "can't\n");
        return;
    }

    if (is_ammo(description)) {
        given = give_one(description, quantity);
    } else {
        for (; given && quantity > 0; quantity--) {
            given = give_one(description, 1);
        }
    }

    fprintf(stream, given ? "ok\n" : "can't\n");
}

// So that the ready-made characters can do what the test is about.
static void set_stat(FILE* stream, const char* text)
{
    int stat;
    int value;

    if (sscanf(text, "%d %d", &stat, &value) == 2 && stat >= 0 && stat < STAT_COUNT) {
        fprintf(stream, "%d\n", stat_base_set(flip_hero(), stat, value));
    } else {
        fprintf(stream, "can't\n");
    }
}

static void tell_carried(FILE* stream, int description)
{
    int64_t hero = flip_hero();
    int64_t item = find_in_pack(description);
    int size = obj_field_int32_get(hero, OBJ_F_CRITTER_INVENTORY_NUM);
    char name[64] = "";
    int count = 0;
    int index;

    for (index = 0; index < size; index++) {
        count += proto_get_description(obj_arrayfield_handle_get(hero, OBJ_F_CRITTER_INVENTORY_LIST_IDX, index)) == description;
    }

    if (item != OBJ_HANDLE_NULL) {
        flip_thing_name(item, name, sizeof(name));
    }
    fprintf(stream, "count=%d name=%s\n", count, name);
}

static int64_t first_friend(void)
{
    int64_t hero = flip_hero();

    return obj_arrayfield_length_get(hero, OBJ_F_CRITTER_FOLLOWER_IDX) > 0
        ? obj_arrayfield_handle_get(hero, OBJ_F_CRITTER_FOLLOWER_IDX, 0)
        : OBJ_HANDLE_NULL;
}

// The first follower stands there, in whoever's way.
static void put_friend(FILE* stream, const char* text)
{
    int64_t here = flip_place_of(flip_hero());
    int64_t friend = first_friend();
    int dx;
    int dy;

    if (friend == OBJ_HANDLE_NULL || sscanf(text, "%d %d", &dx, &dy) != 2) {
        fprintf(stream, "can't\n");
        return;
    }

    anim_interrupt_all_goals_of_obj(friend, PRIORITY_HIGHEST, false, false);
    object_move_to(friend, LOCATION_MAKE(LOCATION_GET_X(here) + dx, LOCATION_GET_Y(here) + dy), 0, 0);
    fprintf(stream, "ok\n");
}

// Which rules the game is played with.
static void write_rules(FILE* stream)
{
    int64_t weapon = item_wield_get(flip_hero(), ITEM_INV_LOC_WEAPON);

    fprintf(stream, "loading=%d pacing=%d drawing=%d blasts=%d medicine=%d prowling=%d ",
        feature_enabled(FEATURE_FIREARM_RELOADING), rt_budget_active(), feature_enabled(FEATURE_WEAPON_SWAP_COST),
        feature_enabled(FEATURE_GRENADE_BLASTS), feature_enabled(FEATURE_RESTORATIVE_COST),
        feature_enabled(FEATURE_PROWL_IN_COMBAT_MASTER_ONLY));
    fprintf(stream, "by_hand=%d loaded=%d/%d\n", flip_weapon_loads_by_hand(),
        flip_weapon_loads_by_hand() ? reload_loaded_get(weapon) : 0, reload_display_capacity(weapon));
}

static void write_spell(FILE* stream, int spell)
{
    const MagicTechComponentList* parts = &(magictech_spells[spell].components[MAGICTECH_ACTION_BEGIN]);
    int index;

    for (index = 0; index < parts->cnt; index++) {
        const MagicTechComponentInfo* part = &(parts->entries[index]);

        if (part->type == MTC_DAMAGE) {
            fprintf(stream, "damage=%d-%d\n", part->data.damage.damage_min, part->data.damage.damage_max);
        }
    }
}

// How the game's rules mark every spell.
static void write_spells(FILE* stream)
{
    int spell;

    for (spell = 0; spell < MT_SPELL_COUNT; spell++) {
        unsigned int flags = magictech_spells[spell].flags;

        fprintf(stream, "%d %s friendly=%d aggressive=%d\n", spell, magictech_spell_name(spell),
            (flags & MAGICTECH_FRIENDLY) != 0, (flags & MAGICTECH_AGGRESSIVE) != 0);
    }
}

// The first follower strikes at the first enemy, but the blow never comes.
static void hang(FILE* stream)
{
    const FlipTarget* target;
    int index;

    for (index = 0; (target = flip_target_at(index)) != NULL && !target->enemy; index++) {
    }

    fprintf(stream,
        target != NULL && first_friend() != OBJ_HANDLE_NULL && flip_stall_cause(first_friend(), target->obj)
            ? "ok\n"
            : "can't\n");
}

// Everyone who could wander into a test, except for the party.
static void send_away(FILE* stream)
{
    int64_t here = flip_place_of(flip_hero());
    LocRect around = {
        .x1 = LOCATION_GET_X(here) - 40,
        .y1 = LOCATION_GET_Y(here) - 40,
        .x2 = LOCATION_GET_X(here) + 40,
        .y2 = LOCATION_GET_Y(here) + 40,
    };
    ObjectList people;
    ObjectNode* node;
    int count = 0;

    object_list_rect(&around, OBJ_TM_NPC, &people);
    for (node = people.head; node != NULL; node = node->next) {
        if (!flip_is_ours(node->obj)) {
            object_destroy(node->obj);
            count++;
        }
    }
    object_list_destroy(&people);
    fprintf(stream, "gone=%d\n", count);
}

// Whoever fights us stops, as if somebody had talked them out of it.
static void calm(FILE* stream)
{
    const FlipTarget* target;
    int count = 0;
    int index;

    for (index = 0; (target = flip_target_at(index)) != NULL; index++) {
        if (flip_is_enemy(target->obj)) {
            int flags = obj_field_int32_get(target->obj, OBJ_F_NPC_FLAGS);

            obj_field_int32_set(target->obj, OBJ_F_NPC_FLAGS, (flags & ~ONF_FIGHTING) | ONF_KOS_OVERRIDE);
            count++;
        }
    }
    fprintf(stream, "calm=%d\n", count);
}

// The weapon in the hero's hand pays this much for each spell.
static void store_fatigue(FILE* stream, int amount)
{
    int64_t weapon = item_wield_get(flip_hero(), ITEM_INV_LOC_WEAPON);

    if (weapon == OBJ_HANDLE_NULL) {
        fprintf(stream, "can't\n");
        return;
    }

    obj_field_int32_set(weapon, OBJ_F_ITEM_MANA_STORE, amount);
    fprintf(stream, "ok\n");
}

static void heal(int64_t obj)
{
    object_hp_damage_set(obj, 0);
    critter_fatigue_damage_set(obj, 0);
}

static void heal_followers(void)
{
    ObjectList followers;
    ObjectNode* node;

    object_list_all_followers(flip_hero(), &followers);
    for (node = followers.head; node != NULL; node = node->next) {
        heal(node->obj);
    }
    object_list_destroy(&followers);
}

static void hurt(FILE* stream, int damage)
{
    ObjectList followers;
    ObjectNode* node;

    object_hp_damage_set(flip_hero(), damage);
    object_list_all_followers(flip_hero(), &followers);
    for (node = followers.head; node != NULL; node = node->next) {
        object_hp_damage_set(node->obj, damage);
    }
    object_list_destroy(&followers);
    fprintf(stream, "ok\n");
}

// The door, window or chest that A is about.
static void lock(FILE* stream, bool locked)
{
    const FlipTarget* target = flip_target();
    int64_t obj = target != NULL ? target->obj : OBJ_HANDLE_NULL;

    // Plain chests never have a lock, unless they're told to. And a jammed one
    // counts as a new one.
    if (obj != OBJ_HANDLE_NULL && obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_CONTAINER) {
        obj_field_int32_set(obj, OBJ_F_CONTAINER_FLAGS,
            obj_field_int32_get(obj, OBJ_F_CONTAINER_FLAGS) & ~(OCOF_NEVER_LOCKED | OCOF_JAMMED));
    }

    if (obj == OBJ_HANDLE_NULL || object_locked_set(obj, locked) != locked) {
        fprintf(stream, "can't\n");
        return;
    }

    fprintf(stream, "ok\n");
}

// The dialogs and scripts know things by the number of their name.
static void write_story(FILE* stream, int64_t proto_obj)
{
    fprintf(stream, "needed=%d name=%d\n", flip_story_needs(proto_obj), obj_field_int32_get(proto_obj, OBJ_F_NAME));
}

// How well the hero can be seen, and who shines through what's in front of them.
static void write_seeing(FILE* stream)
{
    tig_color_t color;
    char name[64];
    int64_t obj;
    int index;

    int rings = 0;

    while (flip_mark(rings, &obj, &color)) {
        rings++;
    }

    fprintf(stream, "dark=%.2f lift=%.2f mark=%.2f rings=%d behind=",
        flip_darkness(), flip_lift(), flip_mark_strength(), rings);
    for (index = 0; (obj = flip_shines_through(index)) != OBJ_HANDLE_NULL; index++) {
        flip_thing_name(obj, name, sizeof(name));
        fprintf(stream, "%s%s", index > 0 ? "," : "", name);
    }
    fprintf(stream, "\n");
}

bool flip_probe_world(const char* line, FILE* stream)
{
    char text[128];

    if (flip_hero() == OBJ_HANDLE_NULL) {
        return false;
    }

    if (strcmp(line, "hero") == 0) {
        write_hero(stream);
    } else if (strcmp(line, "target") == 0) {
        write_prompt(stream);
    } else if (strcmp(line, "targets") == 0) {
        write_targets(stream);
    } else if (strcmp(line, "spells") == 0) {
        write_spells(stream);
    } else if (strcmp(line, "ways") == 0) {
        write_ways(stream);
    } else if (strcmp(line, "areas") == 0) {
        write_areas(stream);
    } else if (strcmp(line, "blocked") == 0) {
        write_blocked(stream);
    } else if (strcmp(line, "log") == 0) {
        write_log(stream);
    } else if (strcmp(line, "log-place") == 0) {
        flip_fightlog_place(text, sizeof(text));
        fprintf(stream, "%s\n", text);
    } else if (strncmp(line, "tire ", 5) == 0) {
        critter_fatigue_damage_set(flip_hero(), SDL_atoi(line + 5));
        fprintf(stream, "ok\n");
    } else if (strncmp(line, "story ", 6) == 0) {
        write_story(stream, proto_get_by_description(SDL_atoi(line + 6)));
    } else if (strncmp(line, "have ", 5) == 0) {
        tell_carried(stream, SDL_atoi(line + 5));
    } else if (strcmp(line, "seeing") == 0) {
        write_seeing(stream);
    } else if (strcmp(line, "rules") == 0) {
        write_rules(stream);
    } else if (strncmp(line, "spell ", 6) == 0) {
        write_spell(stream, SDL_clamp(SDL_atoi(line + 6), 0, SPELL_COUNT - 1));
    } else if (strcmp(line, "hang") == 0) {
        hang(stream);
    } else if (strcmp(line, "stall") == 0) {
        flip_stall_tell(stream);
    } else if (strcmp(line, "alone") == 0) {
        send_away(stream);
    } else if (strcmp(line, "calm") == 0) {
        calm(stream);
    } else if (strncmp(line, "store ", 6) == 0) {
        store_fatigue(stream, SDL_atoi(line + 6));
    } else if (strcmp(line, "heal") == 0) {
        heal(flip_hero());
        fprintf(stream, "ok\n");
    } else if (strcmp(line, "heal all") == 0) {
        heal(flip_hero());
        heal_followers();
        fprintf(stream, "ok\n");
    } else if (strncmp(line, "hurt ", 5) == 0) {
        hurt(stream, SDL_atoi(line + 5));
    } else if (strcmp(line, "lock") == 0) {
        lock(stream, true);
    } else if (strcmp(line, "unlock") == 0) {
        lock(stream, false);
    } else if (strncmp(line, "stat ", 5) == 0) {
        set_stat(stream, line + 5);
    } else if (strncmp(line, "spawn ", 6) == 0) {
        spawn(stream, line + 6);
    } else if (strcmp(line, "friends") == 0) {
        write_friends(stream);
    } else if (strncmp(line, "effects ", 8) == 0) {
        write_party_effects(stream, SDL_atoi(line + 8));
    } else if (strncmp(line, "friend ", 7) == 0) {
        put_friend(stream, line + 7);
    } else if (strncmp(line, "trouble ", 8) == 0) {
        trouble_hero(stream, line + 8);
    } else if (strcmp(line, "untrap") == 0) {
        remove_traps(stream);
    } else if (strncmp(line, "look-from ", 10) == 0) {
        look_from(stream, SDL_atoi(line + 10));
    } else if (strncmp(line, "trap ", 5) == 0) {
        set_trap(stream, line + 5);
    } else if (strncmp(line, "give ", 5) == 0) {
        give(stream, line + 5);
    } else if (start(line)) {
        fprintf(stream, "ok\n");
    } else {
        return false;
    }

    return true;
}
