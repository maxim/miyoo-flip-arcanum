#include "flip/action.h"

#include <string.h>

#include <tig/tig.h>

#include "flip/aim.h"
#include "flip/aimed.h"
#include "flip/describe.h"
#include "flip/fight.h"
#include "flip/items.h"
#include "flip/locks.h"
#include "flip/opening.h"
#include "flip/party.h"
#include "flip/pointer.h"
#include "flip/story.h"
#include "flip/things.h"
#include "game/combat.h"
#include "game/crit_effects.h"
#include "game/critter.h"
#include "game/descriptions.h"
#include "game/item.h"
#include "game/magictech.h"
#include "game/mt_item.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/player.h"
#include "game/proto.h"
#include "game/reload.h"
#include "game/skill.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/trap.h"
#include "ui/called_shot.h"
#include "ui/follower_ui.h"
#include "ui/hotkey_ui.h"
#include "ui/intgame.h"
#include "ui/skill_ui.h"
#include "ui/spell_ui.h"

#define SKILL_PROWL 0

static FlipAction recent[FLIP_MAX_RECENT];
static int recent_count;

FlipAction flip_action_of(const FlipPickerEntry* entry)
{
    return (FlipAction) { (FlipActionKind)entry->kind, entry->data, entry->obj };
}

bool flip_action_is_same(const FlipAction* a, const FlipAction* b)
{
    return a->kind == b->kind && a->data == b->data && a->thing == b->thing;
}

FlipAction flip_action_with(FlipActionKind kind, int64_t item)
{
    return (FlipAction) { kind, flip_describe_variant(item), obj_field_handle_get(item, OBJ_F_PROTOTYPE_HANDLE) };
}

bool flip_action_throws(int64_t item)
{
    if ((obj_field_int32_get(item, OBJ_F_ITEM_FLAGS) & OIF_USE_IS_THROW) != 0) {
        return true;
    }

    return obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_WEAPON
        && (obj_field_int32_get(item, OBJ_F_WEAPON_FLAGS) & (OWF_THROWABLE | OWF_DEFAULT_THROWS)) != 0;
}

static bool is_with_item(const FlipAction* action)
{
    return action->kind == FLIP_ACTION_ITEM_SPELL
        || action->kind == FLIP_ACTION_ITEM
        || action->kind == FLIP_ACTION_THROW
        || (action->kind == FLIP_ACTION_WEAPON && action->thing != OBJ_HANDLE_NULL);
}

static bool is_in_hand(int64_t item)
{
    return item_wield_get(player_get_local_pc_obj(), ITEM_INV_LOC_WEAPON) == item;
}

// Its spells have no charges left. Without spells it never had any.
static bool is_used_up(int64_t item)
{
    return obj_field_int32_get(item, OBJ_F_ITEM_SPELL_MANA_STORE) == 0
        && (obj_field_int32_get(item, OBJ_F_ITEM_FLAGS) & OIF_IS_MAGICAL) != 0
        && mt_item_spell(item, 0) >= 0;
}

// Whether this item would do for the action.
static bool fits(const FlipAction* action, int64_t item)
{
    if (obj_field_handle_get(item, OBJ_F_PROTOTYPE_HANDLE) != action->thing) {
        return false;
    }

    return action->kind == FLIP_ACTION_ITEM_SPELL
        ? item_is_identified(item)
        : flip_describe_variant(item) == action->data;
}

// Among several of a kind, the one with the highest number is taken.
static int preference(const FlipAction* action, int64_t item)
{
    int location = item_inventory_location_get(item);
    int place;

    if (action->kind == FLIP_ACTION_ITEM_SPELL || action->kind == FLIP_ACTION_WEAPON) {
        // The one that needn't be drawn.
        place = is_in_hand(item) ? 1 : 0;
    } else if (IS_WEAR_INV_LOC(location)) {
        place = 0;
    } else {
        // A favorite stays one as long as there are others.
        place = IS_HOTKEY_INV_LOC(location) ? 1 : 2;
    }

    return is_used_up(item) ? place : place + 3;
}

