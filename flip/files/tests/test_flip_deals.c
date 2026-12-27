#include "test_harness.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flip/flip.h"
#include "flip/items.h"
#include "game/critter.h"
#include "game/descriptions.h"
#include "game/item.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/obj_id.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/player.h"
#include "game/proto.h"
#include "game/skill.h"
#include "game/stat.h"
#include "obj_harness.h"
#include "ui/inven_ui.h"
#include "ui/schematic_ui.h"
#include "ui/skill_ui.h"

// `static` in inven_ui.c, see INVEN_UI_TEST_DATA in CMakeLists.txt.
extern int64_t inven_ui_pc_obj;
extern int64_t inven_ui_target_obj;
extern int64_t inven_ui_target_inventory_obj;
extern int64_t inven_ui_pending_item_obj;
extern int64_t inven_ui_pending_source_obj;
extern int64_t inven_ui_pending_target_obj;
extern int inven_ui_pending_inventory_location;
extern int inven_ui_pending_cost;
extern int inven_ui_pending_flags;

// Use the same inventory and art fixtures as the engine's barter tests.
void test_trade_without_world(bool active);
#define BIG_PICTURE 77

static void mark_as_carried(int64_t item_obj)
{
    obj_field_int32_set(item_obj, OBJ_F_FLAGS, obj_field_int32_get(item_obj, OBJ_F_FLAGS) | OF_INVENTORY);
}

// Keep spent stacks around long enough to inspect their flags.
extern bool test_only_mark_destroyed;

// Supply the next stack without loading a map.
static int64_t next_created_obj;

static bool dealing;

bool test_flip_deal_creation(int64_t* result)
{
    if (!dealing) {
        return false;
    }
    *result = next_created_obj;
    next_created_obj = OBJ_HANDLE_NULL;
    return true;
}

static bool is_on_flip;

bool __real_flip_enabled(void);
bool __wrap_flip_enabled(void)
{
    return is_on_flip || __real_flip_enabled();
}

// For the tests of the saves.
void pretend_to_be_on_flip(bool on_flip)
{
    is_on_flip = on_flip;
}

// No spell is running, but whoever loses a thing is looked up among them.
static MagicTechRunInfo* spells_before;

static int64_t hero_obj;
static int64_t merchant_obj;
static int64_t thing_obj;

// A hero and a merchant with a purse each, and one thing between them.
static int64_t purse(int64_t owner_obj, int quantity)
{
    int64_t gold_obj = obj_harness_create_proto(OBJ_TYPE_GOLD);

    obj_field_int32_set(gold_obj, OBJ_F_GOLD_QUANTITY, quantity);
    obj_field_handle_set(gold_obj, OBJ_F_ITEM_PARENT, owner_obj);
    mark_as_carried(gold_obj);
    obj_field_handle_set(owner_obj, OBJ_F_CRITTER_GOLD, gold_obj);

    return gold_obj;
}

static void begin(int hero_gold, int merchant_gold)
{
    CHECK(obj_harness_init());
    dealing = true;
    test_trade_without_world(true);
    test_only_mark_destroyed = true;
    spells_before = magictech_run_info;
    magictech_run_info = calloc(512, sizeof(*magictech_run_info));
    hero_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    merchant_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    thing_obj = obj_harness_create_proto(OBJ_TYPE_GENERIC);
    mark_as_carried(thing_obj);
    purse(hero_obj, hero_gold);
    purse(merchant_obj, merchant_gold);

    inven_ui_pc_obj = hero_obj;
    inven_ui_target_obj = merchant_obj;
    inven_ui_target_inventory_obj = merchant_obj;
}

static void end(void)
{
    dealing = false;
    test_trade_without_world(false);
    test_only_mark_destroyed = false;
    free(magictech_run_info);
    magictech_run_info = spells_before;
    inven_ui_pc_obj = OBJ_HANDLE_NULL;
    inven_ui_target_obj = OBJ_HANDLE_NULL;
    inven_ui_target_inventory_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_item_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_source_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_target_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_cost = 0;
}

