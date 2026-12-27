#include "flip/action.h"

#include "flip/flip.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/player.h"
#include "game/spell.h"
#include "ui/hotkey_ui.h"
#include "ui/skill_ui.h"

// Favorites are what's on the original's ten hotkeys, so they're saved with the
// game, and the number keys start them too. An item that's on a hotkey has its
// place there instead of in the pack.

#define FIRST_LOCATION 2000

// Spells of a staff that left the pack. The engine clears its hotkeys, even if
// it only goes to the hand, which casting from it does.
typedef struct Left {
    int64_t item;
    int spell;
} Left;

static Left left[FLIP_MAX_FAVORITES];

// What a favorite item is for. The original's window puts weapons there too.
static FlipActionKind kind_for(int64_t item)
{
    if (flip_action_throws(item)) {
        return FLIP_ACTION_THROW;
    }

    return obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_WEAPON ? FLIP_ACTION_WEAPON : FLIP_ACTION_ITEM;
}

FlipAction flip_favorite_of(int64_t item)
{
    return flip_action_with(kind_for(item), item);
}

bool flip_favorite(int index, FlipAction* action)
{
    Hotkey* hotkey = hotkey_ui_slot_get(index);
    int64_t item = hotkey->item_obj.obj;

    *action = (FlipAction) { 0 };

    switch (hotkey->type) {
    case HOTKEY_SPELL:
        action->kind = FLIP_ACTION_SPELL;
        action->data = hotkey->data;
        return true;
    case HOTKEY_SKILL:
        action->kind = FLIP_ACTION_SKILL;
        action->data = hotkey->data;
        return true;
    case HOTKEY_ITEM:
    case HOTKEY_ITEM_SPELL:
        if (!object_ref_validate(&(hotkey->item_obj))) {
            return false;
        }
        item = hotkey->item_obj.obj;
        break;
    default:
        return false;
    }

    *action = flip_favorite_of(item);
    if (hotkey->type == HOTKEY_ITEM_SPELL) {
        action->kind = FLIP_ACTION_ITEM_SPELL;
        action->data = hotkey->data;
    }
    return true;
}

static int place_of(const FlipAction* action)
{
    int index;

    for (index = 0; index < FLIP_MAX_FAVORITES; index++) {
        FlipAction favorite;

        if (flip_favorite(index, &favorite) && flip_action_is_same(&favorite, action)) {
            return index;
        }
    }

    return -1;
}

static int free_place(void)
{
    int index;

    for (index = 0; index < FLIP_MAX_FAVORITES; index++) {
        if (hotkey_ui_slot_get(index)->type == HOTKEY_NONE) {
            return index;
        }
    }

    return -1;
}

bool flip_favorite_is(const FlipAction* action)
{
    return place_of(action) >= 0;
}

// The hero would have to put down what's worn or held.
static bool has_spare(const FlipAction* action)
{
    int64_t item = flip_action_item(action);

    return item != OBJ_HANDLE_NULL && !IS_WEAR_INV_LOC(item_inventory_location_get(item));
}

// Money and ammunition, which the original's hotkeys refuse too.
static bool is_stack(const FlipAction* action)
{
    int64_t item = flip_action_item(action);

    return item != OBJ_HANDLE_NULL && item_stack_fields_get(item, NULL) != -1;
}

bool flip_favorite_can_be(const FlipAction* action)
{
    switch (action->kind) {
    case FLIP_ACTION_SPELL:
    case FLIP_ACTION_ITEM_SPELL:
    case FLIP_ACTION_SKILL:
        return true;
    case FLIP_ACTION_ITEM:
    case FLIP_ACTION_THROW:
        return has_spare(action) && !is_stack(action);
    case FLIP_ACTION_WEAPON:
        // It leaves its hotkey when it's drawn, so it can only be taken off.
        return flip_favorite_is(action);
    default:
        return false;
    }
}

// ----- On and off -----

static void put_on(int index, HotkeyType type, int data, int art, int64_t item)
{
    Hotkey* hotkey = hotkey_ui_slot_get(index);

    hotkey_ui_clear_slot(hotkey);
    hotkey->type = type;
    hotkey->data = data;
    hotkey->count = -1;
    hotkey->info.art_num = art;
    tig_art_interface_id_create(art, 0, 0, 0, &(hotkey->art_id));
    if (item != OBJ_HANDLE_NULL) {
        object_ref_init(item, &(hotkey->item_obj));
    }
    intgame_hotkey_refresh(index);
}

static void add(int index, const FlipAction* action)
{
    int64_t item = flip_action_item(action);

    switch (action->kind) {
    case FLIP_ACTION_SPELL:
        put_on(index, HOTKEY_SPELL, action->data, spell_icon(action->data), OBJ_HANDLE_NULL);
        break;
    case FLIP_ACTION_SKILL:
        put_on(index, HOTKEY_SKILL, action->data, skill_ui_icon_art_num(action->data), OBJ_HANDLE_NULL);
        break;
    case FLIP_ACTION_ITEM_SPELL:
        put_on(index, HOTKEY_ITEM_SPELL, action->data, spell_icon(action->data), item);
        break;
    default:
        // Putting it there fills the hotkey too.
        if (item != OBJ_HANDLE_NULL) {
            item_location_set(item, FIRST_LOCATION + index);
        }
        break;
    }
}

static void take_off(int index)
{
    Hotkey* hotkey = hotkey_ui_slot_get(index);
    int64_t item = hotkey->type == HOTKEY_ITEM ? hotkey->item_obj.obj : OBJ_HANDLE_NULL;
    int location;

    if (item == OBJ_HANDLE_NULL) {
        hotkey_ui_clear(index);
        return;
    }

    // It goes back into the pack.
    location = item_find_free_inv_loc_for_insertion(item, player_get_local_pc_obj());
    if (location < 0) {
        flip_message_str("There's no room for it in the pack, so it stays a favorite.");
        return;
    }

    hotkey_ui_clear(index);
    item_location_set(item, location);
}

void flip_favorite_toggle(const FlipAction* action)
{
    int index = place_of(action);

    if (index >= 0) {
        take_off(index);
        return;
    }

    index = free_place();
    if (index < 0) {
        flip_message_str("You have ten favorites already. Take one off first.");
        return;
    }

    add(index, action);
}

// ----- Staffs on the move -----

static void remember_spells(int64_t item)
{
    int index;

    for (index = 0; index < FLIP_MAX_FAVORITES; index++) {
        const Hotkey* hotkey = hotkey_ui_slot_get(index);

        if (hotkey->type == HOTKEY_ITEM_SPELL && hotkey->item_obj.obj == item) {
            left[index] = (Left) { item, hotkey->data };
        }
    }
}

static void bring_back_spells(int64_t item)
{
    int index;

    for (index = 0; index < FLIP_MAX_FAVORITES; index++) {
        if (left[index].item != item) {
            continue;
        }

        // Something else may be there by now.
        if (hotkey_ui_slot_get(index)->type == HOTKEY_NONE) {
            put_on(index, HOTKEY_ITEM_SPELL, left[index].spell, spell_icon(left[index].spell), item);
        }
        left[index].item = OBJ_HANDLE_NULL;
    }
}

void flip_favorites_item_moved(int64_t item, bool removed)
{
    if (!flip_enabled() || item == OBJ_HANDLE_NULL) {
        return;
    }

    if (removed) {
        remember_spells(item);
    } else {
        bring_back_spells(item);
    }
}

void flip_favorites_reset(void)
{
    SDL_zeroa(left);
}
