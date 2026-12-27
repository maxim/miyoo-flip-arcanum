#include "flip/aimed.h"

#include "flip/fight.h"
#include "flip/items.h"
#include "flip/locks.h"
#include "flip/pointer.h"
#include "flip/things.h"
#include "game/ai.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/item.h"
#include "game/location.h"
#include "game/magictech.h"
#include "game/mt_item.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/script.h"
#include "game/skill.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/tile.h"
#include "game/trap.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/item_ui.h"
#include "ui/skill_ui.h"
#include "ui/spell_ui.h"

// ----- What's being aimed -----

static int64_t thrown;

void flip_aimed_throw(int64_t item)
{
    thrown = item;
}

// It may have been sold, stolen or used up while it was waiting.
static bool is_carried(int64_t item)
{
    int64_t owner;

    return obj_handle_is_valid(item)
        && (obj_field_int32_get(item, OBJ_F_FLAGS) & (OF_DESTROYED | OF_OFF)) == 0
        && item_parent(item, &owner)
        && owner == flip_hero();
}

FlipAimKind flip_aimed_kind(void)
{
    if (thrown != OBJ_HANDLE_NULL && !is_carried(thrown)) {
        thrown = OBJ_HANDLE_NULL;
    }

    if (thrown != OBJ_HANDLE_NULL) {
        return AIM_THROW;
    }

    switch (intgame_mode_get()) {
    case INTGAME_MODE_SPELL:
        return AIM_SPELL;
    case INTGAME_MODE_SKILL:
        return AIM_SKILL;
    case INTGAME_MODE_ITEM:
        return AIM_ITEM;
    case INTGAME_MODE_FOLLOWER:
        return AIM_ORDER;
    case INTGAME_MODE_MAIN:
        return inven_ui_drag_item_obj_get() != OBJ_HANDLE_NULL ? AIM_DRAGGED : AIM_NOTHING;
    default:
        return AIM_NOTHING;
    }
}

static bool is_throw(FlipAimKind kind)
{
    return kind == AIM_THROW || kind == AIM_DRAGGED;
}

static void say_what(FlipAimed* aim, const char* verb, const char* name)
{
    SDL_strlcpy(aim->verb, verb, sizeof(aim->verb));
    SDL_strlcpy(aim->name, name, sizeof(aim->name));
}

bool flip_aimed_is_grenade(int64_t item)
{
    return item != OBJ_HANDLE_NULL
        && obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_GENERIC
        && (obj_field_int32_get(item, OBJ_F_GENERIC_FLAGS) & OGF_IS_GRENADE) != 0;
}

static int spell_in(int64_t item)
{
    int spell = item != OBJ_HANDLE_NULL ? mt_item_spell(item, 0) : -1;

    return spell >= 0 && spell < MT_SPELL_COUNT ? spell : -1;
}

// As the engine decides it, in `item_use_on_obj`.
static bool is_magical(int64_t item)
{
    return obj_field_int32_get(item, OBJ_F_ITEM_SPELL_MANA_STORE) != 0
        || (obj_field_int32_get(item, OBJ_F_ITEM_FLAGS) & OIF_IS_MAGICAL) != 0;
}

// What the game's rules say of a spell is for its engine, and says who minds it. Some
// are marked as neither for nor against anybody, and Bonds of Magick as a favor. Here
// it's about whom somebody means with them, as their descriptions have it.
static bool is_against(int spell)
{
    switch (spell) {
    case SPELL_CHARM:
    case SPELL_CHARM_BEAST:
    case SPELL_ENTANGLE:
    case SPELL_SHRINK:
    case SPELL_BONDS_OF_MAGICK:
    case SPELL_DISPERSE_MAGICK:
    case SPELL_READ_AURA:
        return true;
    default:
        return false;
    }
}

bool flip_aimed_is_for_enemies(const FlipAimed* aim)
{
    return aim->harms || aim->is_against;
}