int64_t flip_action_item(const FlipAction* action)
{
    int64_t found = OBJ_HANDLE_NULL;
    int best = -1;
    int64_t* items;
    int count;
    int index;

    if (!is_with_item(action)) {
        return OBJ_HANDLE_NULL;
    }

    count = item_list_get(player_get_local_pc_obj(), &items);
    for (index = 0; index < count; index++) {
        if (fits(action, items[index]) && preference(action, items[index]) > best) {
            found = items[index];
            best = preference(action, found);
        }
    }
    item_list_free(items);

    return found;
}

// ----- What it costs -----

// What the engine takes for getting the item into the hand first.
static int points_to_draw(const FlipAction* action, int64_t item)
{
    if (action->kind != FLIP_ACTION_WEAPON && action->kind != FLIP_ACTION_ITEM_SPELL) {
        return 0;
    }

    return combat_weapon_swap_price(player_get_local_pc_obj(), item);
}

// The engine, or aiming, has the hero stand up for these first.
static int points_to_get_up(const FlipAction* action)
{
    bool needs_to_stand;

    switch (action->kind) {
    case FLIP_ACTION_SPELL:
    case FLIP_ACTION_ITEM_SPELL:
    case FLIP_ACTION_PICK_LOCKS:
    case FLIP_ACTION_ITEM:
        needs_to_stand = true;
        break;
    case FLIP_ACTION_SKILL:
        needs_to_stand = action->data != SKILL_PROWL && skill_ui_skill(action->data) != SKILL_REPAIR;
        break;
    default:
        needs_to_stand = false;
        break;
    }

    return needs_to_stand && flip_fight_is_on() ? flip_fight_get_up_price() : 0;
}

// What it takes after that. 0 if it's free, or if only the engine can tell.
static int points_to_do(const FlipAction* action, int64_t item)
{
    int64_t hero = player_get_local_pc_obj();

    switch (action->kind) {
    case FLIP_ACTION_SPELL:
        return combat_spell_cast_cost(hero, action->data, hero);
    case FLIP_ACTION_ITEM_SPELL:
        return combat_spell_cast_cost(hero, action->data, item);
    case FLIP_ACTION_SKILL:
        return skill_ui_cost(hero, action->data);
    case FLIP_ACTION_PICK_LOCKS:
        return flip_lock_price();
    case FLIP_ACTION_ITEM:
        // Setting a trap costs nothing but the steps to there.
        return trap_is_trap_device(item) ? 0 : combat_use_item_cost(hero, item);
    case FLIP_ACTION_THROW:
        return combat_throw_cost(hero);
    case FLIP_ACTION_RELOAD:
        return reload_has_work(hero) ? reload_work_left(hero) : 0;
    default:
        return 0;
    }
}

static void add_words(char* text, size_t size, const char* words)
{
    if (text[0] != '\0') {
        SDL_strlcat(text, ", ", size);
    }
    SDL_strlcat(text, words, size);
}

static void write_points(const FlipAction* action, int64_t item, char* note, size_t size)
{
    int draw = points_to_draw(action, item);
    int points = points_to_get_up(action) + points_to_do(action, item);
    char words[48];

    if (points > 0 && action->kind == FLIP_ACTION_RELOAD && combat_turn_based_is_active()
        && combat_action_points_get() < points) {
        // The rest of the work is for the next turn.
        SDL_snprintf(words, sizeof(words), "%d of %d AP now", combat_action_points_get(), points);
        add_words(note, size, words);
    } else if (points > 0) {
        SDL_snprintf(words, sizeof(words), "%d AP", points);
        add_words(note, size, words);
    }

    if (draw > 0) {
        SDL_snprintf(words, sizeof(words), points > 0 ? "and %d to draw it" : "%d AP to draw", draw);
        add_words(note, size, words);
    }
}

static void write_cost(const FlipAction* action, int64_t item, char* note, size_t size)
{
    char words[32];

    if (flip_fight_counts_points()) {
        write_points(action, item, note, size);
    }

    if (action->kind == FLIP_ACTION_SPELL) {
        SDL_snprintf(words, sizeof(words), "%d fatigue", flip_spell_fatigue(action->data));
        add_words(note, size, words);
    }
    if (action->kind == FLIP_ACTION_TURNS) {
        SDL_strlcpy(note, combat_is_turn_based() ? "now in turns" : "now in real time", size);
    }
}

