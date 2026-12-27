#include "flip/aim.h"

#include <stdio.h>
#include <string.h>

#include "flip/action.h"
#include "flip/aimed.h"
#include "flip/area.h"
#include "flip/camera.h"
#include "flip/choosing.h"
#include "flip/fight.h"
#include "flip/fightlog.h"
#include "flip/guide.h"
#include "flip/items.h"
#include "flip/notice.h"
#include "flip/opening.h"
#include "flip/paint.h"
#include "flip/pointer.h"
#include "flip/strip.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/tiles.h"
#include "flip/view.h"
#include "flip/walk.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/item.h"
#include "game/location.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/skill.h"
#include "game/target.h"
#include "ui/combat_ui.h"
#include "ui/follower_ui.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/item_ui.h"
#include "ui/skill_ui.h"
#include "ui/spell_ui.h"

// How long A waits for the hero to finish something else, in seconds.
#define WAIT_SECONDS 1.5f

// Getting up alone takes nearly that long.
#define GET_UP_SECONDS 4.0f

// Everything on the screen is nearer than this, so there's no limit to show.
#define NO_RANGE 30

// How far above their feet the pointer is on somebody.
#define ABOVE_FEET 14.0f

// What `target_pick` asks `object_at_screen_pos` for.
#define OBJECTS_FOR_POINTER 0x03

static FlipAimed aim;

// Whom the pointer stays on, until a stick moves it. OBJ_HANDLE_NULL when it's
// free.
static int64_t held_on;

// Or the tile it was put on, or NO_TILE.
#define NO_TILE -1
static int64_t held_tile = NO_TILE;

// What A would do now.
static TargetDescriptor pointed_at;
static bool is_valid;
static FlipArea area;

// What a throw would hit before it gets there, or OBJ_HANDLE_NULL.
static int64_t in_the_way;

// What A was pressed on while the hero still does something, and how much longer
// that counts.
static TargetDescriptor meant;
static float wait_seconds;

// Everything that can be aimed at, the likeliest first.
static int64_t choices[FLIP_MAX_CHOICES];
static int choice_count;

// Whether it could also be for something the hero carries.
static bool has_carried;

// The guide or the list of the pack is on top of it. Then it stays where it was.
static bool is_covered;
static SDL_FPoint covered_spot;

bool flip_aim_is_on(void)
{
    bool is_on = flip_hero() != OBJ_HANDLE_NULL && flip_aimed_kind() != AIM_NOTHING;

    // The next one is aimed anew.
    if (!is_on) {
        is_covered = false;
    }

    return is_on;
}

// ----- What in the pack it could be for -----

bool flip_aim_is_for_pack(void)
{
    return (aim.kind == AIM_SPELL || aim.kind == AIM_SKILL || aim.kind == AIM_ITEM)
        && (target_flags_get() & TGT_OBJ_INVEN) != 0;
}

// The engine would take anything, and then do nothing to it.
static bool needs_it(int64_t item)
{
    if (aim.kind == AIM_SKILL) {
        return skill_ui_skill(skill_ui_current_type_get()) == SKILL_REPAIR && flip_item_is_damaged(item);
    }

    return flip_item_needs_spell(item, aim.spell);
}

bool flip_aim_fits(int64_t item)
{
    TargetDescriptor descriptor;

    // Some spells would take the tile instead.
    return (aim.spell >= 0 || aim.kind == AIM_SKILL)
        && item != aim.item
        && needs_it(item)
        && flip_aimed_at(&aim, item, &descriptor) && !descriptor.is_loc;
}

static bool any_carried_fits(void)
{
    int64_t* items;
    int count = item_list_get(flip_hero(), &items);
    bool fits = false;
    int index;

    for (index = 0; index < count && !fits; index++) {
        fits = (obj_field_int32_get(items[index], OBJ_F_ITEM_FLAGS) & OIF_NO_DISPLAY) == 0
            && flip_aim_fits(items[index]);
    }
    if (count > 0) {
        item_list_free(items);
    }

    return fits;
}

// ----- Whom it could be for -----

static int find_choice(int64_t obj)
{
    int index;

    for (index = 0; index < choice_count; index++) {
        if (choices[index] == obj) {
            return index;
        }
    }

    return -1;
}

// ----- The pointer -----

static void put_pointer_on(int64_t obj)
{
    SDL_FPoint feet = flip_feet_of(obj);

    flip_pointer_move(feet.x, feet.y - ABOVE_FEET);
}