// Reading an aura does nothing to anybody, and the hero may want to be rid of a curse.
bool flip_aimed_is_bad_for_ours(const FlipAimed* aim, int64_t obj)
{
    return aim->is_against
        && aim->spell != SPELL_READ_AURA
        && flip_is_ours(obj)
        && !(aim->spell == SPELL_DISPERSE_MAGICK && obj == flip_hero());
}

static bool is_helpful(int spell)
{
    unsigned int kind = magictech_spells[spell].flags & (MAGICTECH_FRIENDLY | MAGICTECH_AGGRESSIVE);

    switch (spell) {
    case SPELL_BODY_OF_AIR:
    case SPELL_BODY_OF_STONE:
    case SPELL_BODY_OF_FIRE:
    case SPELL_BODY_OF_WATER:
    case SPELL_RESIST_MAGICK:
    case SPELL_DWEOMER_SHIELD:
    case SPELL_BLUR_SIGHT:
    case SPELL_ILLUMINATE:
        return true;
    default:
        return kind == MAGICTECH_FRIENDLY && !is_against(spell);
    }
}

static bool is_bandage(int64_t item)
{
    return obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_GENERIC
        && (obj_field_int32_get(item, OBJ_F_GENERIC_FLAGS) & OGF_IS_HEALING_ITEM) != 0;
}

static void find_spell(FlipAimed* aim)
{
    int64_t source = spell_ui_selected_source();
    bool from_item = source != flip_hero();

    aim->source = source;

    aim->spell = spell_ui_selected_spell();
    aim->points = combat_spell_cast_cost(flip_hero(), aim->spell, from_item ? source : OBJ_HANDLE_NULL);
    aim->energy = from_item ? 0 : flip_spell_fatigue(aim->spell);
    aim->range = magictech_get_range(aim->spell);
    aim->harms = magictech_is_aggressive(aim->spell);
    aim->is_against = is_against(aim->spell);
    aim->helps = is_helpful(aim->spell);
    say_what(aim, "Cast", magictech_spell_name(aim->spell));
}

static void find_skill(FlipAimed* aim)
{
    int type = skill_ui_current_type_get();

    aim->points = skill_ui_cost(flip_hero(), type);
    // Repairing also works from the ground.
    aim->gets_up = skill_ui_skill(type) != SKILL_REPAIR;
    aim->disarms = skill_ui_skill(type) == SKILL_DISARM_TRAPS;
    aim->helps = skill_ui_skill(type) == SKILL_HEAL;
    say_what(aim, "Use", skill_ui_name(type));
}

static void find_item(FlipAimed* aim, int64_t item)
{
    char name[64] = "";

    aim->item = item;
    if (item == OBJ_HANDLE_NULL) {
        return;
    }

    flip_thing_name(item, name, sizeof(name));
    aim->spell = spell_in(item);
    aim->on_ground = !is_throw(aim->kind) && trap_is_trap_device(item);
    aim->harms = is_throw(aim->kind) || (aim->spell >= 0 && magictech_is_aggressive(aim->spell));
    aim->is_against = is_against(aim->spell);

    aim->helps = !aim->harms && !aim->on_ground
        && (is_bandage(item) || obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_FOOD
            || (aim->spell >= 0 && is_helpful(aim->spell)));

    if (is_throw(aim->kind) || flip_aimed_is_grenade(item)) {
        aim->gets_up = false;
        aim->points = combat_throw_cost(flip_hero());
        aim->range = item_throwing_distance(item, flip_hero());
        say_what(aim, "Throw", name);
    } else if (aim->on_ground) {
        // The engine only asks for the steps to there.
        aim->points = 0;
        say_what(aim, "Set", name);
    } else {
        aim->points = combat_use_item_cost(flip_hero(), item);
        say_what(aim, "Use", name);
        if (aim->spell >= 0 && is_magical(item)) {
            aim->source = item;
            aim->range = magictech_get_range(aim->spell);
        }
    }
}