// ----- Whether it can be done -----

const char* flip_hero_blocker(void)
{
    int64_t hero = player_get_local_pc_obj();
    unsigned int flags = (unsigned int)obj_field_int32_get(hero, OBJ_F_CRITTER_FLAGS);

    if (critter_is_dead(hero)) {
        return "You're dead.";
    }
    if (critter_is_unconscious(hero)) {
        return "You're unconscious.";
    }
    if ((flags & (OCF_PARALYZED | OCF_STUNNED)) != 0) {
        return "You can't move.";
    }
    if (combat_turn_based_is_active() && combat_turn_based_whos_turn_get() != hero) {
        return "It's someone else's turn.";
    }

    return NULL;
}

static const char* spell_blocker(int spell)
{
    int64_t hero = player_get_local_pc_obj();

    if (!magictech_is_enabled(spell)) {
        return "This spell doesn't work any more.";
    }
    if (crit_effects_unfocused(hero)) {
        return "You can't focus right now.";
    }
    if (flip_spell_fails(spell)) {
        return "You're too tired for this.";
    }

    return NULL;
}

// Whether what the hero holds now can be put away for this, which may be nothing.
static const char* putting_away_blocker(int64_t item)
{
    int64_t hero = player_get_local_pc_obj();
    int64_t held = item_wield_get(hero, ITEM_INV_LOC_WEAPON);

    if (held == OBJ_HANDLE_NULL || held == item) {
        return NULL;
    }
    if (item_check_remove(held) != ITEM_CANNOT_OK) {
        return "You can't put away what you're holding.";
    }

    // Another weapon leaves its own place in the pack free.
    return item == OBJ_HANDLE_NULL && item_check_insert(held, hero, NULL) != ITEM_CANNOT_OK
        ? "There's no room to put your weapon away."
        : NULL;
}

// In the original's words where it has them.
static const char* weapon_blocker(int64_t item)
{
    int reason;

    if (item == OBJ_HANDLE_NULL || is_in_hand(item)) {
        return putting_away_blocker(item);
    }

    reason = item_check_wield(item, ITEM_INV_LOC_WEAPON, player_get_local_pc_obj());
    return reason != ITEM_CANNOT_OK ? item_error_str(reason) : putting_away_blocker(item);
}

static const char* item_spell_blocker(int spell, int64_t item)
{
    if (!magictech_is_enabled(spell)) {
        return "This spell doesn't work any more.";
    }
    if (obj_field_int32_get(item, OBJ_F_ITEM_SPELL_MANA_STORE) == 0) {
        return "Its magic is used up.";
    }

    return weapon_blocker(item);
}

// What `item_use_on_obj` would refuse.
static const char* use_blocker(int64_t item)
{
    static char words[80];
    int needed;

    if (is_used_up(item)) {
        return "It's used up.";
    }

    if (obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_SCROLL) {
        needed = spell_min_intelligence(obj_field_int32_get(item, OBJ_F_ITEM_SPELL_1));
        if (needed > stat_level_get(player_get_local_pc_obj(), STAT_INTELLIGENCE)) {
            SDL_snprintf(words, sizeof(words), "Takes an intelligence of %d.", needed);
            return words;
        }
    }

    // It works on the hero at once, without asking for whom.
    return (obj_field_int32_get(item, OBJ_F_ITEM_FLAGS) & OIF_NEEDS_TARGET) == 0
        ? flip_item_waste(item, player_get_local_pc_obj())
        : NULL;
}

static const char* reload_blocker(void)
{
    int64_t hero = player_get_local_pc_obj();
    int64_t weapon = item_wield_get(hero, ITEM_INV_LOC_WEAPON);
    int capacity = weapon != OBJ_HANDLE_NULL ? reload_display_capacity(weapon) : 0;

    if (reload_has_work(hero)) {
        return NULL;
    }
    if (capacity == 0) {
        return "Nothing to load.";
    }

    return reload_loaded_get(weapon) >= capacity ? "It's fully loaded." : "You have no ammunition for it.";
}