static int64_t owner_of(int64_t item_obj)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;

    item_parent(item_obj, &owner_obj);
    return owner_obj;
}

// The engine checks the transfer itself. The quantity page must also notice
// when the original owner no longer has the stack.
TEST(the_quantity_page_rechecks_the_owner)
{
    begin(40, 5);
    int64_t gold_obj = obj_field_handle_get(hero_obj, OBJ_F_CRITTER_GOLD);
    inven_ui_pending_item_obj = gold_obj;
    inven_ui_pending_source_obj = hero_obj;
    inven_ui_pending_target_obj = merchant_obj;
    CHECK(inven_ui_pending_is_there());
    obj_field_handle_set(gold_obj, OBJ_F_ITEM_PARENT, merchant_obj);
    CHECK(!inven_ui_pending_is_there());
    CHECK_INT(inven_ui_pending_most(), 0);
    end();
}

TEST(the_question_how_many_ends_at_what_can_be_paid)
{
    int64_t stack_obj;

    begin(12, 0);
    stack_obj = obj_harness_create_proto(OBJ_TYPE_AMMO);
    obj_field_int32_set(stack_obj, OBJ_F_AMMO_QUANTITY, 50);
    obj_field_handle_set(stack_obj, OBJ_F_ITEM_PARENT, merchant_obj);
    mark_as_carried(stack_obj);
    inven_ui_pending_item_obj = stack_obj;
    inven_ui_pending_source_obj = merchant_obj;
    inven_ui_pending_target_obj = hero_obj;

    inven_ui_pending_cost = 5;
    CHECK_INT(inven_ui_pending_most(), 2);
    inven_ui_pending_cost = 0;
    CHECK_INT(inven_ui_pending_most(), 50);

    // The original let one sell more than the merchant could pay for.
    obj_field_handle_set(stack_obj, OBJ_F_ITEM_PARENT, hero_obj);
    inven_ui_pending_source_obj = hero_obj;
    inven_ui_pending_target_obj = merchant_obj;
    purse(merchant_obj, 23);
    inven_ui_pending_cost = 5;
    CHECK_INT(inven_ui_pending_most(), 4);
    obj_harness_destroy(stack_obj);
    end();
}

TEST(only_things_that_are_worth_the_same_share_a_row)
{
    FlipItemState one;
    FlipItemState other;

    begin(0, 0);
    one = flip_item_state(thing_obj);
    other = one;
    CHECK(flip_item_is_same(&one, &other));

    other.stolen = true;
    CHECK(!flip_item_is_same(&one, &other));

    other = one;
    other.health += 1;
    CHECK(!flip_item_is_same(&one, &other));

    other = one;
    other.uses += 1;
    CHECK(!flip_item_is_same(&one, &other));

    other = one;
    other.worn = true;
    CHECK(!flip_item_is_same(&one, &other));

    // Marking it as stolen shows in the state and in the mark of the whole pack.
    item_insert(thing_obj, hero_obj, 0);
    {
        Uint64 before = flip_items_mark(hero_obj);

        CHECK(flip_items_mark(hero_obj) == before);
        obj_field_int32_set(thing_obj, OBJ_F_ITEM_FLAGS, obj_field_int32_get(thing_obj, OBJ_F_ITEM_FLAGS) | OIF_STOLEN);
        CHECK(flip_item_state(thing_obj).stolen);
        CHECK(flip_items_mark(hero_obj) != before);
    }
    end();
}

static bool is_used_up(int64_t item_obj)
{
    return (obj_field_int32_get(item_obj, OBJ_F_FLAGS) & OF_DESTROYED) != 0;
}