void flip_aimed_find(FlipAimed* aim)
{
    SDL_zerop(aim);
    aim->kind = flip_aimed_kind();
    aim->spell = -1;
    aim->gets_up = aim->kind != AIM_ORDER;

    switch (aim->kind) {
    case AIM_SPELL:
        find_spell(aim);
        break;
    case AIM_SKILL:
        find_skill(aim);
        break;
    case AIM_ITEM:
        find_item(aim, item_ui_selected_item());
        break;
    case AIM_DRAGGED:
        find_item(aim, inven_ui_drag_item_obj_get());
        break;
    case AIM_THROW:
        find_item(aim, thrown);
        break;
    case AIM_ORDER:
        aim->harms = (target_flags_get() & TGT_OBJECT) != 0;
        aim->on_ground = !aim->harms;
        say_what(aim, aim->harms ? "Attack" : "Go there", "");
        break;
    default:
        break;
    }
}

// ----- What can be aimed at -----

// A trap the hero knows of, or something that may hide one.
static bool may_be_trapped(int64_t obj)
{
    int type = obj_field_int32_get(obj, OBJ_F_TYPE);

    return type == OBJ_TYPE_TRAP || type == OBJ_TYPE_PORTAL || type == OBJ_TYPE_CONTAINER;
}

static bool has_shut_lock(int64_t obj)
{
    return object_is_lockable(obj) && object_locked_get(obj);
}

// What `target_pick` keeps the mouse from finding.
static bool is_left_out(const FlipAimed* aim, int64_t obj)
{
    uint64_t flags = target_flags_get();

    if (is_throw(aim->kind) || aim->kind == AIM_SKILL) {
        return obj == flip_hero() || (aim->disarms && !may_be_trapped(obj));
    }

    // The engine would try them on people and stones too, for nothing.
    if (aim->kind == AIM_ITEM && flip_is_lockpick(aim->item) && !has_shut_lock(obj)) {
        return true;
    }

    // The engine would send followers after bodies and things on the ground.
    if (aim->kind == AIM_ORDER) {
        return flip_is_ours(obj)
            || obj_type_is_item(obj_field_int32_get(obj, OBJ_F_TYPE))
            || (flip_is_critter(obj) && critter_is_dead(obj));
    }

    return ((flags & TGT_OBJ_NO_SELF) != 0 && obj == flip_hero())
        || ((flags & TGT_NON_PARTY_CRITTERS) != 0 && flip_is_ours(obj))
        || ((flags & TGT_OBJ_NO_ST_CRITTER_DEAD) != 0 && flip_is_critter(obj) && critter_is_dead(obj));
}

// A trap or a charge, for the ground or for a door or chest.
static bool is_set_down(const FlipAimed* aim)
{
    return aim->kind == AIM_ITEM && aim->on_ground;
}

// As `trap_use_on_obj` decides it. A charge only goes on the ground there, and
// what's locked by a script of its own takes no trap.
static bool takes_trap(int64_t trap, int64_t obj)
{
    int type = obj_field_int32_get(obj, OBJ_F_TYPE);
    bool is_charge = obj_field_int32_get(trap, OBJ_F_ITEM_SPELL_2) != 10000;

    return (type == OBJ_TYPE_PORTAL || type == OBJ_TYPE_CONTAINER)
        && (is_charge || !flip_has_script(obj, SAP_USE));
}

// Asks the engine. It may take the tile instead of whoever stands on it.
bool flip_aimed_at(const FlipAimed* aim, int64_t obj, TargetDescriptor* descriptor)
{
    S4F2680 question = { 0 };

    if (is_left_out(aim, obj)) {
        return false;
    }

    target_descriptor_set_obj(descriptor, obj);
    if (is_throw(aim->kind)) {
        return flip_is_critter(obj) && !critter_is_dead(obj);
    }

    if (is_set_down(aim)) {
        return takes_trap(aim->item, obj);
    }

    question.field_0 = flip_hero();
    question.field_8 = flip_hero();
    question.td = descriptor;
    return target_is_valid(&question);
}

