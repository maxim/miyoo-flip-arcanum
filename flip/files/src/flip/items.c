#include "flip/items.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flip/aimed.h"
#include "flip/describe.h"
#include "flip/paint.h"
#include "flip/view.h"
#include "flip/worth.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/gsound.h"
#include "game/item.h"
#include "game/item_effect.h"
#include "game/magictech.h"
#include "game/mt_item.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/player.h"
#include "game/resistance.h"
#include "game/script.h"
#include "game/sfx.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/weapon_rules.h"
#include "ui/inven_ui.h"

// ----- The list -----

// The order of the kinds in the list.
static const int kinds[] = {
    OBJ_TYPE_WEAPON,
    OBJ_TYPE_AMMO,
    OBJ_TYPE_ARMOR,
    OBJ_TYPE_FOOD,
    OBJ_TYPE_SCROLL,
    OBJ_TYPE_GENERIC,
    OBJ_TYPE_WRITTEN,
    OBJ_TYPE_KEY,
    OBJ_TYPE_KEY_RING,
    OBJ_TYPE_GOLD,
};

static const char* const kind_names[] = {
    "Weapons",
    "Ammunition",
    "Clothes and armor",
    "Remedies and drinks",
    "Scrolls",
    "Things",
    "Writings",
    "Keys",
    "Keys",
    "Money",
};

static int kind_order(int kind)
{
    int index;

    for (index = 0; index < (int)SDL_arraysize(kinds); index++) {
        if (kinds[index] == kind) {
            return index;
        }
    }

    return (int)SDL_arraysize(kinds) - 1;
}

const char* flip_item_kind_name(int kind)
{
    return kind_names[kind_order(kind)];
}

bool flip_item_is_worn(int64_t item_obj)
{
    return IS_WEAR_INV_LOC(item_inventory_location_get(item_obj));
}

bool flip_item_is_favorite(int64_t item_obj)
{
    return IS_HOTKEY_INV_LOC(item_inventory_location_get(item_obj));
}

bool flip_item_is_hidden(int64_t item_obj)
{
    return (obj_field_int32_get(item_obj, OBJ_F_FLAGS) & OF_OFF) != 0
        || ((obj_field_int32_get(item_obj, OBJ_F_ITEM_FLAGS) & OIF_NO_DISPLAY) != 0 && !flip_item_is_favorite(item_obj));
}

// Ammunition and money know how many they are. All other things are alone.
static int how_many(int64_t item_obj)
{
    int quantity_field;

    if (item_stack_fields_get(item_obj, &quantity_field) == -1) {
        return 1;
    }

    return obj_field_int32_get(item_obj, quantity_field);
}

// Unlimited charges are negative, as in the engine.
static int uses_of(int64_t item_obj)
{
    int charges = obj_field_int32_get(item_obj, OBJ_F_ITEM_SPELL_MANA_STORE);

    if (obj_field_int32_get(item_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY) > 0 && charges != 0) {
        return item_is_identified(item_obj) ? charges : 0;
    }

    return obj_field_int32_get(item_obj, OBJ_F_TYPE) == OBJ_TYPE_GENERIC
            && (obj_field_int32_get(item_obj, OBJ_F_GENERIC_FLAGS) & OGF_IS_HEALING_ITEM) != 0
        ? obj_field_int32_get(item_obj, OBJ_F_GENERIC_USAGE_COUNT_REMAINING)
        : 0;
}

FlipItemState flip_item_state(int64_t item_obj)
{
    return (FlipItemState) {
        .prototype = obj_field_handle_get(item_obj, OBJ_F_PROTOTYPE_HANDLE),
        .variant = flip_describe_variant(item_obj),
        .health = object_hp_current(item_obj),
        .health_most = object_hp_max(item_obj),
        .uses = uses_of(item_obj),
        .stolen = (obj_field_int32_get(item_obj, OBJ_F_ITEM_FLAGS) & OIF_STOLEN) != 0,
        .worn = flip_item_is_worn(item_obj),
    };
}

static int order(int64_t a, int64_t b)
{
    return (a > b) - (a < b);
}

// The name as the player knows it. Worn or not, stolen or not, it's the same.
static bool has_same_name(const FlipItemState* a, const FlipItemState* b)
{
    return a->prototype == b->prototype && a->variant == b->variant;
}

// 0 if they're interchangeable.
static int compare_states(const FlipItemState* a, const FlipItemState* b)
{
    int by = order(a->prototype, b->prototype);

    if (by == 0) {
        by = order(a->variant, b->variant);
    }

    // The best one first.
    if (by == 0) {
        by = order(a->stolen, b->stolen);
    }
    if (by == 0) {
        by = order(b->health, a->health);
    }
    if (by == 0) {
        by = order(b->health_most, a->health_most);
    }

    // The one that has been begun is used up first.
    if (by == 0) {
        by = order(a->uses, b->uses);
    }

    return by;
}

bool flip_item_is_same(const FlipItemState* a, const FlipItemState* b)
{
    return a->worn == b->worn && compare_states(a, b) == 0;
}

static int compare(const void* left, const void* right)
{
    const FlipItem* a = left;
    const FlipItem* b = right;
    int by;

    if (a->state.worn != b->state.worn) {
        return a->state.worn ? -1 : 1;
    }

    by = kind_order(a->kind) - kind_order(b->kind);
    if (by == 0) {
        by = SDL_strcasecmp(a->name, b->name);
    }

    // The same ones have to be neighbors, for `join`.
    if (by == 0) {
        by = compare_states(&(a->state), &(b->state));
    }

    // A favorite comes last, so that it isn't sold first.
    if (by == 0) {
        by = (a->favorite_obj != OBJ_HANDLE_NULL) - (b->favorite_obj != OBJ_HANDLE_NULL);
    }

    // Always in the same order, or the list would jump about.
    if (by == 0) {
        by = item_inventory_location_get(a->obj) - item_inventory_location_get(b->obj);
    }

    return by;
}