static void put_pointer_on_tile(int64_t loc)
{
    SDL_FPoint middle = flip_tile_middle(loc);

    flip_pointer_move(middle.x, middle.y);
}

static void let_go(void)
{
    held_on = OBJ_HANDLE_NULL;
    held_tile = NO_TILE;
}

bool flip_aim_spot(SDL_Point* spot)
{
    SDL_FPoint place;
    int64_t origin_x;
    int64_t origin_y;

    if (held_on != OBJ_HANDLE_NULL && obj_handle_is_valid(held_on)) {
        place = flip_feet_of(held_on);
    } else if (held_tile != NO_TILE) {
        place = flip_tile_middle(held_tile);
    } else {
        return false;
    }

    location_origin_get(&origin_x, &origin_y);
    spot->x = (int)((int64_t)place.x - origin_x);
    spot->y = (int)((int64_t)place.y - origin_y);
    return true;
}

// Somebody who's drawn over a place would be what the pointer is on there.
static bool is_covered_by_somebody(int64_t loc)
{
    SDL_FPoint middle = flip_tile_middle(loc);
    int64_t obj;

    return object_at_screen_pos((int)middle.x, (int)middle.y, &obj, OBJECTS_FOR_POINTER) && flip_is_critter(obj);
}

// In front of the hero is the likeliest place for what goes on the ground, or
// as near to that as there's room.
static bool find_place_ahead(int64_t* loc)
{
    static const int turns[] = { 0, 1, -1, 2, -2, 3, -3, 4 };
    int64_t hero = flip_hero();
    int64_t here = flip_place_of(hero);
    int facing = tig_art_id_rotation_get(obj_field_int32_get(hero, OBJ_F_CURRENT_AID));
    int index;

    for (index = 0; index < (int)SDL_arraysize(turns); index++) {
        int direction = (facing + turns[index] + 8) % 8;

        if (flip_can_step(here, direction) && location_in_dir(here, direction, loc)
            && (aim.on_ground || !is_covered_by_somebody(*loc))) {
            return true;
        }
    }

    return false;
}

// What's meant for enemies mustn't be on the hero just because nobody else is there.
static void put_pointer_ahead(void)
{
    int64_t loc;

    if ((aim.on_ground || aim.is_against) && find_place_ahead(&loc)) {
        held_tile = loc;
        put_pointer_on_tile(loc);
    } else {
        put_pointer_on(flip_hero());
    }
}

static void hold_on(int64_t obj)
{
    wait_seconds = 0.0f;
    let_go();
    held_on = obj;
    flip_target_show(obj);
    put_pointer_on(obj);
    flip_redraw();
}

// Whether it makes sense to begin there. The likeliest one may still be an enemy, for
// something that helps, if nobody else is around.
static bool is_good_start(int64_t obj)
{
    if (aim.harms) {
        return flip_is_enemy(obj) && !flip_is_behind_wall(obj);
    }

    if (aim.is_against) {
        return flip_in_combat() ? flip_is_enemy(obj) : flip_is_critter(obj) && !flip_is_ours(obj);
    }

    return !aim.helps || !flip_is_enemy(obj);
}

// Whoever the player picked with L1 or the D-pad is meant, whatever it is.
static bool is_picked(const FlipTarget* target)
{
    TargetDescriptor descriptor;

    return target != NULL
        && target->obj != OBJ_HANDLE_NULL
        && flip_target_was_picked()
        && flip_aimed_at(&aim, target->obj, &descriptor);
}

static void start_somewhere(void)
{
    const FlipTarget* target = flip_target();

    if (flip_aim_is_for_pack()) {
        flip_choosing_open();
        return;
    }

    choice_count = flip_aimed_choices(&aim, choices);
    has_carried = any_carried_fits();

    // What's set down goes on the ground, unless a door is chosen.
    if (aim.on_ground) {
        let_go();
        put_pointer_ahead();
        return;
    }

    // An enemy who's marked already is as good as picked, for what's meant for enemies.
    if (is_picked(target)
        || (target != NULL && flip_aimed_is_for_enemies(&aim) && find_choice(target->obj) >= 0 && is_good_start(target->obj))) {
        hold_on(target->obj);
        return;
    }

    if (choice_count > 0 && is_good_start(choices[0])) {
        hold_on(choices[0]);
        return;
    }

    let_go();
    put_pointer_ahead();
}