// Two may lie on one tile, and the hero may know of only one.
static bool find_trap_at(int64_t loc, TargetDescriptor* descriptor)
{
    ObjectList traps;
    ObjectNode* node;
    bool found = false;

    object_list_location(loc, OBJ_TM_TRAP, &traps);
    for (node = traps.head; node != NULL && !found; node = node->next) {
        if (trap_is_spotted(flip_hero(), node->obj)) {
            target_descriptor_set_obj(descriptor, node->obj);
            found = true;
        }
    }
    object_list_destroy(&traps);

    return found;
}

bool flip_aimed_at_pointer(const FlipAimed* aim, TargetDescriptor* descriptor)
{
    SDL_FPoint pointer = flip_pointer_position();
    int64_t loc;

    if (is_set_down(aim)) {
        int64_t under = object_hover_obj_get();

        if (under != OBJ_HANDLE_NULL && flip_aimed_at(aim, under, descriptor)) {
            return true;
        }
        if (!location_at((int)pointer.x, (int)pointer.y, &loc) || tile_is_blocking(loc, false)) {
            return false;
        }
        target_descriptor_set_loc(descriptor, loc);
        return true;
    }

    if (is_throw(aim->kind)) {
        int64_t under = object_hover_obj_get();

        if (under != OBJ_HANDLE_NULL && flip_aimed_at(aim, under, descriptor)) {
            return true;
        }
        if (!location_at((int)pointer.x, (int)pointer.y, &loc)) {
            return false;
        }
        target_descriptor_set_loc(descriptor, loc);
        return true;
    }

    if (!target_pick_at_screen_xy((int)pointer.x, (int)pointer.y, descriptor, true)) {
        return false;
    }

    // The engine takes a tile for a skill, and then does nothing with it.
    if (aim->kind == AIM_SKILL && descriptor->is_loc) {
        return aim->disarms && find_trap_at(descriptor->loc, descriptor);
    }

    return descriptor->is_loc || !is_left_out(aim, descriptor->obj);
}

bool flip_aimed_is_seen(const FlipAimed* aim, const TargetDescriptor* descriptor)
{
    MagicTechInvocation invocation;

    // Too far for the magic in an item, the hero walks up to them first.
    if (aim->source == OBJ_HANDLE_NULL || flip_aimed_steps(aim, descriptor) > 0) {
        return true;
    }

    magictech_invocation_init(&invocation, aim->source, aim->spell);
    if (descriptor->is_loc) {
        invocation.target_loc = descriptor->loc;
    } else {
        object_ref_init(descriptor->obj, &(invocation.target_obj));
    }

    return magictech_check_los(&invocation);
}

// As `combat_attack` decides it for whatever flies.
int64_t flip_aimed_in_the_way(const FlipAimed* aim, const TargetDescriptor* descriptor)
{
    int64_t loc = descriptor->is_loc ? descriptor->loc : flip_place_of(descriptor->obj);
    int64_t blocker;

    if (!is_throw(aim->kind) && !flip_aimed_is_grenade(aim->item)) {
        return OBJ_HANDLE_NULL;
    }

    ai_line_of_fire_cost(flip_hero(), loc, &blocker);

    return !descriptor->is_loc && blocker == descriptor->obj ? OBJ_HANDLE_NULL : blocker;
}

// Whether the hero has to stand beside it, as `item_ui_apply` decides it.
static bool needs_to_be_near(const FlipAimed* aim, const TargetDescriptor* descriptor)
{
    if (aim->kind != AIM_ITEM || flip_aimed_is_grenade(aim->item)) {
        return false;
    }

    if (descriptor->is_loc) {
        return aim->on_ground;
    }

    return (obj_field_int32_get(aim->item, OBJ_F_ITEM_FLAGS) & OIF_NO_RANGED_USE) != 0
        || (aim->source != OBJ_HANDLE_NULL && object_dist(flip_hero(), descriptor->obj) > aim->range);
}