// Same things next to each other become one row.
static int join(FlipItem* items, int count)
{
    int joined = 0;
    int index;

    for (index = 0; index < count; index++) {
        if (joined > 0 && !items[index].state.worn && flip_item_is_same(&(items[joined - 1].state), &(items[index].state))) {
            items[joined - 1].count += items[index].count;
            items[joined - 1].favorite_obj = items[index].favorite_obj;
        } else {
            items[joined++] = items[index];
        }
    }

    return joined;
}

static void add_difference(FlipItem* item, SDL_PRINTF_FORMAT_STRING const char* format, ...)
{
    size_t length = strlen(item->difference);
    va_list arguments;

    if (length > 0) {
        length = SDL_strlcat(item->difference, ", ", sizeof(item->difference));
    }

    va_start(arguments, format);
    SDL_vsnprintf(item->difference + length, sizeof(item->difference) - length, format, arguments);
    va_end(arguments);
}

// Only what tells it apart from these others of its name.
static void write_difference(FlipItem* item, const FlipItem* others, int count)
{
    bool by_health = false;
    bool by_uses = false;
    int index;

    for (index = 0; index < count; index++) {
        const FlipItemState* other = &(others[index].state);

        by_health = by_health || other->health != item->state.health || other->health_most != item->state.health_most;
        by_uses = by_uses || other->uses != item->state.uses;
    }

    item->difference[0] = '\0';
    if (item->state.stolen && count > 1) {
        add_difference(item, "stolen");
    }
    if (by_health) {
        add_difference(item, "%d of %d", item->state.health, item->state.health_most);
    }
    if (by_uses && item->state.uses >= 0) {
        add_difference(item, item->state.uses == 1 ? "%d use" : "%d uses", item->state.uses);
    }
}

// Those of one name are neighbors, except for what's worn, which says so.
static void write_differences(FlipItem* items, int count)
{
    int first = 0;
    int end;
    int index;

    for (; first < count; first = end) {
        for (end = first + 1; end < count && has_same_name(&(items[first].state), &(items[end].state)); end++) {
        }
        for (index = first; index < end; index++) {
            write_difference(&(items[index]), &(items[first]), end - first);
        }
    }
}

static void fill_in(FlipItem* item, int64_t item_obj)
{
    item->obj = item_obj;
    item->kind = obj_field_int32_get(item_obj, OBJ_F_TYPE);
    item->count = how_many(item_obj);
    item->favorite_obj = flip_item_is_favorite(item_obj) ? item_obj : OBJ_HANDLE_NULL;
    item->difference[0] = '\0';
    item->state = flip_item_state(item_obj);
    flip_describe_name(item_obj, item->name, sizeof(item->name));
}

static int list(int64_t owner_obj, bool worn_too, bool (*fits)(int64_t item_obj), FlipItem* rows)
{
    int64_t* objs;
    int obj_count;
    int count = 0;
    int index;

    if (owner_obj == OBJ_HANDLE_NULL) {
        return 0;
    }

    obj_count = item_list_get(owner_obj, &objs);
    for (index = 0; index < obj_count && count < FLIP_ITEM_MAX; index++) {
        if (!flip_item_is_hidden(objs[index]) && (worn_too || !flip_item_is_worn(objs[index]))
            && (fits == NULL || fits(objs[index]))) {
            fill_in(&(rows[count++]), objs[index]);
        }
    }
    if (obj_count > 0) {
        item_list_free(objs);
    }

    qsort(rows, count, sizeof(rows[0]), compare);
    count = join(rows, count);
    write_differences(rows, count);
    return count;
}

// ----- Whether anything has changed -----

// FNV-1a, a number at a time.
static Uint64 mix(Uint64 mark, Uint64 value)
{
    return (mark ^ value) * 1099511628211ULL;
}

// Everything that the rows, their order and the reasons next to them come from.
static Uint64 mix_item(Uint64 mark, int64_t item_obj)
{
    mark = mix(mark, (Uint64)item_obj);
    mark = mix(mark, (Uint64)obj_field_int32_get(item_obj, OBJ_F_FLAGS));
    mark = mix(mark, (Uint64)obj_field_int32_get(item_obj, OBJ_F_ITEM_FLAGS));
    mark = mix(mark, (Uint64)obj_field_int32_get(item_obj, OBJ_F_ITEM_INV_LOCATION));
    mark = mix(mark, (Uint64)obj_field_int32_get(item_obj, OBJ_F_ITEM_SPELL_MANA_STORE));
    mark = mix(mark, (Uint64)obj_field_int32_get(item_obj, OBJ_F_CURRENT_AID));
    mark = mix(mark, (Uint64)object_hp_current(item_obj));
    mark = mix(mark, (Uint64)object_hp_max(item_obj));
    mark = mix(mark, (Uint64)uses_of(item_obj));

    return mix(mark, (Uint64)how_many(item_obj));
}

Uint64 flip_items_mark(int64_t owner_obj)
{
    Uint64 mark = mix(14695981039346656037ULL, (Uint64)owner_obj);
    int64_t* objs;
    int count;
    int index;

    if (owner_obj == OBJ_HANDLE_NULL) {
        return mark;
    }

    count = item_list_get(owner_obj, &objs);
    for (index = 0; index < count; index++) {
        mark = mix_item(mark, objs[index]);
    }
    if (count > 0) {
        item_list_free(objs);
    }

    return mark;
}