// They say so, instead of doing nothing without a word.
TEST(a_service_says_if_the_gold_has_no_room)
{
    begin(10, INT_MAX);
    item_insert(thing_obj, hero_obj, 0);
    obj_field_int32_set(thing_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY, 50);

    CHECK(!item_perform_identify_service(thing_obj, merchant_obj, hero_obj, 7));
    CHECK(!skill_perform_repair_service(thing_obj, merchant_obj, hero_obj, 7));
    CHECK(!item_is_identified(thing_obj));
    CHECK_INT(item_gold_get(hero_obj), 10);
    end();
}

#define PACK_SQUARES 120

static int64_t small_objs[PACK_SQUARES];

// So many small things, with holes between them, and a big one that's still
// outside.
static void begin_with_full_pack(int count)
{
    int before_hole = count / (PACK_SQUARES - count);
    int index;

    begin(0, 0);
    player_pc_obj_set(hero_obj);
    is_on_flip = true;

    for (index = 0; index < count; index++) {
        // Never two holes next to each other.
        int location = index + index / before_hole;

        small_objs[index] = obj_harness_create_proto(OBJ_TYPE_GENERIC);
        obj_field_int32_set(small_objs[index], OBJ_F_ITEM_WEIGHT, 0);
        mark_as_carried(small_objs[index]);
        item_insert(small_objs[index], hero_obj, location);
    }

    obj_field_int32_set(thing_obj, OBJ_F_ITEM_WEIGHT, 0);
    obj_field_int32_set(thing_obj, OBJ_F_ITEM_INV_AID, BIG_PICTURE);
}

static void end_with_full_pack(int count)
{
    int index;

    is_on_flip = false;
    player_pc_obj_set(OBJ_HANDLE_NULL);
    for (index = 0; index < count; index++) {
        obj_harness_destroy(small_objs[index]);
    }
    end();
}

// A number that changes when anything in the pack moves.
static unsigned int places_now(int count)
{
    unsigned int places = 0;
    int index;

    for (index = 0; index < count; index++) {
        places = places * 31 + (unsigned int)item_inventory_location_get(small_objs[index]);
    }

    return places;
}

// Whether every small thing has a square of its own, and none of the big one's.
static bool nothing_overlaps(int count, int big_location)
{
    bool taken[PACK_SQUARES] = { false };
    int index;

    taken[big_location] = true;
    taken[big_location + 1] = true;
    taken[big_location + 10] = true;
    taken[big_location + 11] = true;

    for (index = 0; index < count; index++) {
        int location = item_inventory_location_get(small_objs[index]);

        if (location < 0 || location >= PACK_SQUARES || taken[location]) {
            return false;
        }
        taken[location] = true;
    }

    return true;
}

// Rows of the small ones leave a single row at the end, and columns a single
// column, so the big one has to be among them when they're put in order.
TEST(a_pack_makes_room_for_something_big)
{
    unsigned int places;
    int location;

    begin_with_full_pack(110);
    places = places_now(110);

    // Only asking leaves everything where it is.
    CHECK_INT(item_check_insert(thing_obj, hero_obj, NULL), ITEM_CANNOT_OK);
    CHECK(places_now(110) == places);

    CHECK_INT(item_check_insert(thing_obj, hero_obj, &location), ITEM_CANNOT_OK);
    CHECK(nothing_overlaps(110, location));
    item_insert(thing_obj, hero_obj, location);
    CHECK_INT(item_inventory_location_get(thing_obj), location);
    end_with_full_pack(110);
}

TEST(a_pack_without_room_stays_as_it_is)
{
    unsigned int places;
    int location = -1;

    begin_with_full_pack(117);
    places = places_now(117);
    CHECK_INT(item_check_insert(thing_obj, hero_obj, &location), ITEM_CANNOT_NO_ROOM);
    CHECK(places_now(117) == places);
    end_with_full_pack(117);
}