int flip_aimed_steps(const FlipAimed* aim, const TargetDescriptor* descriptor)
{
    static int64_t from;
    static int64_t to;
    static int steps;
    int64_t here = flip_place_of(flip_hero());
    int64_t loc = descriptor->is_loc ? descriptor->loc : flip_place_of(descriptor->obj);

    if (!needs_to_be_near(aim, descriptor) || location_dist(here, loc) <= 1) {
        return 0;
    }

    // It's asked for at every frame, and finding the way takes a while.
    if (here != from || loc != to) {
        from = here;
        to = loc;
        steps = anim_straight_path_length_to_tile(flip_hero(), loc);
    }

    return steps > 0 ? steps : -1;
}

// ----- Whether it's any use -----

static bool is_poisoned(int64_t obj)
{
    return stat_level_get(obj, STAT_POISON_LEVEL) > 0;
}

static bool is_hurt(int64_t obj)
{
    return object_hp_current(obj) < object_hp_max(obj);
}

// What this part of a healing spell is for. The engine calls fatigue "magic" here.
static const char* waste_of_healing(const MagicTechComponentInfo* part, int64_t obj)
{
    switch (part->data.heal.damage_type) {
    case DAMAGE_TYPE_FATIGUE:
        return critter_fatigue_damage_get(obj) > 0 ? NULL : "Not tired";
    case DAMAGE_TYPE_POISON:
        return is_poisoned(obj) ? NULL : "Not poisoned";
    default:
        return is_hurt(obj) ? NULL : "Not hurt";
    }
}

static bool heals_with(const MagicTechComponentInfo* part, unsigned int flags)
{
    return part->type == MTC_HEAL && (part->data.heal.damage_flags & flags) != 0;
}

static bool raises_the_dead(int spell)
{
    const MagicTechInfo* info = &(magictech_spells[spell]);
    int action;
    int index;

    for (action = 0; action < MAGICTECH_ACTION_COUNT; action++) {
        for (index = 0; index < info->components[action].cnt; index++) {
            if (heals_with(&(info->components[action].entries[index]), CDF_RESURRECT | CDF_REANIMATE)) {
                return true;
            }
        }
    }

    return false;
}

// Only if healing is all it does, and all at once. What goes on for a while may
// well be meant for the next fight.
static bool only_heals(const MagicTechInfo* info)
{
    const MagicTechComponentList* parts = &(info->components[MAGICTECH_ACTION_BEGIN]);
    bool heals = false;
    int index;

    if (info->components[MAGICTECH_ACTION_MAINTAIN].cnt > 0
        || info->components[MAGICTECH_ACTION_CALLBACK].cnt > 0
        || info->components[MAGICTECH_ACTION_END].cnt > 0) {
        return false;
    }

    for (index = 0; index < parts->cnt; index++) {
        const MagicTechComponentInfo* part = &(parts->entries[index]);

        // Such as one that also heals scars, or raises the dead.
        if (heals_with(part, ~CDF_SCALE)) {
            return false;
        }
        if (part->type != MTC_HEAL && part->type != MTC_EYECANDY && part->type != MTC_NOOP) {
            return false;
        }
        heals = heals || part->type == MTC_HEAL;
    }

    return heals;
}

