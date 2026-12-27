#include "flip/weapons.h"

#include <stdio.h>

#include "flip/fight.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/things.h"
#include "game/combat.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/reload.h"
#include "game/rt_budget.h"

#define MAX_WEAPONS 32

// The gun that's being loaded, shot after shot.
static int64_t filling;

static int by_handle(const void* a, const void* b)
{
    const int64_t* first = a;
    const int64_t* second = b;

    return *first < *second ? -1 : *first > *second;
}

// Always in the same order, wherever they are in the pack.
static int find_weapons(int64_t* weapons)
{
    int64_t hero = flip_hero();
    int64_t held = item_wield_get(hero, ITEM_INV_LOC_WEAPON);
    int item_count = obj_field_int32_get(hero, OBJ_F_CRITTER_INVENTORY_NUM);
    int count = 0;
    int index;

    for (index = 0; index < item_count && count < MAX_WEAPONS; index++) {
        int64_t item = obj_arrayfield_handle_get(hero, OBJ_F_CRITTER_INVENTORY_LIST_IDX, index);

        if (obj_field_int32_get(item, OBJ_F_TYPE) != OBJ_TYPE_WEAPON) {
            continue;
        }

        if (item == held || item_check_wield(item, ITEM_INV_LOC_WEAPON, hero) == ITEM_CANNOT_OK) {
            weapons[count++] = item;
        }
    }

    SDL_qsort(weapons, count, sizeof(*weapons), by_handle);
    return count;
}

static void tell(int64_t weapon)
{
    char name[64];
    char text[96];

    flip_thing_name(weapon, name, sizeof(name));
    snprintf(text, sizeof(text), "In hand: %s", name);
    flip_notice_add(flip_color_text, text);
}

// In turns, one shot for each press, as it costs action points. Otherwise it
// goes on until the gun is full: nobody wants to press six times for that.
static void reload(int64_t weapon)
{
    reload_command(flip_hero());
    filling = flip_in_combat() ? OBJ_HANDLE_NULL : weapon;
}

void flip_weapons_tick(void)
{
    int64_t hero = flip_hero();

    if (filling == OBJ_HANDLE_NULL || rt_budget_standing_action_pending(hero)) {
        return;
    }

    // Walking away, a fight, or another weapon ends it.
    if (flip_in_combat()
        || flip_is_busy(hero)
        || item_wield_get(hero, ITEM_INV_LOC_WEAPON) != filling
        || !reload_can_load_quiet(hero, filling)
        || !reload_command(hero)) {
        filling = OBJ_HANDLE_NULL;
    }
}

void flip_weapons_reset(void)
{
    filling = OBJ_HANDLE_NULL;
}

static int64_t held_weapon(void)
{
    return item_wield_get(flip_hero(), ITEM_INV_LOC_WEAPON);
}

bool flip_weapon_loads_by_hand(void)
{
    int64_t held = held_weapon();

    return held != OBJ_HANDLE_NULL
        && obj_field_int32_get(held, OBJ_F_TYPE) == OBJ_TYPE_WEAPON
        && reload_display_capacity(held) > 0;
}

int64_t flip_weapon_after(void)
{
    int64_t weapons[MAX_WEAPONS];
    int64_t held = held_weapon();
    int count = find_weapons(weapons);
    int index;

    for (index = 0; index < count && weapons[index] != held; index++) {
    }

    // With empty hands, `index` is `count` and the first one is next.
    index = index >= count ? 0 : (index + 1) % count;
    return count == 0 || weapons[index] == held ? OBJ_HANDLE_NULL : weapons[index];
}

static bool is_someone_elses_turn(void)
{
    return flip_fight_is_on() && !flip_fight_is_our_turn();
}

void flip_next_weapon(void)
{
    int64_t next = flip_weapon_after();

    if (is_someone_elses_turn()) {
        return;
    }

    filling = OBJ_HANDLE_NULL;
    if (next == OBJ_HANDLE_NULL) {
        flip_notice_add(flip_color_muted, "No other weapon");
        return;
    }

    // It says why itself if it can't be paid for.
    if (item_wield_set(next, ITEM_INV_LOC_WEAPON)) {
        tell(next);
    }
}

// Never anything but loading, so a press too many costs nothing.
static void load(int64_t gun)
{
    bool is_full = reload_loaded_get(gun) >= reload_display_capacity(gun);

    if (filling == gun || rt_budget_standing_action_pending(flip_hero())) {
        flip_notice_add(flip_color_muted, "Still loading");
    } else if (!reload_has_work(flip_hero())) {
        flip_notice_add(is_full ? flip_color_text : flip_color_poor, is_full ? "It's loaded" : "No ammunition for it");
    } else if (flip_fight_is_on() && flip_fight_points() == 0) {
        flip_notice_add(flip_color_gold, "Not enough AP");
    } else {
        reload(gun);
    }
}

void flip_weapon_tap(void)
{
    if (!flip_weapon_loads_by_hand()) {
        flip_next_weapon();
    } else if (!is_someone_elses_turn()) {
        load(held_weapon());
    }
}