static void next_choice(void)
{
    int index;

    choice_count = flip_aimed_choices(&aim, choices);
    if (choice_count > 0) {
        index = find_choice(held_on);
        hold_on(choices[(index + 1) % choice_count]);
    }
}

static void choice_beside(int direction)
{
    float from = flip_pointer_position().x;
    int64_t nearest = OBJ_HANDLE_NULL;
    float least = 0.0f;
    int index;

    choice_count = flip_aimed_choices(&aim, choices);
    for (index = 0; index < choice_count; index++) {
        float ahead = (flip_feet_of(choices[index]).x - from) * (float)direction;

        // Past the last one, it goes on from the other side.
        if (ahead <= 0.0f) {
            ahead += 10000.0f;
        }

        if (choices[index] != held_on && (nearest == OBJ_HANDLE_NULL || ahead < least)) {
            nearest = choices[index];
            least = ahead;
        }
    }

    if (nearest != OBJ_HANDLE_NULL) {
        hold_on(nearest);
    }
}

// ----- Doing it -----

// Where a grenade goes off: as far as it gets.
static TargetDescriptor where_it_ends(void)
{
    TargetDescriptor end = pointed_at;

    if (in_the_way != OBJ_HANDLE_NULL) {
        target_descriptor_set_loc(&end, flip_place_of(in_the_way));
    }

    return end;
}

static void find_area(void)
{
    int64_t grenade = flip_aimed_is_grenade(aim.item) ? aim.item : OBJ_HANDLE_NULL;
    TargetDescriptor end;

    in_the_way = OBJ_HANDLE_NULL;
    if (!is_valid) {
        SDL_zero(area);
        return;
    }

    in_the_way = flip_aimed_in_the_way(&aim, &pointed_at);
    end = where_it_ends();
    flip_area_find(aim.spell, grenade, &end, &area);
}

// Getting up comes first.
static int points_from_here(void)
{
    return aim.points + (aim.gets_up ? flip_fight_get_up_price() : 0);
}

// With the steps to there.
static int points_for_it(void)
{
    int steps = is_valid ? flip_aimed_steps(&aim, &pointed_at) : 0;

    return points_from_here() + SDL_max(steps, 0) * flip_fight_step_cost();
}

// Why the hero can't pay for it, or NULL.
static const char* cost_trouble(int points)
{
    if (aim.energy > 0 && flip_spell_fails(aim.spell)) {
        return "Too tired for this";
    }

    if (flip_fight_is_our_turn() && !combat_can_pay_action_points(flip_hero(), points)) {
        return "Not enough AP";
    }

    return NULL;
}

static int64_t pointed_place(void)
{
    return pointed_at.is_loc ? pointed_at.loc : flip_place_of(pointed_at.obj);
}

// Why it wouldn't work here, or NULL.
static const char* find_trouble(void)
{
    const char* why_not;
    int steps;

    if (!is_valid) {
        if (aim.disarms) {
            return "No trap here";
        }
        if (aim.helps) {
            return choice_count > 0 ? "Not here" : "Nobody needs it now";
        }
        return choice_count > 0 ? "Not here" : "Nothing here for it";
    }

    why_not = flip_aimed_waste(&aim, &pointed_at);
    if (why_not != NULL) {
        return why_not;
    }

    if (flip_fight_is_on() && !flip_fight_is_our_turn()) {
        return "Not your turn";
    }

    steps = flip_aimed_steps(&aim, &pointed_at);
    if (steps < 0) {
        return "No way there";
    }

    if (steps == 0 && aim.range > 0 && aim.range < NO_RANGE
        && location_dist(flip_place_of(flip_hero()), pointed_place()) > aim.range) {
        return "Too far";
    }

    why_not = cost_trouble(points_for_it());
    if (why_not != NULL) {
        return why_not;
    }

    return flip_aimed_is_seen(&aim, &pointed_at) ? NULL : "Out of sight";
}

// Spells take as much as they need, even the last of it.
static bool passes_out(void)
{
    return aim.energy > 0 && aim.energy >= critter_fatigue_current(flip_hero());
}

static bool is_ready(void)
{
    return !combat_turn_based_is_active()
        || (flip_fight_is_our_turn() && combat_ui_actor_ready(flip_hero()));
}