const char* flip_spell_waste(int spell, int64_t obj)
{
    const MagicTechInfo* info = &(magictech_spells[spell]);
    const MagicTechComponentList* parts = &(info->components[MAGICTECH_ACTION_BEGIN]);
    uint64_t wanted = info->target_params[MAGICTECH_ACTION_BEGIN].tgt;
    const char* waste = NULL;
    int index;

    if (!flip_is_critter(obj)) {
        return NULL;
    }

    if (critter_is_dead(obj)) {
        return (wanted & TGT_OBJ_NO_ST_CRITTER_DEAD) != 0 ? "Too late" : NULL;
    }
    if ((wanted & TGT_OBJ_DAMAGED) != 0 && !is_hurt(obj)) {
        return "Not hurt";
    }
    if ((wanted & TGT_OBJ_POISONED) != 0 && !is_poisoned(obj)) {
        return "Not poisoned";
    }
    if (!only_heals(info)) {
        return NULL;
    }

    for (index = 0; index < parts->cnt; index++) {
        if (parts->entries[index].type != MTC_HEAL) {
            continue;
        }

        waste = waste_of_healing(&(parts->entries[index]), obj);
        if (waste == NULL) {
            return NULL;
        }
    }

    return waste;
}

const char* flip_aimed_waste(const FlipAimed* aim, const TargetDescriptor* descriptor)
{
    if (!aim->helps || descriptor->is_loc || !flip_is_critter(descriptor->obj)) {
        return NULL;
    }

    if (aim->item != OBJ_HANDLE_NULL) {
        return aim->spell < 0 && critter_is_dead(descriptor->obj)
            ? "Too late"
            : flip_item_waste(aim->item, descriptor->obj);
    }

    if (aim->spell >= 0) {
        return flip_spell_waste(aim->spell, descriptor->obj);
    }

    // The skill that goes with bandages.
    if (critter_is_dead(descriptor->obj)) {
        return "Too late";
    }

    return is_hurt(descriptor->obj) ? NULL : "Not hurt";
}

// As `magictech_charge_fatigue` takes it.
int flip_spell_fatigue(int spell)
{
    int64_t hero = flip_hero();
    int cost = magictech_spell_fatigue_cost(hero, spell);
    int place;

    if ((obj_field_int32_get(hero, OBJ_F_CRITTER_FLAGS) & OCF_FATIGUE_LIMITING) != 0 && cost > 0) {
        cost = SDL_max(cost / 2, 1);
    }

    for (place = FIRST_WEAR_INV_LOC; place <= LAST_WEAR_INV_LOC && cost > 0; place++) {
        int64_t worn = item_wield_get(hero, place);

        if (worn != OBJ_HANDLE_NULL) {
            cost -= SDL_min(obj_field_int32_get(worn, OBJ_F_ITEM_MANA_STORE), cost);
        }
    }

    return cost;
}

// As `magictech_charge_fatigue` decides it: it takes the fatigue, sees that it's
// below zero, and calls the spell off.
bool flip_spell_fails(int spell)
{
    const MagicTechInfo* info = &(magictech_spells[spell]);
    int cost = flip_spell_fatigue(spell);

    return !magictech_can_charge_spell_fatigue(flip_hero(), spell)
        || (cost > 0
            && critter_fatigue_current(flip_hero()) < cost
            && (info->maintenance.period != 0 || info->duration.period == 0));
}

// ----- Who it's for -----

// The part of their health or, for what's against that, of their fatigue that
// somebody has lost.
static int how_badly_off(int64_t obj)
{
    int health = 100 - 100 * object_hp_current(obj) / SDL_max(object_hp_max(obj), 1);
    int fatigue = 100 - 100 * critter_fatigue_current(obj) / SDL_max(critter_fatigue_max(obj), 1);

    return health * 2 + SDL_clamp(fatigue, 0, 100);
}

static bool is_known_trap(int64_t obj)
{
    return obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_TRAP
        || (obj_field_int32_get(obj, OBJ_F_FLAGS) & OF_TRAP_SPOTTED) != 0;
}