// The row this is in now. A thing that's identified gets another name, and one
// of several can be used up while the others stay.
static int find_row(const FlipItems* items, const FlipItem* wanted)
{
    int index;

    for (index = 0; index < items->count; index++) {
        if (items->rows[index].obj == wanted->obj) {
            return index;
        }
    }
    for (index = 0; index < items->count; index++) {
        if (flip_item_is_same(&(items->rows[index].state), &(wanted->state))) {
            return index;
        }
    }

    return -1;
}

bool flip_items_fill(FlipItems* items, int64_t owner_obj, bool worn_too, bool (*fits)(int64_t item_obj))
{
    Uint64 mark = mix(flip_items_mark(owner_obj), worn_too);
    const FlipItem* focused = flip_items_focused(items);
    FlipItem before;
    int row;

    // Whether a thing fits can depend on anything.
    if (mark == items->mark && fits == NULL) {
        return false;
    }
    items->mark = mark;

    if (focused != NULL) {
        before = *focused;
    }

    items->count = list(owner_obj, worn_too, fits, items->rows);
    row = focused != NULL ? find_row(items, &before) : items->list.selected;
    if (row >= 0) {
        items->list.selected = row;
    } else {
        items->slipped_ms = SDL_GetTicks();
    }

    items->list.selected = SDL_clamp(items->list.selected, 0, SDL_max(items->count - 1, 0));
    return true;
}

const FlipItem* flip_items_focused(const FlipItems* items)
{
    return items->count > 0 ? &(items->rows[items->list.selected]) : NULL;
}

int64_t flip_items_focused_obj(const FlipItems* items)
{
    const FlipItem* item = flip_items_focused(items);

    return item != NULL ? item->obj : OBJ_HANDLE_NULL;
}

void flip_items_focus(FlipItems* items, int64_t item_obj)
{
    FlipItem wanted;
    int row;

    fill_in(&wanted, item_obj);
    row = find_row(items, &wanted);
    if (row >= 0) {
        items->list.selected = row;
        flip_items_settle(items);
    }
}

void flip_items_step(FlipItems* items, int by)
{
    flip_items_settle(items);
    flip_list_step(&(items->list), items->count, by);
}

bool flip_items_are_steady(const FlipItems* items)
{
    return items->slipped_ms == 0 || SDL_GetTicks() - items->slipped_ms > FLIP_SLIP_MS;
}

void flip_items_settle(FlipItems* items)
{
    items->slipped_ms = 0;
}

void flip_item_draw_row(const SDL_Rect* row, const FlipItem* item, SDL_Color color)
{
    flip_item_draw_row_with(row, item, color, "");
}

void flip_item_draw_row_with(const SDL_Rect* row, const FlipItem* item, SDL_Color color, const char* word)
{
    SDL_Rect picture = { row->x + 5, row->y + 2, 32, row->h - 4 };
    int right = row->x + row->w - 8;
    char count[16];

    flip_item_picture(&picture, item->obj);
    if (word[0] != '\0') {
        right -= flip_text_width(FLIP_TEXT_LABEL, word);
        flip_text(right, row->y + 4, FLIP_TEXT_LABEL, flip_color_muted, word);
        right -= 8;
    }
    if (item->count > 1) {
        snprintf(count, sizeof(count), "%d", item->count);
        right -= flip_text_width(FLIP_TEXT_READ, count);
        flip_text(right, row->y + 1, FLIP_TEXT_READ, flip_color_gold, count);
        right -= 8;
    }
    if (item->difference[0] != '\0') {
        right -= flip_text_width(FLIP_TEXT_LABEL, item->difference);
        flip_text(right, row->y + 4, FLIP_TEXT_LABEL, flip_color_fair, item->difference);
        right -= 8;
    }
    if (flip_worth_is_part(item->obj, NULL, 0)) {
        right -= flip_text_width(FLIP_TEXT_LABEL, "part");
        flip_text(right, row->y + 4, FLIP_TEXT_LABEL, flip_color_good, "part");
        right -= 8;
    }
    if (item->state.worn) {
        right -= flip_text_width(FLIP_TEXT_LABEL, "worn");
        flip_text(right, row->y + 4, FLIP_TEXT_LABEL, flip_color_muted, "worn");
        right -= 8;
    }
    if (item->favorite_obj != OBJ_HANDLE_NULL) {
        // The same mark as in the grid of actions.
        SDL_Rect mark = { right - 10, row->y + (row->h - 10) / 2, 10, 10 };

        flip_fill_round(&mark, 5, flip_color_gold);
        right -= 18;
    }

    flip_text_fitted(picture.x + picture.w + 7,
        row->y + 1,
        right - picture.x - picture.w - 7,
        FLIP_TEXT_READ,
        color,
        item->name);
}

void flip_item_picture(const SDL_Rect* rect, int64_t item_obj)
{
    // They're dark, for the light leather of the game's windows. The panels
    // have the same plate.
    static const SDL_Color plate = { 116, 100, 78, 255 };

    flip_fill_round(rect, 4, plate);
    flip_picture(rect, obj_field_int32_get(item_obj, OBJ_F_ITEM_INV_AID));
}

bool flip_item_is_damaged(int64_t item_obj)
{
    return object_hp_current(item_obj) < object_hp_max(item_obj);
}

bool flip_item_needs_spell(int64_t item_obj, int spell)
{
    return spell != SPELL_DIVINE_MAGICK || !item_is_identified(item_obj);
}