static const char* locks_blocker(void)
{
    return flip_lockpicks() == OBJ_HANDLE_NULL ? "You have no lockpicks." : NULL;
}

static const char* own_blocker(const FlipAction* action, int64_t item)
{
    int64_t hero = player_get_local_pc_obj();

    switch (action->kind) {
    case FLIP_ACTION_SPELL:
        return spell_is_known(hero, action->data) ? spell_blocker(action->data) : "You don't know this spell.";
    case FLIP_ACTION_ITEM_SPELL:
        return item_spell_blocker(action->data, item);
    case FLIP_ACTION_SKILL:
        return action->data == SKILL_PROWL && skill_ui_prowl_is_refused(hero)
            ? "Only a master hides in a fight."
            : NULL;
    case FLIP_ACTION_PICK_LOCKS:
        return locks_blocker();
    case FLIP_ACTION_ITEM:
        return use_blocker(item);
    case FLIP_ACTION_WEAPON:
        return weapon_blocker(item);
    case FLIP_ACTION_FIGHT:
        if (combat_critter_is_combat_mode_active(hero) && !combat_can_exit_combat_mode(hero)) {
            return "Your enemies are too close.";
        }
        return NULL;
    case FLIP_ACTION_RELOAD:
        return reload_blocker();
    case FLIP_ACTION_ORDER:
        // Without a follower it's for everyone.
        return action->thing == OBJ_HANDLE_NULL || flip_party_has(action->thing) ? NULL : "They aren't here.";
    default:
        return NULL;
    }
}

// How many action points must be there, or 0 if there are enough. Outside of a fight's
// turns nobody takes any, and what's left is only from the last one.
static int missing_points(const FlipAction* action, int64_t item)
{
    int draw = points_to_draw(action, item);
    int points = draw + points_to_get_up(action) + points_to_do(action, item);

    if (!flip_fight_is_on()) {
        return 0;
    }

    // Loading can be spread over several turns.
    if (action->kind == FLIP_ACTION_RELOAD) {
        points = SDL_min(points, 1);
    }

    // Being tired makes up for a missing point, but not for drawing something.
    return combat_can_pay_action_points(player_get_local_pc_obj(), points) && draw <= combat_action_points_get()
        ? 0
        : points;
}

void flip_action_blocker(const FlipAction* action, char* reason, size_t size)
{
    flip_action_blocker_with(action, flip_action_item(action), reason, size);
}

void flip_action_blocker_with(const FlipAction* action, int64_t item, char* reason, size_t size)
{
    const char* words = flip_hero_blocker();
    int points;

    // Leaving a fight's turns is possible at any time.
    if (action->kind == FLIP_ACTION_TURNS) {
        words = NULL;
    }

    if (words == NULL && is_with_item(action) && item == OBJ_HANDLE_NULL) {
        words = "You have none left.";
    }
    if (words == NULL) {
        words = own_blocker(action, item);
    }

    SDL_strlcpy(reason, words != NULL ? words : "", size);
    if (words != NULL) {
        return;
    }

    points = missing_points(action, item);
    if (points > 0) {
        SDL_snprintf(reason, size, "Needs %d action points, you have %d.", points, combat_action_points_get());
    }
}

// ----- Showing it -----

static tig_art_id_t interface_art(int number)
{
    tig_art_id_t art_id;

    if (number < 0 || tig_art_interface_id_create(number, 0, 0, 0, &art_id) != TIG_OK) {
        return TIG_ART_ID_INVALID;
    }

    return art_id;
}

static tig_art_id_t item_art(int64_t item)
{
    return (tig_art_id_t)obj_field_int32_get(item, OBJ_F_ITEM_INV_AID);
}

static void fill_spell(FlipPickerEntry* entry, int spell)
{
    SDL_strlcpy(entry->name, spell_name(spell), sizeof(entry->name));
    entry->icon = interface_art(spell_icon(spell));
}

static int count_items(const FlipAction* action)
{
    int64_t* items;
    int count = item_list_get(player_get_local_pc_obj(), &items);
    int fitting = 0;
    int index;

    for (index = 0; index < count; index++) {
        fitting += fits(action, items[index]);
    }
    item_list_free(items);

    return fitting;
}