// The lower, the likelier.
static int unlikeliness(const FlipAimed* aim, int64_t obj)
{
    int distance = (int)location_dist(flip_place_of(flip_hero()), flip_place_of(obj));
    bool ours = flip_is_ours(obj);

    if (aim->harms) {
        return distance + (flip_is_enemy(obj) ? 0 : 100) + (ours ? 1000 : 0) + (flip_is_behind_wall(obj) ? 50 : 0);
    }

    if (aim->disarms) {
        return distance + (is_known_trap(obj) ? 0 : 100);
    }

    // What helps goes to the hero first, then to whoever of ours needs it most, and to
    // enemies only by hand.
    if (aim->helps && flip_is_critter(obj)) {
        if (ours) {
            return obj == flip_hero() ? 0 : 1000 - how_badly_off(obj);
        }
        return distance + (flip_is_enemy(obj) ? 3000 : 2000);
    }
    if (aim->spell >= 0) {
        bool likely = aim->is_against ? !ours : ours;

        return distance + (likely ? 0 : 100) + (flip_is_behind_wall(obj) ? 50 : 0)
            + (aim->is_against && !flip_is_critter(obj) ? 50 : 0)
            + (aim->is_against && flip_in_combat() && !flip_is_enemy(obj) ? 200 : 0);
    }

    return distance + (ours ? 100 : 0);
}

// `SDL_qsort` passes nothing else on.
static const FlipAimed* sorted_for;

static int by_likeliness(const void* a, const void* b)
{
    const int64_t* first = a;
    const int64_t* second = b;
    int difference = unlikeliness(sorted_for, *first) - unlikeliness(sorted_for, *second);

    if (difference != 0) {
        return difference;
    }

    return *first < *second ? -1 : *first > *second;
}

// What harms is for people, and not for plants and chests. They can still be pointed
// at. And the dead only matter to what's for them.
static bool is_choice(const FlipAimed* aim, int64_t obj)
{
    TargetDescriptor descriptor;
    bool for_the_dead = (target_flags_get() & TGT_OBJ_ST_CRITTER_DEAD) != 0;

    if (aim->harms && !flip_is_critter(obj)) {
        return false;
    }

    if ((aim->harms || aim->helps) && !for_the_dead && flip_is_critter(obj) && critter_is_dead(obj)
        && !(aim->spell >= 0 && raises_the_dead(aim->spell))) {
        return false;
    }

    if (flip_is_out_of_reach(obj)) {
        return false;
    }

    return flip_aimed_at(aim, obj, &descriptor);
}

static bool any_enemy(const int64_t* choices, int count)
{
    int index;

    for (index = 0; index < count; index++) {
        if (flip_is_enemy(choices[index])) {
            return true;
        }
    }

    return false;
}

// Going through the attackers with what harms mustn't end with somebody who only
// stands by, or with one of ours. The pointer still gets to everybody.
static int leave_out_bystanders(const FlipAimed* aim, int64_t* choices, int count)
{
    int kept = 0;
    int index;

    if (!aim->harms || !flip_in_combat() || !any_enemy(choices, count)) {
        return count;
    }

    for (index = 0; index < count; index++) {
        if (flip_is_enemy(choices[index])) {
            choices[kept++] = choices[index];
        }
    }

    return kept;
}

int flip_aimed_choices(const FlipAimed* aim, int64_t* choices)
{
    static FlipThing things[FLIP_MAX_THINGS];
    int around = flip_things_around(things, FLIP_MAX_THINGS);
    int count = 0;
    int index;

    if (aim->on_ground && !is_set_down(aim)) {
        return 0;
    }

    if (is_choice(aim, flip_hero())) {
        choices[count++] = flip_hero();
    }
    for (index = 0; index < around; index++) {
        if (is_choice(aim, things[index].obj)) {
            choices[count++] = things[index].obj;
        }
    }

    count = leave_out_bystanders(aim, choices, count);
    sorted_for = aim;
    SDL_qsort(choices, count, sizeof(*choices), by_likeliness);
    return count;
}