#define SPELLS_PER_ITEM 5

// A potion says what it is before anyone has looked at its magic. Other things
// go by another name until then.
static bool is_known(int64_t item_obj)
{
    return item_is_identified(item_obj)
        || obj_field_int32_get(item_obj, OBJ_F_ITEM_DESCRIPTION_UNKNOWN) == obj_field_int32_get(item_obj, OBJ_F_DESCRIPTION);
}

// The brewed potions have no spell: they all share one script, and the third of
// its counters says what this one heals.
#define POTION_SCRIPT 30282

typedef enum PotionKind {
    POTION_HEALTH,
    POTION_FATIGUE,
    POTION_POISON,
    POTION_ALL,
} PotionKind;

static bool is_potion(int64_t item_obj, PotionKind* kind)
{
    Script script;

    obj_arrayfield_script_get(item_obj, OBJ_F_SCRIPTS_IDX, SAP_USE, &script);
    *kind = (PotionKind)((script.hdr.counters >> 16) & 0xFF);

    return script.num == POTION_SCRIPT && *kind <= POTION_ALL;
}

static const char* potion_waste(PotionKind kind, int64_t obj)
{
    bool is_hurt = object_hp_current(obj) < object_hp_max(obj);
    bool is_tired = critter_fatigue_damage_get(obj) > 0;
    bool is_poisoned = stat_level_get(obj, STAT_POISON_LEVEL) > 0;

    switch (kind) {
    case POTION_HEALTH:
        return is_hurt ? NULL : "Not hurt";
    case POTION_FATIGUE:
        return is_tired ? NULL : "Not tired";
    case POTION_POISON:
        return is_poisoned ? NULL : "Not poisoned";
    default:
        return is_hurt || is_tired || is_poisoned ? NULL : "Not hurt or tired";
    }
}

const char* flip_item_waste(int64_t item_obj, int64_t obj)
{
    const char* waste = NULL;
    PotionKind potion;
    int slot;

    if (!is_known(item_obj)) {
        return NULL;
    }

    if (is_potion(item_obj, &potion)) {
        return potion_waste(potion, obj);
    }

    // One spell that does something is enough.
    for (slot = 0; slot < SPELLS_PER_ITEM && mt_item_spell(item_obj, slot) != -1; slot++) {
        int spell = mt_item_spell(item_obj, slot);

        waste = spell >= 0 && spell < MT_SPELL_COUNT ? flip_spell_waste(spell, obj) : NULL;
        if (waste == NULL) {
            return NULL;
        }
    }

    // Bandages have no spell.
    if (slot == 0
        && obj_field_int32_get(item_obj, OBJ_F_TYPE) == OBJ_TYPE_GENERIC
        && (obj_field_int32_get(item_obj, OBJ_F_GENERIC_FLAGS) & OGF_IS_HEALING_ITEM) != 0
        && object_hp_current(obj) >= object_hp_max(obj)) {
        waste = "Not hurt";
    }

    return waste;
}

// ----- Places -----

int flip_item_place(int64_t item_obj)
{
    return item_location_get(item_obj);
}

const char* flip_item_place_name(int place)
{
    static const char* const names[] = {
        "Head",
        "Ring",
        "Ring",
        "Neck",
        "Weapon",
        "Shield",
        "Body",
        "Hands",
        "Feet",
    };

    return IS_WEAR_INV_LOC(place) ? names[place - FIRST_WEAR_INV_LOC] : "";
}

// ----- What it's good for -----

#define MAX_TRAITS 12

typedef struct Trait {
    const char* name;
    int low;

    // Damage has a range.
    int high;

    // For the speed of a weapon more is better, for its weight less is.
    bool less_is_better;
} Trait;

typedef struct Traits {
    Trait stats[MAX_TRAITS];
    int count;
} Traits;

static void add(Traits* stats, const char* name, int low, int high, bool less_is_better)
{
    if (stats->count < MAX_TRAITS && (low != 0 || high != 0)) {
        stats->stats[stats->count++] = (Trait) { name, low, high, less_is_better };
    }
}

// Magic counts only once the hero knows of it.
static bool magic_is_known(int64_t item_obj)
{
    return obj_field_int32_get(item_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY) > 0
        && item_is_identified(item_obj);
}

// As much of it as works for whoever uses it.
static int magic_field(int64_t item_obj, int64_t user_obj, int magic)
{
    return magic_is_known(item_obj) ? item_adjust_magic(item_obj, user_obj, obj_field_int32_get(item_obj, magic)) : 0;
}

static int magic_field_at(int64_t item_obj, int64_t user_obj, int magic, int index)
{
    return magic_is_known(item_obj)
        ? item_adjust_magic(item_obj, user_obj, obj_arrayfield_int32_get(item_obj, magic, index))
        : 0;
}

static void add_damage(Traits* stats, int64_t item_obj, int64_t user_obj, const char* name, int type)
{
    int magic = magic_field_at(item_obj, user_obj, OBJ_F_WEAPON_MAGIC_DAMAGE_ADJ_IDX, type);
    int low = weapon_rules_damage(item_obj, type, false, obj_arrayfield_int32_get(item_obj, OBJ_F_WEAPON_DAMAGE_LOWER_IDX, type));
    int high = weapon_rules_damage(item_obj, type, true, obj_arrayfield_int32_get(item_obj, OBJ_F_WEAPON_DAMAGE_UPPER_IDX, type));

    if (high != 0 || magic != 0) {
        add(stats, name, low + magic, high + magic, false);
    }
}