// So it takes getting up first.
static bool lies_down(void)
{
    return flip_fight_is_our_turn() && aim.gets_up && flip_fight_get_up_price() > 0;
}

static bool throw_it(const TargetDescriptor* descriptor)
{
    int64_t hero = flip_hero();
    int64_t item = aim.item;

    if (combat_throw_refused(hero)) {
        return false;
    }

    if (aim.kind == AIM_DRAGGED) {
        inven_ui_drag_clear();
        intgame_refresh_cursor();
    } else {
        if (item_check_remove(item) != ITEM_CANNOT_OK) {
            return false;
        }
        item_remove(item);
        flip_aimed_throw(OBJ_HANDLE_NULL);
    }

    if (descriptor->is_loc) {
        return anim_goal_throw_item(hero, item, descriptor->loc);
    }

    return anim_goal_throw_item_at_obj(hero, item, descriptor->obj, HIT_LOC_TORSO);
}

static void do_it_to(TargetDescriptor descriptor)
{
    bool pockets;

    if (flip_aimed_is_for_enemies(&aim)) {
        flip_opening_is_ours();
    }

    switch (aim.kind) {
    case AIM_SPELL:
        spell_ui_apply(&descriptor);
        // The original stays ready for another one. Here A should be back to
        // what the prompt says in the world.
        spell_ui_cancel();
        break;
    case AIM_SKILL:
        pockets = skill_ui_skill(skill_ui_current_type_get()) == SKILL_PICK_POCKET;
        skill_ui_apply(&descriptor);
        // Once, as with spells. Some skills stop by themselves.
        if (flip_aimed_kind() == AIM_SKILL) {
            skill_ui_cancel();
        }
        // Without a clear view of them, the engine does nothing and says nothing.
        if (pockets && !inven_ui_is_created()) {
            flip_notice_add(flip_color_gold, "That doesn't work from here.");
        }
        break;
    case AIM_ITEM:
        // The engine would "use" a grenade on somebody, which does nothing but
        // cost action points.
        if (flip_aimed_is_grenade(aim.item)) {
            item_ui_deactivate();
            throw_it(&descriptor);
        } else {
            item_ui_apply(&descriptor);
        }
        break;
    case AIM_ORDER:
        // An order to attack goes by what the mouse is on, not by what's given.
        if (!descriptor.is_loc) {
            object_hover_obj_set(descriptor.obj);
        }
        follower_ui_execute_order(&descriptor);
        break;
    case AIM_DRAGGED:
    case AIM_THROW:
        throw_it(&descriptor);
        break;
    default:
        break;
    }
}

static void do_it(void)
{
    const char* why_not = find_trouble();

    if (why_not != NULL) {
        flip_notice_add(flip_color_gold, why_not);
        return;
    }

    do_it_to(pointed_at);
}

bool flip_aim_at_carried(int64_t item)
{
    TargetDescriptor descriptor;
    const char* blocker = flip_hero_blocker();

    if (!flip_aim_fits(item)) {
        return false;
    }

    if (blocker == NULL) {
        blocker = is_ready() ? cost_trouble(points_from_here()) : "Not yet";
    }
    if (blocker != NULL) {
        flip_notice_add(flip_color_gold, blocker);
        return false;
    }

    target_descriptor_set_obj(&descriptor, item);
    do_it_to(descriptor);
    return true;
}

static void cancel(void)
{
    wait_seconds = 0.0f;

    switch (flip_aimed_kind()) {
    case AIM_SPELL:
        spell_ui_cancel();
        break;
    case AIM_SKILL:
        skill_ui_cancel();
        break;
    case AIM_ITEM:
        item_ui_deactivate();
        break;
    case AIM_ORDER:
        follower_ui_end_order_mode();
        break;
    case AIM_DRAGGED:
        inven_ui_drop_dragged_item();
        intgame_refresh_cursor();
        break;
    case AIM_THROW:
        flip_aimed_throw(OBJ_HANDLE_NULL);
        break;
    default:
        break;
    }
}

void flip_aim_call_off(void)
{
    cancel();
}

// Whether what A would act on is what this is for: harm and the like for an enemy, and
// anything else for whoever isn't one. What helps is for the hero, unless the player
// picked somebody.
static bool suits_target(const FlipTarget* target)
{
    return target != NULL
        && target->obj != OBJ_HANDLE_NULL
        && target->enemy == flip_aimed_is_for_enemies(&aim)
        && (!aim.helps || flip_target_was_picked())
        && !aim.on_ground
        && flip_aimed_at(&aim, target->obj, &pointed_at);
}