static void fill_item(FlipPickerEntry* entry, const FlipAction* action, int64_t item)
{
    int count = count_items(action);

    flip_describe_name(item, entry->name, sizeof(entry->name));
    entry->icon = item_art(item);
    entry->icon_on_light = true;
    if (count > 1) {
        SDL_snprintf(entry->count, sizeof(entry->count), "%d", count);
    }
}

static void fill_weapon(FlipPickerEntry* entry, const FlipAction* action, int64_t weapon)
{
    int64_t hero = player_get_local_pc_obj();
    char words[32];

    if (weapon != OBJ_HANDLE_NULL) {
        fill_item(entry, action, weapon);
        entry->count[0] = '\0';
        if (flip_fight_counts_points()) {
            SDL_snprintf(words, sizeof(words), "%d AP an attack", combat_weapon_attack_cost(hero, weapon));
            add_words(entry->note, sizeof(entry->note), words);
        }
    } else {
        SDL_strlcpy(entry->name, "Bare hands", sizeof(entry->name));
    }

    entry->on = is_in_hand(weapon);
}

static void fill_aim(FlipPickerEntry* entry, int part)
{
    static const char* const names[] = { "Anywhere", "Head", "Arms", "Legs" };

    SDL_strlcpy(entry->name, names[part], sizeof(entry->name));
    entry->icon = interface_art(called_shot_art_for(part));
    entry->on = called_shot_selection() == part;
    if (part != HIT_LOC_TORSO) {
        SDL_snprintf(entry->note, sizeof(entry->note), "%+d%% to hit", combat_hit_loc_penalty(part));
    }
}

static void fill(FlipPickerEntry* entry, const FlipAction* action, int64_t item)
{
    int64_t hero = player_get_local_pc_obj();

    switch (action->kind) {
    case FLIP_ACTION_SPELL:
    case FLIP_ACTION_ITEM_SPELL:
        fill_spell(entry, action->data);
        break;
    case FLIP_ACTION_END_SPELL:
        fill_spell(entry, (int)action->thing);
        SDL_strlcpy(entry->note, "kept up", sizeof(entry->note));
        entry->on = true;
        break;
    case FLIP_ACTION_SKILL:
        SDL_strlcpy(entry->name, skill_ui_name(action->data), sizeof(entry->name));
        entry->icon = interface_art(skill_ui_icon_art_num(action->data));
        entry->on = action->data == SKILL_PROWL && critter_is_concealed(hero);
        break;
    case FLIP_ACTION_PICK_LOCKS:
        SDL_strlcpy(entry->name, tech_skill_name(TECH_SKILL_PICK_LOCKS), sizeof(entry->name));
        entry->icon = item_art(proto_get_by_description(BP_LOCKPICKS));
        entry->icon_on_light = true;
        break;
    case FLIP_ACTION_ITEM:
    case FLIP_ACTION_THROW:
        fill_item(entry, action, item);
        break;
    case FLIP_ACTION_WEAPON:
        fill_weapon(entry, action, item);
        break;
    case FLIP_ACTION_AIM:
        fill_aim(entry, action->data);
        break;
    case FLIP_ACTION_FIGHT:
        SDL_strlcpy(entry->name,
            combat_critter_is_combat_mode_active(hero) ? "Leave the fight" : "Get ready to fight",
            sizeof(entry->name));
        break;
    case FLIP_ACTION_TURNS:
        SDL_strlcpy(entry->name,
            combat_is_turn_based() ? "Fight in real time" : "Fight in turns",
            sizeof(entry->name));
        break;
    case FLIP_ACTION_RELOAD:
        SDL_strlcpy(entry->name, reload_wielded_is_jammed(hero) ? "Clear the jam" : "Reload", sizeof(entry->name));
        break;
    case FLIP_ACTION_ORDER:
        SDL_strlcpy(entry->name, follower_ui_order_name(action->data), sizeof(entry->name));
        break;
    default:
        break;
    }
}