// The same numbers as in the game's own description, without its abbreviations.
static void weapon_stats(Traits* stats, int64_t item_obj, int64_t user_obj)
{
    int range = weapon_rules_range(item_obj, obj_field_int32_get(item_obj, OBJ_F_WEAPON_RANGE));

    add_damage(stats, item_obj, user_obj, "Damage", 0);
    add_damage(stats, item_obj, user_obj, "Fatigue damage", 4);
    add_damage(stats, item_obj, user_obj, "Poison", 1);
    add_damage(stats, item_obj, user_obj, "Fire", 3);
    add_damage(stats, item_obj, user_obj, "Electricity", 2);
    add(stats,
        "To hit",
        obj_field_int32_get(item_obj, OBJ_F_WEAPON_BONUS_TO_HIT) + magic_field(item_obj, user_obj, OBJ_F_WEAPON_MAGIC_HIT_ADJ),
        0,
        false);
    add(stats, "Speed", item_weapon_magic_speed(item_obj, user_obj), 0, false);
    if (range > 1) {
        add(stats, "Range", range + magic_field(item_obj, user_obj, OBJ_F_WEAPON_MAGIC_RANGE_ADJ), 0, false);
    }
}

static void armor_stats(Traits* stats, int64_t item_obj, int64_t user_obj)
{
    static const struct {
        const char* name;
        int type;
    } resistances[] = {
        { "Resistance", RESISTANCE_TYPE_NORMAL },
        { "Against poison", RESISTANCE_TYPE_POISON },
        { "Against fire", RESISTANCE_TYPE_FIRE },
        { "Against electricity", RESISTANCE_TYPE_ELECTRICAL },
        { "Against magick", RESISTANCE_TYPE_MAGIC },
    };
    int index;

    add(stats,
        "Armor",
        obj_field_int32_get(item_obj, OBJ_F_ARMOR_AC_ADJ) + magic_field(item_obj, user_obj, OBJ_F_ARMOR_MAGIC_AC_ADJ),
        0,
        false);
    for (index = 0; index < (int)SDL_arraysize(resistances); index++) {
        add(stats,
            resistances[index].name,
            obj_arrayfield_int32_get(item_obj, OBJ_F_ARMOR_RESISTANCE_ADJ_IDX, resistances[index].type)
                + magic_field_at(item_obj, user_obj, OBJ_F_ARMOR_MAGIC_RESISTANCE_ADJ_IDX, resistances[index].type),
            0,
            false);
    }
    add(stats,
        "Prowling",
        obj_field_int32_get(item_obj, OBJ_F_ARMOR_SILENT_MOVE_ADJ) + magic_field(item_obj, user_obj, OBJ_F_ARMOR_MAGIC_SILENT_MOVE_ADJ),
        0,
        false);

    if (item_armor_coverage(item_obj) == TIG_ART_ARMOR_COVERAGE_GAUNTLETS) {
        add(stats, "Punches", obj_field_int32_get(item_obj, OBJ_F_ARMOR_UNARMED_BONUS_DAMAGE), 0, false);
    }
}

static void thing_stats(Traits* stats, int64_t item_obj)
{
    int flags = obj_field_int32_get(item_obj, OBJ_F_GENERIC_FLAGS);
    int bonus = obj_field_int32_get(item_obj, OBJ_F_GENERIC_USAGE_BONUS);

    if ((flags & OGF_IS_HEALING_ITEM) != 0) {
        add(stats, "Bonus to Heal", bonus, 0, false);
    } else if ((flags & OGF_IS_LOCKPICK) != 0) {
        add(stats, "Bonus to Pick Locks", bonus, 0, false);
    }
}

static const char* healing_name(int damage_type)
{
    switch (damage_type) {
    case DAMAGE_TYPE_POISON:
        return "Against poison";
    case DAMAGE_TYPE_FATIGUE:
        return "Gives fatigue";
    default:
        return "Gives health";
    }
}

// What a salve or a potion does at once. The game's text only has its name.
static void remedy_stats(Traits* stats, int64_t item_obj)
{
    int slot;
    int index;

    if (obj_field_int32_get(item_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY) > 0 && !item_is_identified(item_obj)) {
        return;
    }

    for (slot = 0; slot < SPELLS_PER_ITEM && mt_item_spell(item_obj, slot) != -1; slot++) {
        int spell = mt_item_spell(item_obj, slot);
        const MagicTechComponentList* parts;

        // A damaged save can have any number there.
        if (spell < 0 || spell >= MT_SPELL_COUNT) {
            continue;
        }

        parts = &(magictech_spells[spell].components[MAGICTECH_ACTION_BEGIN]);
        for (index = 0; index < parts->cnt; index++) {
            const MagicTechComponentInfo* part = &(parts->entries[index]);

            if (part->type == MTC_HEAL && (part->data.heal.damage_flags & CDF_FULL) == 0) {
                int low = part->data.heal.damage_min;
                int high = part->data.heal.damage_max;

                add(stats, healing_name(part->data.heal.damage_type), low, high != low ? high : 0, false);
            }
        }
    }
}

static Traits stats_of(int64_t item_obj, int64_t user_obj)
{
    Traits stats = { 0 };

    if (item_obj == OBJ_HANDLE_NULL) {
        return stats;
    }

    switch (obj_field_int32_get(item_obj, OBJ_F_TYPE)) {
    case OBJ_TYPE_WEAPON:
        weapon_stats(&stats, item_obj, user_obj);
        break;
    case OBJ_TYPE_ARMOR:
        armor_stats(&stats, item_obj, user_obj);
        break;
    case OBJ_TYPE_GENERIC:
        thing_stats(&stats, item_obj);
        break;
    case OBJ_TYPE_FOOD:
        remedy_stats(&stats, item_obj);
        break;
    case OBJ_TYPE_KEY_RING:
        add(&stats, "Keys", item_get_keys(item_obj, NULL), 0, false);
        break;
    default:
        break;
    }
    if (uses_of(item_obj) > 0) {
        add(&stats, "Uses left", uses_of(item_obj), 0, false);
    }
    add(&stats, "Weight", item_weight(item_obj, user_obj), 0, true);

    return stats;
}

