#include "flip/locks.h"

#include "flip/things.h"
#include "game/ai.h"
#include "game/combat.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/skill.h"
#include "game/target.h"
#include "ui/intgame.h"
#include "ui/item_ui.h"

static bool is_door(int64_t obj)
{
    return obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_PORTAL;
}

static bool has_flag(int64_t obj, unsigned int door_flag, unsigned int chest_flag)
{
    bool door = is_door(obj);
    int flags = obj_field_int32_get(obj, door ? OBJ_F_PORTAL_FLAGS : OBJ_F_CONTAINER_FLAGS);

    return ((unsigned int)flags & (door ? door_flag : chest_flag)) != 0;
}

// Nobody is locked in, unless the game says so.
static bool lets_out(int64_t obj)
{
    return is_door(obj)
        && (obj_field_int32_get(obj, OBJ_F_PORTAL_FLAGS) & OPF_ALWAYS_LOCKED) == 0
        && ai_is_indoor_to_outdoor_transition(obj, object_rot(flip_hero(), obj));
}

bool flip_lock_bars(int64_t obj)
{
    int key;

    if (obj == OBJ_HANDLE_NULL || !object_is_lockable(obj) || !object_locked_get(obj)) {
        return false;
    }

    key = obj_field_int32_get(obj, is_door(obj) ? OBJ_F_PORTAL_KEY_ID : OBJ_F_CONTAINER_KEY_ID);
    return !item_party_has_key(flip_hero(), key) && !lets_out(obj);
}

// These two keep it shut whether it's locked or not.
static const char* stronger_trouble(int64_t obj)
{
    if (object_is_busted(obj)) {
        return "";
    }
    if (has_flag(obj, OPF_JAMMED, OCOF_JAMMED)) {
        return "Jammed";
    }

    return has_flag(obj, OPF_MAGICALLY_HELD, OCOF_MAGICALLY_HELD) ? "Held by magic" : "";
}

static bool knows_locks(void)
{
    return tech_skill_points_get(flip_hero(), TECH_SKILL_PICK_LOCKS) > 0;
}

const char* flip_lock_trouble(int64_t obj)
{
    const char* trouble;

    if (obj == OBJ_HANDLE_NULL || !object_is_lockable(obj)) {
        return "";
    }

    trouble = stronger_trouble(obj);
    if (trouble[0] != '\0' || !flip_lock_bars(obj)) {
        return trouble;
    }

    // The hero could do it, but not with bare hands.
    return knows_locks() && flip_lockpicks() == OBJ_HANDLE_NULL ? "Locked. No lockpicks" : "Locked";
}

bool flip_is_lockpick(int64_t item)
{
    return obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_GENERIC
        && (obj_field_int32_get(item, OBJ_F_GENERIC_FLAGS) & OGF_IS_LOCKPICK) != 0;
}

int64_t flip_lockpicks(void)
{
    int64_t hero = flip_hero();
    int count = obj_field_int32_get(hero, OBJ_F_CRITTER_INVENTORY_NUM);
    int64_t best = OBJ_HANDLE_NULL;
    int most = 0;
    int index;

    for (index = 0; index < count; index++) {
        int64_t item = obj_arrayfield_handle_get(hero, OBJ_F_CRITTER_INVENTORY_LIST_IDX, index);
        int bonus;

        if (!flip_is_lockpick(item)) {
            continue;
        }

        bonus = obj_field_int32_get(item, OBJ_F_GENERIC_USAGE_BONUS);
        if (best == OBJ_HANDLE_NULL || bonus > most) {
            best = item;
            most = bonus;
        }
    }

    return best;
}

bool flip_lock_can_be_picked(int64_t obj)
{
    return flip_lock_bars(obj)
        && stronger_trouble(obj)[0] == '\0'
        && flip_lockpicks() != OBJ_HANDLE_NULL;
}

int flip_lock_price(void)
{
    return combat_use_item_cost(flip_hero(), flip_lockpicks());
}

void flip_lock_pick(int64_t obj)
{
    TargetDescriptor descriptor;

    item_ui_activate(flip_hero(), flip_lockpicks());
    if (intgame_mode_get() != INTGAME_MODE_ITEM) {
        return;
    }

    target_descriptor_set_obj(&descriptor, obj);
    item_ui_apply(&descriptor);
    if (intgame_mode_get() == INTGAME_MODE_ITEM) {
        item_ui_deactivate();
    }
}