static bool is_added(const FlipPicker* picker, const FlipAction* action)
{
    int index;

    for (index = 0; index < picker->count; index++) {
        FlipAction added = flip_action_of(&(picker->entries[index]));

        if (flip_action_is_same(&added, action)) {
            return true;
        }
    }

    return false;
}

static bool is_kept_up(const FlipAction* action)
{
    return spell_ui_maintain_spell(action->data) == (int)action->thing;
}

void flip_action_add(FlipPicker* picker, const FlipAction* action)
{
    int64_t item;
    FlipPickerEntry* entry;

    if (is_added(picker, action) || (action->kind == FLIP_ACTION_END_SPELL && !is_kept_up(action))) {
        return;
    }

    item = flip_action_item(action);
    if (is_with_item(action) && item == OBJ_HANDLE_NULL) {
        return;
    }

    entry = flip_picker_add(picker, action->kind, action->data, action->thing);
    if (entry == NULL) {
        return;
    }

    fill(entry, action, item);
    write_cost(action, item, entry->note, sizeof(entry->note));
    flip_action_blocker(action, entry->reason, sizeof(entry->reason));
    entry->favorite = flip_favorite_is(action);
}

void flip_action_cost(const FlipAction* action, char* text, size_t size)
{
    flip_action_cost_with(action, flip_action_item(action), text, size);
}

void flip_action_cost_with(const FlipAction* action, int64_t item, char* text, size_t size)
{
    text[0] = '\0';
    write_cost(action, item, text, size);
}

void flip_action_explain(const FlipAction* action, char* text, size_t size)
{
    int64_t item = flip_action_item(action);

    text[0] = '\0';

    switch (action->kind) {
    case FLIP_ACTION_SPELL:
    case FLIP_ACTION_ITEM_SPELL:
        flip_describe_spell(action->data, text, size);
        break;
    case FLIP_ACTION_END_SPELL:
        SDL_strlcpy(text, "You're keeping this spell up, which tires you. A ends it.", size);
        break;
    case FLIP_ACTION_SKILL:
        flip_describe_skill(action->data, text, size);
        break;
    case FLIP_ACTION_PICK_LOCKS:
        SDL_strlcpy(text, tech_skill_description(TECH_SKILL_PICK_LOCKS), size);
        break;
    case FLIP_ACTION_ITEM:
    case FLIP_ACTION_THROW:
    case FLIP_ACTION_WEAPON:
        if (item != OBJ_HANDLE_NULL) {
            flip_item_explain(item, flip_hero(), text, size);
        }
        break;
    case FLIP_ACTION_TURNS:
        SDL_strlcpy(text,
            "In turns, everyone moves one after the other and has a number of action points for it. "
            "In real time, everyone moves at once.",
            size);
        break;
    case FLIP_ACTION_FIGHT:
        SDL_strlcpy(text, "Weapons drawn, or put away again. You can't talk to anybody while they're drawn.", size);
        break;
    case FLIP_ACTION_ORDER:
        SDL_strlcpy(text, follower_ui_order_meaning(action->data), size);
        break;
    default:
        break;
    }
}

// ----- Doing it -----

static void remember(const FlipAction* action)
{
    int index;

    switch (action->kind) {
    case FLIP_ACTION_SPELL:
        // The engine keeps the last two itself, and saves them with the game.
        hotkey_ui_add_recent_action(HOTKEY_SPELL, action->data, OBJ_HANDLE_NULL);
        break;
    case FLIP_ACTION_SKILL:
        hotkey_ui_add_recent_action(HOTKEY_SKILL, action->data, OBJ_HANDLE_NULL);
        break;
    case FLIP_ACTION_ITEM_SPELL:
    case FLIP_ACTION_ITEM:
    case FLIP_ACTION_THROW:
        break;
    default:
        return;
    }

    // It moves to the front, from wherever it was.
    for (index = 0; index < recent_count; index++) {
        if (flip_action_is_same(&(recent[index]), action)) {
            break;
        }
    }
    if (index == recent_count) {
        recent_count = SDL_min(recent_count + 1, FLIP_MAX_RECENT);
        index = recent_count - 1;
    }
    for (; index > 0; index--) {
        recent[index] = recent[index - 1];
    }
    recent[0] = *action;
}