static const Trait* find_stat(const Traits* stats, const char* name)
{
    int index;

    for (index = 0; index < stats->count; index++) {
        if (strcmp(stats->stats[index].name, name) == 0) {
            return &(stats->stats[index]);
        }
    }

    return NULL;
}

static void stat_value(const Trait* stat, char* text, size_t size)
{
    if (stat == NULL) {
        snprintf(text, size, "0");
    } else if (stat->high != 0) {
        snprintf(text, size, "%d-%d", stat->low, stat->high);
    } else {
        snprintf(text, size, "%d", stat->low);
    }
}

static int stat_total(const Trait* stat)
{
    if (stat == NULL) {
        return 0;
    }

    return stat->high != 0 ? stat->low + stat->high : 2 * stat->low;
}

// What the one that's worn has and this one hasn't is a change too.
static void add_missing(Traits* stats, const Traits* worn)
{
    int index;

    for (index = 0; index < worn->count; index++) {
        const Trait* stat = &(worn->stats[index]);

        if (find_stat(stats, stat->name) == NULL && stats->count < MAX_TRAITS) {
            stats->stats[stats->count++] = (Trait) { stat->name, 0, 0, stat->less_is_better };
        }
    }
}

int flip_item_place_for(int64_t item_obj, int64_t user_obj)
{
    int place = flip_item_place(item_obj);

    // The second ring goes on the other hand.
    if (place == ITEM_INV_LOC_RING1
        && item_wield_get(user_obj, ITEM_INV_LOC_RING1) != OBJ_HANDLE_NULL
        && item_wield_get(user_obj, ITEM_INV_LOC_RING2) == OBJ_HANDLE_NULL) {
        return ITEM_INV_LOC_RING2;
    }

    return place;
}

// What it would replace, if it isn't worn itself.
static int64_t rival(int64_t item_obj, int64_t user_obj)
{
    int place = user_obj != OBJ_HANDLE_NULL ? flip_item_place_for(item_obj, user_obj) : -1;

    if (!IS_WEAR_INV_LOC(place) || flip_item_is_worn(item_obj)) {
        return OBJ_HANDLE_NULL;
    }

    return item_wield_get(user_obj, place);
}

// Returns where it ends.
static int draw_stat(int x, int y, const Trait* stat, const Trait* now, bool compares)
{
    char text[24];
    int change = stat_total(stat) - stat_total(now);
    SDL_Color color = flip_color_text;

    x = flip_text(x, y, FLIP_TEXT_READ, flip_color_muted, stat->name) + 6;
    if (compares && change != 0) {
        stat_value(now, text, sizeof(text));
        x = flip_text(x, y, FLIP_TEXT_READ, flip_color_muted, text) + 4;
        x = flip_text(x, y, FLIP_TEXT_READ, flip_color_muted, "\xBB") + 4;
        color = (change > 0) != stat->less_is_better ? flip_color_good : flip_color_poor;
    }
    stat_value(stat, text, sizeof(text));
    return flip_text(x, y, FLIP_TEXT_READ, color, text);
}

// The game's abbreviations, as in "DX:+2".
static const struct {
    const char* code;
    const char* name;
} codes[] = {
    { "ST", "Strength" },
    { "DX", "Dexterity" },
    { "CN", "Constitution" },
    { "BE", "Beauty" },
    { "IN", "Intelligence" },
    { "WP", "Willpower" },
    { "PE", "Perception" },
    { "CH", "Charisma" },
    { "AC", "Armor" },
    { "D", "Damage" },
    { "FT", "Fatigue damage" },
    { "TH", "To hit" },
    { "RNG", "Range" },
    { "PD", "Poison" },
    { "FD", "Fire" },
    { "ED", "Electricity" },
    { "DR", "Resistance" },
    { "PR", "Against poison" },
    { "FR", "Against fire" },
    { "ER", "Against electricity" },
    { "MR", "Against magick" },
    { "NP", "Prowling" },
};

// The whole word for a code that starts here and ends with a colon, or NULL.
static const char* spelled_out(const char* text, size_t* length)
{
    int index;

    *length = strspn(text, "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    if (*length == 0 || text[*length] != ':') {
        return NULL;
    }

    for (index = 0; index < (int)SDL_arraysize(codes); index++) {
        if (strlen(codes[index].code) == *length && strncmp(codes[index].code, text, *length) == 0) {
            return codes[index].name;
        }
    }

    return NULL;
}

// `shown` has the numbers that are there already. The game's text repeats them.
static const char* spell_out(const char* text, const Traits* shown)
{
    static char spelled[1000];
    size_t used = 0;
    size_t length;

    while (*text != '\0' && used + 24 < sizeof(spelled)) {
        const char* name = spelled_out(text, &length);

        if (name != NULL && shown != NULL && find_stat(shown, name) != NULL) {
            text += length + 1;
            text += strcspn(text, " ,");
            text += strspn(text, " ,");
        } else if (name != NULL) {
            used += snprintf(spelled + used, sizeof(spelled) - used, "%s ", name);
            text += length + 1;
        } else {
            // The rest of a word can't be a code.
            do {
                spelled[used++] = *text++;
            } while (SDL_isalpha(*text) && SDL_isalpha(text[-1]) && used + 24 < sizeof(spelled));
        }
    }

    spelled[used] = '\0';
    return spelled;
}