void flip_aim_at_target(void)
{
    const FlipTarget* target = flip_target();

    if (!flip_aim_is_on()) {
        return;
    }

    flip_aimed_find(&aim);
    is_valid = suits_target(target);
    if (!is_valid) {
        return;
    }

    // One of ours in the way is a reason to look first, and so is a wall, or a hero
    // who would drop.
    find_area();
    if (find_trouble() == NULL && is_ready() && !lies_down() && !passes_out()
        && in_the_way == OBJ_HANDLE_NULL && !(flip_aimed_is_for_enemies(&aim) && area.friends > 0)) {
        do_it();
    } else {
        flip_target_pick(target->obj);
    }
}

// For what the prompt says now, wherever the pointer goes afterwards. If that
// can't work, A is over, and doesn't wait until something else could.
static void confirm(void)
{
    const char* why_not = find_trouble();

    if (why_not != NULL) {
        flip_notice_add(flip_color_gold, why_not);
        return;
    }

    meant = pointed_at;
    wait_seconds = WAIT_SECONDS;
}

// Some things don't work from the ground, and the engine says nothing. So the
// hero gets up before any of them.
static bool gets_up_first(void)
{
    if (!lies_down()) {
        return false;
    }

    wait_seconds = GET_UP_SECONDS;
    return anim_goal_get_up(flip_hero());
}

static void do_it_when_ready(float seconds)
{
    if (wait_seconds <= 0.0f) {
        return;
    }

    wait_seconds -= seconds;
    if (flip_fight_is_on() && !flip_fight_is_our_turn()) {
        wait_seconds = 0.0f;
        return;
    }

    if (is_ready() && !gets_up_first()) {
        wait_seconds = 0.0f;
        pointed_at = meant;
        is_valid = meant.is_loc
            || (obj_handle_is_valid(meant.obj) && flip_aimed_at(&aim, meant.obj, &pointed_at));
        find_area();
        do_it();
    }
}

void flip_aim_reset(void)
{
    flip_aimed_throw(OBJ_HANDLE_NULL);
    wait_seconds = 0.0f;
    let_go();
    is_valid = false;
    in_the_way = OBJ_HANDLE_NULL;
    choice_count = 0;
    SDL_zero(aim);
    SDL_zero(pointed_at);
    SDL_zero(area);
}

bool flip_aim_throw(int64_t item)
{
    int64_t hero = flip_hero();

    if (item == OBJ_HANDLE_NULL
        || !critter_is_active(hero)
        || item_check_remove(item) != ITEM_CANNOT_OK
        || (combat_turn_based_is_active() && !flip_fight_is_our_turn())
        || combat_throw_refused(hero)) {
        return false;
    }

    flip_aimed_throw(item);
    return true;
}

// ----- What the player sees -----

static void name_target(char* text, size_t size)
{
    char name[64];

    text[0] = '\0';
    if (is_valid && !pointed_at.is_loc) {
        flip_thing_name(pointed_at.obj, name, sizeof(name));
        snprintf(text, size, " on %s", pointed_at.obj == flip_hero() ? "yourself" : name);
    }
}

static void add_detail(char* detail, size_t size, int number, const char* what)
{
    char text[32];

    if (number <= 0) {
        return;
    }

    snprintf(text, sizeof(text), "%s%d %s", detail[0] != '\0' ? " \xB7 " : "", number, what);
    SDL_strlcat(detail, text, size);
}

// "Hits you, Virgil!"
static void name_friends(char* text, size_t size)
{
    int index;

    SDL_strlcpy(text, "Hits ", size);
    for (index = 0; index < area.hit_count; index++) {
        char name[64];

        if (!flip_is_ours(area.hit[index])) {
            continue;
        }

        flip_thing_name(area.hit[index], name, sizeof(name));
        SDL_strlcat(text, text[5] != '\0' ? ", " : "", size);
        SDL_strlcat(text, area.hit[index] == flip_hero() ? "you" : name, size);
    }
    SDL_strlcat(text, "!", size);
}

// Such as Charm. There's no blast, but it's as bad for them.
static const char* friend_trouble(void)
{
    if (pointed_at.is_loc || !flip_aimed_is_bad_for_ours(&aim, pointed_at.obj)) {
        return NULL;
    }

    return pointed_at.obj == flip_hero() ? "That's you!" : "That's a friend!";
}