// The same as pressing a hotkey with it.
static void start_hotkey(HotkeyType type, int data, int64_t item)
{
    Hotkey hotkey = { 0 };

    hotkey.type = type;
    hotkey.data = data;
    if (item != OBJ_HANDLE_NULL) {
        object_ref_init(item, &(hotkey.item_obj));
    }
    intgame_hotkey_activate(&hotkey);
}

static void start_weapon(int64_t weapon)
{
    int64_t held = item_wield_get(player_get_local_pc_obj(), ITEM_INV_LOC_WEAPON);

    if (weapon != OBJ_HANDLE_NULL) {
        // The hotkeys put the old one away first, and may leave the hand empty.
        item_wield_set(weapon, ITEM_INV_LOC_WEAPON);
    } else if (held != OBJ_HANDLE_NULL) {
        item_unequip(held);
    }
}

static void start_item(int64_t item)
{
    // The original's window can put clothes on a hotkey, which puts them on.
    if (obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_ARMOR) {
        start_hotkey(HOTKEY_ITEM, 0, item);
        return;
    }

    // A hotkey would take any other with the same prototype.
    intgame_mode_set(INTGAME_MODE_MAIN);
    item_use_on_obj(player_get_local_pc_obj(), item, OBJ_HANDLE_NULL);
}

static void start(const FlipAction* action);

// What was asked about before losing a thing that the story needs.
static FlipAction asked;

static void start_asked(void)
{
    start(&asked);
}

void flip_action_start(const FlipAction* action)
{
    int64_t item = flip_action_item(action);
    bool eaten = action->kind == FLIP_ACTION_ITEM && item != OBJ_HANDLE_NULL && flip_story_is_eaten(item);
    bool thrown = action->kind == FLIP_ACTION_THROW && item != OBJ_HANDLE_NULL;

    asked = *action;
    if ((eaten || thrown) && flip_story_asks(item, thrown ? "Throw it" : "Use it up", start_asked)) {
        return;
    }

    start(action);
}

static void start(const FlipAction* action)
{
    FlipAction started = *action;
    int64_t item = flip_action_item(action);
    char reason[80];

    // The game went on since the panel was filled.
    flip_action_blocker(action, reason, sizeof(reason));
    if (reason[0] != '\0') {
        return;
    }

    remember(&started);

    switch (started.kind) {
    case FLIP_ACTION_SPELL:
        start_hotkey(HOTKEY_SPELL, started.data, OBJ_HANDLE_NULL);
        break;
    case FLIP_ACTION_ITEM_SPELL:
        start_weapon(item);
        if (is_in_hand(item)) {
            start_hotkey(HOTKEY_ITEM_SPELL, started.data, item);
        }
        break;
    case FLIP_ACTION_END_SPELL:
        if (is_kept_up(&started)) {
            spell_ui_maintain_click(started.data);
        }
        break;
    case FLIP_ACTION_SKILL:
        start_hotkey(HOTKEY_SKILL, started.data, OBJ_HANDLE_NULL);
        break;
    case FLIP_ACTION_PICK_LOCKS:
        start_item(flip_lockpicks());
        break;
    case FLIP_ACTION_ITEM:
        start_item(item);
        break;
    case FLIP_ACTION_THROW:
        flip_aim_throw(item);
        break;
    case FLIP_ACTION_WEAPON:
        start_weapon(item);
        break;
    case FLIP_ACTION_AIM:
        called_shot_select(started.data);
        break;
    case FLIP_ACTION_FIGHT:
        flip_opening_is_ours();
        intgame_mode_action("combat-mode");
        break;
    case FLIP_ACTION_TURNS:
        intgame_mode_action("turn-based");
        break;
    case FLIP_ACTION_RELOAD:
        intgame_mode_action("reload");
        break;
    case FLIP_ACTION_ORDER:
        follower_ui_order(started.thing, started.data);
        break;
    default:
        break;
    }
}

bool flip_action_recent(int index, FlipAction* action)
{
    if (index >= recent_count) {
        return false;
    }

    *action = recent[index];
    return true;
}

void flip_action_forget_recent(void)
{
    recent_count = 0;
}