static const char* effect_text(int64_t item_obj, const Traits* shown)
{
    const char* effect;
    char name[FLIP_ITEM_NAME_LENGTH];

    if (obj_field_int32_get(item_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY) > 0 && !item_is_identified(item_obj)) {
        return "Magickal, but nobody has identified it yet.";
    }

    effect = item_effect_get(obj_field_int32_get(item_obj, OBJ_F_ITEM_DESCRIPTION_EFFECTS));
    flip_describe_name(item_obj, name, sizeof(name));

    // For many things the game's text is just the name again.
    return effect != NULL && SDL_strcasecmp(effect, name) != 0 ? spell_out(effect, shown) : "";
}

static bool can_wear(int64_t item_obj, int64_t user_obj)
{
    int place = flip_item_place(item_obj);

    return IS_WEAR_INV_LOC(place) && item_check_wield(item_obj, place, user_obj) == ITEM_CANNOT_OK;
}

// Whatever stands in the way of using it, or is worth knowing first.
static void remark(int64_t item_obj, int64_t user_obj, char* text, size_t size)
{
    int type = obj_field_int32_get(item_obj, OBJ_F_TYPE);
    int ammo;

    text[0] = '\0';
    if (user_obj == OBJ_HANDLE_NULL) {
        return;
    }

    if (flip_worth_is_unfit(item_obj, user_obj, text, size)) {
        return;
    }

    if ((type == OBJ_TYPE_WEAPON || type == OBJ_TYPE_ARMOR)
        && !flip_item_is_worn(item_obj)
        && !can_wear(item_obj, user_obj)) {
        snprintf(text, size, "Can't be used as things are");
        return;
    }

    if (object_hp_current(item_obj) < object_hp_max(item_obj)) {
        snprintf(text, size, "Damaged: %d of %d", object_hp_current(item_obj), object_hp_max(item_obj));
        return;
    }

    if (type != OBJ_TYPE_WEAPON) {
        return;
    }

    ammo = item_weapon_ammo_type(item_obj);
    if (ammo != 10000) {
        snprintf(text,
            size,
            "Uses %s, %d a shot, you have %d",
            ammunition_type_get_name(ammo),
            weapon_rules_ammo_per_shot(item_obj),
            item_ammo_quantity_get(user_obj, ammo));
    }
}

void flip_item_draw_details(const SDL_Rect* rect, int64_t item_obj, int64_t user_obj)
{
    int line_height = flip_text_line_height(FLIP_TEXT_READ);
    int64_t worn_obj = rival(item_obj, user_obj);
    Traits stats = stats_of(item_obj, user_obj);
    Traits worn = stats_of(worn_obj, user_obj);
    int width = rect->w / 3;
    int column = 0;
    int end;
    int bottom = rect->y + rect->h;
    int y = rect->y;
    char text[160];
    int index;

    if (worn_obj != OBJ_HANDLE_NULL) {
        add_missing(&stats, &worn);
    }

    for (index = 0; index < stats.count && y + line_height <= bottom; index++) {
        const Trait* stat = &(stats.stats[index]);

        end = draw_stat(rect->x + column * width, y, stat, find_stat(&worn, stat->name), worn_obj != OBJ_HANDLE_NULL);

        // A long one takes two columns.
        for (column++; column < 3 && rect->x + column * width < end + 8; column++) {
        }
        if (column >= 3 || index == stats.count - 1) {
            column = 0;
            y += line_height;
        }
    }

    remark(item_obj, user_obj, text, sizeof(text));
    if (text[0] != '\0' && y + line_height <= bottom) {
        flip_text_fitted(rect->x, y, rect->w, FLIP_TEXT_READ, flip_color_fair, text);
        y += line_height;
    }

    if (y + line_height <= bottom) {
        FlipLine lines[4];
        int count = flip_text_wrap(FLIP_TEXT_READ, rect->w, effect_text(item_obj, &stats), lines, 4);

        for (index = 0; index < SDL_min(count, 4) && y + line_height <= bottom; index++) {
            flip_text_line(rect->x, y, FLIP_TEXT_READ, flip_color_text, &(lines[index]));
            y += line_height;
        }
    }
}

// ----- How strong they are -----

int flip_item_draw_totals(int x, int y, int64_t critter_obj)
{
    char text[60];

    snprintf(text, sizeof(text), "Attack %d   Defence %d", item_total_attack(critter_obj), item_total_defence(critter_obj));
    return flip_text(x, y, FLIP_TEXT_LABEL, flip_color_text, text);
}

int flip_item_draw_ammo(int x, int y, int64_t critter_obj)
{
    int type;
    char text[16];

    // Arrows, bullets, charges and fuel, if there are any.
    for (type = 0; type < TIG_ART_AMMO_TYPE_COUNT; type++) {
        SDL_Rect picture = { x, y - 1, 24, 20 };
        int number = item_ammo_quantity_get(critter_obj, type);

        if (number > 0) {
            flip_item_picture(&picture, item_ammo_obj(critter_obj, type));
            snprintf(text, sizeof(text), "%d", number);
            x = flip_text(x + 28, y, FLIP_TEXT_LABEL, flip_color_gold, text) + 10;
        }
    }

    return x;
}