static bool is_window(int64_t portal)
{
    return tig_art_portal_id_type_get(obj_field_int32_get(portal, OBJ_F_CURRENT_AID)) == TIG_ART_PORTAL_TYPE_WINDOW;
}

// "Wall in the way", or "Stairs in the way".
static void name_obstacle(char* text, size_t size)
{
    char name[40];

    switch (obj_field_int32_get(in_the_way, OBJ_F_TYPE)) {
    case OBJ_TYPE_WALL:
        SDL_strlcpy(name, "Wall", sizeof(name));
        break;
    case OBJ_TYPE_PORTAL:
        SDL_strlcpy(name, is_window(in_the_way) ? "Window" : "Door", sizeof(name));
        break;
    default:
        flip_thing_name(in_the_way, name, sizeof(name));
        break;
    }

    snprintf(text, size, "%s in the way", name);
}

static bool is_thrown(void)
{
    return aim.kind == AIM_THROW || aim.kind == AIM_DRAGGED || flip_aimed_is_grenade(aim.item);
}

// Nobody walks to what's in the pack.
static void write_cost(char* text, size_t size, bool in_pack)
{
    bool walks = !in_pack && is_valid && flip_aimed_steps(&aim, &pointed_at) > 0;

    int energy = aim.energy;

    SDL_strlcpy(text, walks ? "walks closer" : "", size);
    if (!in_pack && !walks && is_thrown() && find_trouble() == NULL) {
        int64_t obj = pointed_at.is_loc ? OBJ_HANDLE_NULL : pointed_at.obj;

        snprintf(text, size, "%d%%", flip_fight_throw_chance(aim.item, obj, pointed_place()));
    }
    if (flip_fight_is_our_turn()) {
        int points = in_pack ? points_from_here() : points_for_it();

        add_detail(text, size, points, "AP");
        energy += flip_fight_missing_fatigue(points);
    }
    add_detail(text, size, energy, "fatigue");
}

void flip_aim_title(char* title, size_t title_size, char* cost, size_t cost_size)
{
    snprintf(title, title_size, "%s %s", aim.verb, aim.name);
    write_cost(cost, cost_size, true);
    if (passes_out()) {
        SDL_strlcat(cost, ": you'll pass out", cost_size);
    }
}

static void say(void)
{
    char name[128];
    char target[96];
    char detail[64];
    char trouble[64] = "";
    const char* why_not = find_trouble();

    write_cost(detail, sizeof(detail), false);
    name_target(target, sizeof(target));
    snprintf(name, sizeof(name), "%s%s", aim.name, aim.name[0] != '\0' ? target : target + SDL_min(strlen(target), 4));

    if (why_not != NULL) {
        SDL_strlcpy(trouble, why_not, sizeof(trouble));
    } else if (area.friends > 0) {
        name_friends(trouble, sizeof(trouble));
    } else if (is_valid && friend_trouble() != NULL) {
        SDL_strlcpy(trouble, friend_trouble(), sizeof(trouble));
    } else if (in_the_way != OBJ_HANDLE_NULL) {
        name_obstacle(trouble, sizeof(trouble));
    } else if (passes_out()) {
        SDL_strlcpy(trouble, "You'll pass out", sizeof(trouble));
    }

    flip_strip_say(aim.verb, name, detail, trouble, points_for_it());
    if (has_carried) {
        flip_strip_offer(FLIP_X, "In your pack");
    }
}

// ----- Layer -----

static bool press(FlipButton button)
{
    switch (button) {
    case FLIP_A:
        confirm();
        do_it_when_ready(0.0f);
        break;
    case FLIP_B:
    case FLIP_START:
        cancel();
        break;
    case FLIP_X:
        if (has_carried) {
            flip_choosing_open();
        }
        break;
    case FLIP_L1:
        next_choice();
        break;
    case FLIP_L3:
        flip_view_zoom(-1);
        break;
    case FLIP_R3:
        flip_view_zoom(1);
        break;
    default:
        break;
    }

    // Nothing else gets started in between.
    return true;
}

static void step(int dx, int dy)
{
    (void)dy;
    if (dx != 0) {
        choice_beside(dx);
    }
}

static bool is_pushed(FlipStick stick)
{
    return stick.x != 0.0f || stick.y != 0.0f;
}