static int64_t give_gold(int64_t from_obj, bool* is_given)
{
    // A bare prototype has a null prototype handle, just like every generic
    // object filling the pack. Use an instance so the coins can't stack with them.
    extern bool test_obj_find_move_off;
    int64_t prototype = obj_harness_create_proto(OBJ_TYPE_GOLD);
    int64_t coins_obj;
    test_obj_find_move_off = true;
    obj_create_inst(prototype, 1, &coins_obj);
    test_obj_find_move_off = false;

    next_created_obj = coins_obj;
    *is_given = item_gold_transfer(from_obj, hero_obj, 50, OBJ_HANDLE_NULL);
    return coins_obj;
}

TEST(gold_is_never_lost_for_want_of_room)
{
    int64_t coins_obj;
    bool is_given;

    // The last square is taken, too.
    begin_with_full_pack(119);
    is_on_flip = false;
    player_pc_obj_set(OBJ_HANDLE_NULL); // No message window in the fixture.
    obj_field_int32_set(thing_obj, OBJ_F_ITEM_INV_AID, 0);
    item_insert(thing_obj, hero_obj, 119);
    obj_field_handle_set(hero_obj, OBJ_F_CRITTER_GOLD, OBJ_HANDLE_NULL);
    obj_field_int32_set(obj_field_handle_get(merchant_obj, OBJ_F_CRITTER_GOLD), OBJ_F_GOLD_QUANTITY, 80);

    // Whoever pays keeps it.
    coins_obj = give_gold(merchant_obj, &is_given);
    CHECK(!is_given);
    CHECK(is_used_up(coins_obj));
    CHECK_INT(item_gold_get(merchant_obj), 80);

    // A reward stays on the ground.
    coins_obj = give_gold(OBJ_HANDLE_NULL, &is_given);
    CHECK(is_given);
    CHECK(!is_used_up(coins_obj));
    CHECK(owner_of(coins_obj) == OBJ_HANDLE_NULL);
    CHECK_INT(item_gold_get(coins_obj), 50);
    CHECK_INT(item_gold_get(hero_obj), 0);
    end_with_full_pack(119);
}

// What a page says about the chance to hit with it.
static bool explains_to_hit(int64_t weapon_obj, int64_t user_obj, int chance)
{
    char text[3000];
    char line[40];

    flip_item_explain(weapon_obj, user_obj, text, sizeof(text));
    snprintf(line, sizeof(line), "To hit: %d\n", chance);
    return strstr(text, line) != NULL;
}

TEST(magic_is_shown_as_far_as_it_works_for_whoever_uses_it)
{
    int64_t weapon_obj;

    begin(0, 0);
    weapon_obj = obj_harness_create_proto(OBJ_TYPE_WEAPON);
    obj_field_int32_set(weapon_obj, OBJ_F_ITEM_FLAGS, OIF_IDENTIFIED);
    obj_field_int32_set(weapon_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY, 80);
    obj_field_int32_set(weapon_obj, OBJ_F_WEAPON_BONUS_TO_HIT, 3);
    obj_field_int32_set(weapon_obj, OBJ_F_WEAPON_MAGIC_HIT_ADJ, 40);

    // Half of it for somebody without magick or technology, all for a mage.
    CHECK(explains_to_hit(weapon_obj, hero_obj, 23));
    obj_arrayfield_int32_set(merchant_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_MAGICK_POINTS, 20);
    CHECK_INT(item_adjust_magic(weapon_obj, merchant_obj, 40), 40);
    CHECK(explains_to_hit(weapon_obj, merchant_obj, 43));

    obj_harness_destroy(weapon_obj);
    end();
}

void test_flip_deals_suite(void)
{
    RUN(a_service_says_if_the_gold_has_no_room);
    RUN(a_pack_makes_room_for_something_big);
    RUN(a_pack_without_room_stays_as_it_is);
    RUN(gold_is_never_lost_for_want_of_room);
    RUN(magic_is_shown_as_far_as_it_works_for_whoever_uses_it);
    RUN(the_quantity_page_rechecks_the_owner);
    RUN(the_question_how_many_ends_at_what_can_be_paid);
    RUN(only_things_that_are_worth_the_same_share_a_row);
}