void flip_item_draw_band(int y, int64_t item_obj, const char* name, const char* word)
{
    SDL_Rect rule = { 0, y - 4, FLIP_SCREEN_WIDTH, 1 };
    SDL_Rect details = { FLIP_PAGE_MARGIN, y + 30, FLIP_PAGE_WIDTH, FLIP_PAGE_BOTTOM - y - 32 };
    int word_width = flip_text_width(FLIP_TEXT_LABEL, word);

    flip_fill(&rule, (SDL_Color) { 126, 94, 48, 255 });
    flip_text(640 - FLIP_PAGE_MARGIN - word_width, y + 6, FLIP_TEXT_LABEL, flip_color_muted, word);
    flip_text_fitted(FLIP_PAGE_MARGIN, y, FLIP_PAGE_WIDTH - word_width - 12, FLIP_TEXT_TITLE, flip_color_gold, name);
    if (item_obj != OBJ_HANDLE_NULL) {
        flip_item_draw_details(&details, item_obj, player_get_local_pc_obj());
    }
}

void flip_item_explain(int64_t item_obj, int64_t user_obj, char* text, size_t size)
{
    Traits stats = stats_of(item_obj, user_obj);
    int complexity = obj_field_int32_get(item_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY);
    char value[160];
    size_t length;
    int index;

    SDL_strlcpy(text, effect_text(item_obj, &stats), size);
    if (text[0] != '\0') {
        SDL_strlcat(text, "\n\n", size);
    }

    for (index = 0; index < stats.count; index++) {
        stat_value(&(stats.stats[index]), value, sizeof(value));
        length = strlen(text);
        snprintf(text + length, size - length, "%s: %s\n", stats.stats[index].name, value);
    }

    length = strlen(text);
    if (object_hp_max(item_obj) > 0 && obj_field_int32_get(item_obj, OBJ_F_TYPE) != OBJ_TYPE_GOLD) {
        snprintf(text + length, size - length, "Condition: %d of %d\n", object_hp_current(item_obj), object_hp_max(item_obj));
    }

    length = strlen(text);
    if (complexity < 0) {
        int risk = item_aptitude_crit_failure_chance(item_obj, user_obj);

        snprintf(text + length, size - length, "Technology: %d\n", -complexity);
        length = strlen(text);
        if (risk > 0) {
            snprintf(text + length, size - length, "It doesn't get on with your magick: %d%% more critical failures\n", risk);
        }
    } else if (complexity > 0 && item_is_identified(item_obj)) {
        snprintf(text + length,
            size - length,
            "Magick: %d, of which %d%% works for you\n",
            complexity,
            100 * item_effective_power(item_obj, user_obj) / complexity);
    }

    remark(item_obj, user_obj, value, sizeof(value));
    SDL_strlcat(text, value, size);

    if (flip_worth_is_part(item_obj, value, sizeof(value))) {
        SDL_strlcat(text, "\nYou can build with it: ", size);
        SDL_strlcat(text, value, size);
    }
}

void flip_item_open_explanation(int64_t item_obj)
{
    static char text[3000];
    char name[FLIP_ITEM_NAME_LENGTH];

    flip_describe_name(item_obj, name, sizeof(name));
    flip_item_explain(item_obj, player_get_local_pc_obj(), text, sizeof(text));
    flip_reader_open(name, text);
}

// ----- Doing things -----

static void sound(int64_t item_obj, int64_t owner_obj)
{
    gsound_play_sfx(sfx_item_sound(item_obj, owner_obj, OBJ_HANDLE_NULL, ITEM_SOUND_DROP), 1);
}

// As an ITEM_CANNOT_...
static int wear_reason(int64_t item_obj, int64_t user_obj, int place)
{
    int64_t worn_obj;
    int reason;

    if (!IS_WEAR_INV_LOC(place)) {
        return ITEM_CANNOT_NOT_WIELDABLE;
    }

    reason = item_check_wield(item_obj, place, user_obj);
    worn_obj = item_wield_get(user_obj, place);

    return reason == ITEM_CANNOT_OK && worn_obj != OBJ_HANDLE_NULL ? item_check_remove(worn_obj) : reason;
}

const char* flip_item_wear_blocker(int64_t item_obj, int64_t user_obj, int place)
{
    int reason = wear_reason(item_obj, user_obj, place != -1 ? place : flip_item_place_for(item_obj, user_obj));

    return reason != ITEM_CANNOT_OK ? item_error_str(reason) : "";
}

bool flip_item_wear(int64_t item_obj, int64_t user_obj, int place)
{
    int64_t hero_obj = player_get_local_pc_obj();
    int reason;

    if (place == -1) {
        place = flip_item_place_for(item_obj, user_obj);
    }

    reason = wear_reason(item_obj, user_obj, place);
    if (reason != ITEM_CANNOT_OK) {
        item_error_msg(hero_obj, reason);
        return false;
    }

    // The only other reasons are the cost in a fight, which it tells by itself,
    // and what was worn having no room.
    if (!item_wield_set(item_obj, place)) {
        if (!combat_turn_based_is_active()) {
            item_error_msg(hero_obj, ITEM_CANNOT_NO_ROOM);
        }
        return false;
    }

    sound(item_obj, user_obj);
    inven_ui_changed();
    return true;
}

bool flip_item_take_off(int64_t item_obj)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;
    int reason = item_check_remove(item_obj);

    item_parent(item_obj, &owner_obj);
    if (reason == ITEM_CANNOT_OK) {
        reason = item_check_unequip(item_obj, owner_obj, NULL);
    }

    if (reason != ITEM_CANNOT_OK || !item_unequip(item_obj)) {
        item_error_msg(player_get_local_pc_obj(), reason);
        return false;
    }

    sound(item_obj, owner_obj);
    inven_ui_changed();
    return true;
}