static void move_pointer(float seconds)
{
    // The right one moves it anyway.
    if (is_pushed(flip_pad.left) && !is_pushed(flip_pad.right)) {
        flip_pointer_push(flip_pad.left, flip_pad.held[FLIP_R1], seconds);
    }

    if (is_pushed(flip_pad.left) || is_pushed(flip_pad.right)) {
        wait_seconds = 0.0f;
        let_go();
        flip_camera_look_with_pointer(seconds);
    } else if (held_on != OBJ_HANDLE_NULL && obj_handle_is_valid(held_on)) {
        put_pointer_on(held_on);
    } else if (held_tile != NO_TILE) {
        put_pointer_on_tile(held_tile);
    }
}

static void look(void)
{
    TargetDescriptor before = pointed_at;
    bool was_valid = is_valid;

    is_valid = held_on != OBJ_HANDLE_NULL && obj_handle_is_valid(held_on)
        ? flip_aimed_at(&aim, held_on, &pointed_at)
        : flip_aimed_at_pointer(&aim, &pointed_at);

    find_area();

    if (is_valid != was_valid || before.obj != pointed_at.obj || before.is_loc != pointed_at.is_loc) {
        flip_redraw();
    }
}

// Whether it's something else than a moment ago: another spell, for instance.
static bool find_aim(void)
{
    FlipAimed before = aim;

    flip_aimed_find(&aim);
    return aim.kind != before.kind || aim.item != before.item || aim.spell != before.spell;
}

static void enter(void)
{
    if (find_aim() || !is_covered || flip_aim_is_for_pack()) {
        start_somewhere();
    } else {
        flip_pointer_move(covered_spot.x, covered_spot.y);
    }

    is_covered = false;
    look();
}

static void leave(void)
{
    wait_seconds = 0.0f;
    covered_spot = flip_pointer_position();
    is_covered = flip_aim_is_on();
    if (!is_covered) {
        let_go();
    }
    flip_pointer_hide();
}

static void tick(float seconds)
{
    if (find_aim()) {
        wait_seconds = 0.0f;
        start_somewhere();
    }

    move_pointer(seconds);
    look();
    say();
    flip_fight_tick(seconds);
    flip_strip_tick(seconds);
    do_it_when_ready(seconds);

    // The marks on the ground go along with everyone.
    flip_redraw();
}

static void draw(void)
{
    static const SDL_Color range_color = { 226, 184, 94, 170 };
    int top;

    if (aim.range > 0 && aim.range < NO_RANGE) {
        flip_tile_range(flip_place_of(flip_hero()), aim.range, range_color);
    }
    if (is_valid) {
        flip_area_draw(&area);
        if (pointed_at.is_loc && area.radius == 0) {
            flip_tile_fill(pointed_at.loc, (SDL_Color) { 226, 184, 94, 110 });
        }
    }

    flip_strip_draw_heads();
    top = flip_strip_draw();
    flip_fightlog_draw(top - 6);
}

static void guide(void)
{
    flip_guide_left_stick("Aim freely");
    flip_guide_right_stick("Aim freely");
    flip_guide_pair(FLIP_LEFT, FLIP_RIGHT, "Another target", NULL);
    flip_guide_button(FLIP_L1, "Next target", NULL);
    flip_guide_button(FLIP_R1, NULL, "Aim more slowly");
    flip_guide_button(FLIP_A, "Do it", NULL);
    flip_guide_button(FLIP_B, "Call it off", NULL);
    if (has_carried) {
        flip_guide_button(FLIP_X, "In your pack", NULL);
    }
    flip_guide_pair(FLIP_L3, FLIP_R3, "Zoom out, zoom in", NULL);
}

static void describe(char* text, size_t size)
{
    char prompt[256];

    flip_strip_text(prompt, sizeof(prompt));
    snprintf(text, size, "prompt=%s kind=%d spell=%d helps=%d valid=%d hit=%d friends=%d choices=%d carried=%d",
        prompt, aim.kind, aim.spell, aim.helps, is_valid, area.hit_count, area.friends, choice_count, has_carried);
}

const FlipLayer flip_aim_layer = {
    .name = "aim",
    .active = flip_aim_is_on,
    .view = FLIP_VIEW_WORLD,
    .pointer = true,
    .still = FLIP_STILL_IN_FIGHT,
    .enter = enter,
    .leave = leave,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
