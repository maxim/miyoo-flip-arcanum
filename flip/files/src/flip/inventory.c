#include <stdio.h>

#include "flip/action.h"
#include "flip/aim.h"
#include "flip/describe.h"
#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/items.h"
#include "flip/page.h"
#include "flip/party.h"
#include "flip/story.h"
#include "flip/view.h"
#include "flip/windows.h"
#include "game/combat.h"
#include "game/item.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/player.h"
#include "game/skill.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/target.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/skill_ui.h"
#include "ui/spell_ui.h"

// The hero's things: what they wear on the left, as it sits on the body, and
// everything else on the right in a list by kind.
//
// Y does what's done most with a thing. A shows everything that can be done.

#define LINE_Y (FLIP_PAGE_TOP + 2)
#define TOP (LINE_Y + 30)

#define CELL 62
#define GRID_X FLIP_PAGE_MARGIN
#define GRID_SIZE (3 * CELL)
#define LEFT_WIDTH 210

#define PACK_X (GRID_X + LEFT_WIDTH + 14)
#define PACK_WIDTH (640 - FLIP_PAGE_MARGIN - PACK_X)
#define ROW_HEIGHT 28
#define ROWS_SHOWN 8

#define BAND_Y (TOP + ROWS_SHOWN * ROW_HEIGHT + 6)

#define REFRESH_SECONDS 0.25f

// Where things sit on the body.
static const int places[3][3] = {
    { ITEM_INV_LOC_RING1, ITEM_INV_LOC_HELMET, ITEM_INV_LOC_MEDALLION },
    { ITEM_INV_LOC_WEAPON, ITEM_INV_LOC_ARMOR, ITEM_INV_LOC_SHIELD },
    { ITEM_INV_LOC_GAUNTLET, ITEM_INV_LOC_BOOTS, ITEM_INV_LOC_RING2 },
};

static FlipItems pack;

// Whether the focus is on the body, and where.
static bool on_body;
static int column;
static int line;

// Whether the page is about to open, not just uncovered.
static bool is_fresh = true;

static int64_t hero(void)
{
    return player_get_local_pc_obj();
}

static bool is_active(void)
{
    return inven_ui_is_created() && inven_ui_mode_get() == INVEN_UI_MODE_INVENTORY;
}

// Returns false if nothing has changed.
static bool refresh(void)
{
    bool changed;

    // While the game asks how many, the thing itself is in no list. The page
    // beneath the question stays as it was.
    if (intgame_mode_get() == INTGAME_MODE_QUANTITY) {
        return false;
    }

    changed = flip_items_fill(&pack, hero(), false, NULL);
    flip_list_follow(&(pack.list), pack.count, ROWS_SHOWN);
    return changed;
}

static int focused_place(void)
{
    return places[line][column];
}

// The thing in focus, or none.
static int64_t focused(void)
{
    if (on_body) {
        return item_wield_get(hero(), focused_place());
    }

    return flip_items_focused_obj(&pack);
}

// It may be used up, stolen or broken since it was shown.
static bool is_carried(int64_t item_obj)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;

    return obj_handle_is_valid(item_obj) && item_parent(item_obj, &owner_obj) && owner_obj == hero();
}

// ----- What can be done -----

typedef enum Action {
    ACTION_NONE,
    ACTION_WEAR,
    ACTION_TAKE_OFF,
    ACTION_USE,
    ACTION_USE_ON,
    ACTION_READ,
    ACTION_THROW,
    ACTION_DROP,
    ACTION_FAVORITE,
    ACTION_NO_FAVORITE,
    ACTION_REPAIR,
    ACTION_EXPLAIN,

    // Followers come after this, by their place in `receivers`.
    ACTION_GIVE = 100,

    // And spells after this, by their number.
    ACTION_CAST = 1000,
} Action;

static const char* const action_names[] = {
    "",
    "Put on",
    "Take off",
    "Use",
    "Use on...",
    "Read",
    "Throw",
    "Drop",
    "Make it a favorite",
    "Take it off the favorites",
    "Repair it yourself",
    "What it is",
};

// What the next choice is about, and whom it could go to.
static int64_t acting_on;
static int64_t receivers[FLIP_PARTY_MAX];

static bool has_flag(int64_t item_obj, unsigned int flag)
{
    return ((unsigned int)obj_field_int32_get(item_obj, OBJ_F_ITEM_FLAGS) & flag) != 0;
}

static bool is_remedy(int64_t item_obj)
{
    int type = obj_field_int32_get(item_obj, OBJ_F_TYPE);

    return type == OBJ_TYPE_FOOD
        || (type == OBJ_TYPE_GENERIC
            && (obj_field_int32_get(item_obj, OBJ_F_GENERIC_FLAGS) & OGF_IS_HEALING_ITEM) != 0);
}

// What's done most with a thing like this.
static Action usual_action(int64_t item_obj)
{
    if (item_obj == OBJ_HANDLE_NULL) {
        return ACTION_NONE;
    }

    if (flip_item_is_worn(item_obj)) {
        return ACTION_TAKE_OFF;
    }

    if (item_check_usable(hero(), item_obj) == ITEM_CANNOT_OK) {
        if (obj_field_int32_get(item_obj, OBJ_F_TYPE) == OBJ_TYPE_WRITTEN) {
            return ACTION_READ;
        }
        if (has_flag(item_obj, OIF_USE_IS_THROW)) {
            return ACTION_THROW;
        }
        if (flip_item_place(item_obj) == -1) {
            return has_flag(item_obj, OIF_NEEDS_TARGET) && !is_remedy(item_obj) ? ACTION_USE_ON : ACTION_USE;
        }
    }

    return flip_item_place(item_obj) != -1 ? ACTION_WEAR : ACTION_NONE;
}

// Among the four skills that the game has buttons for.
#define REPAIR_BUTTON 3

// The same as in the grid of actions, which knows the costs and the reasons.
// Returns false if there's no such thing in there.
static bool action_for(int action, int64_t item_obj, FlipAction* same)
{
    switch (action) {
    case ACTION_WEAR:
        *same = flip_action_with(FLIP_ACTION_WEAPON, item_obj);
        return flip_item_place(item_obj) == ITEM_INV_LOC_WEAPON;
    case ACTION_USE:
    case ACTION_USE_ON:
    case ACTION_READ:
        *same = flip_action_with(FLIP_ACTION_ITEM, item_obj);
        return true;
    case ACTION_THROW:
        *same = flip_action_with(FLIP_ACTION_THROW, item_obj);
        return true;
    case ACTION_REPAIR:
        *same = (FlipAction) { FLIP_ACTION_SKILL, REPAIR_BUTTON, OBJ_HANDLE_NULL };
        return true;
    default:
        *same = (FlipAction) { FLIP_ACTION_SPELL, action - ACTION_CAST, OBJ_HANDLE_NULL };
        return action >= ACTION_CAST;
    }
}

// Whoever isn't a master wears a thing out a little with every repair, as in
// `skill.c`. A merchant's repair does no harm.
static void repair_cost(int64_t item_obj, char* cost, size_t size)
{
    static const int percent[TRAINING_COUNT] = {
        [TRAINING_NONE] = 10,
        [TRAINING_APPRENTICE] = 5,
        [TRAINING_EXPERT] = 1,
        [TRAINING_MASTER] = 0,
    };
    int most = object_hp_max(item_obj);
    int loss = percent[tech_skill_training_get(hero(), TECH_SKILL_REPAIR)] * most / 100;

    if (loss > 0) {
        snprintf(cost, size, "at most %d after it", most - loss);
    }
}

static void find_cost(int action, int64_t item_obj, char* cost, size_t size)
{
    FlipAction same;

    cost[0] = '\0';
    if (action == ACTION_REPAIR) {
        repair_cost(item_obj, cost, size);
        return;
    }
    if (action_for(action, item_obj, &same)) {
        flip_action_cost_with(&same, item_obj, cost, size);
    }
}

// Why it can't be done now. Empty if it can.
static void find_blocker(int action, int64_t item_obj, char* blocker, size_t size)
{
    FlipAction same;
    int reason = ITEM_CANNOT_OK;

    blocker[0] = '\0';
    if (action_for(action, item_obj, &same)) {
        flip_action_blocker_with(&same, item_obj, blocker, size);
    }
    if (blocker[0] == '\0' && action == ACTION_WEAR) {
        SDL_strlcpy(blocker, flip_item_wear_blocker(item_obj, hero(), -1), size);
    }
    if (blocker[0] == '\0' && action == ACTION_USE && flip_item_waste(item_obj, hero()) != NULL) {
        SDL_strlcpy(blocker, flip_item_waste(item_obj, hero()), size);
    }

    if (action == ACTION_DROP || action == ACTION_THROW || action == ACTION_TAKE_OFF) {
        reason = item_check_remove(item_obj);
    }
    if (reason == ITEM_CANNOT_OK && action == ACTION_TAKE_OFF) {
        reason = item_check_unequip(item_obj, hero(), NULL);
    }
    if (reason != ITEM_CANNOT_OK) {
        SDL_strlcpy(blocker, item_error_str(reason), size);
    }
}

static void use(int64_t item_obj, int64_t target_obj)
{
    item_use_on_obj(hero(), item_obj, target_obj);
    inven_ui_changed();
}

static void toggle_favorite(int64_t item_obj)
{
    FlipAction favorite = flip_favorite_of(item_obj);

    flip_favorite_toggle(&favorite);
    inven_ui_changed();
}

// The pack stays as it is until it's thrown, and B calls it off.
static void throw_it(int64_t item_obj)
{
    if (flip_aim_throw(item_obj)) {
        inven_ui_destroy();
    }
}

// Opens the exchange with a follower.
static void exchange_with(int64_t follower_obj)
{
    inven_ui_destroy();
    inven_ui_open(hero(), follower_obj, INVEN_UI_MODE_BARTER);
}

static void give(int64_t item_obj, int64_t follower_obj)
{
    // They may have left while the player was choosing.
    if (!flip_party_has(follower_obj) || !inven_ui_can_open_inven(hero(), follower_obj)) {
        flip_message_str("They aren't here any more.");
        return;
    }

    exchange_with(follower_obj);
    if (inven_ui_is_created()) {
        inven_ui_item_hand_over(item_obj, -1);
    }
}

// ----- The hero's own skills and spells, for a thing in the pack -----

static bool works_on_things(int spell)
{
    uint64_t* targets;

    magictech_target_flags_get(spell, &targets);
    return (*targets & TGT_OBJ_INVEN) != 0;
}

// The engine would go on asking for things to work on, or close the window.
static void back_to_pack(void)
{
    switch (intgame_mode_get()) {
    case INTGAME_MODE_SKILL:
    case INTGAME_MODE_SPELL:
        intgame_mode_set(INTGAME_MODE_MAIN);
        break;
    default:
        break;
    }
    if (!inven_ui_is_created()) {
        inven_ui_open(hero(), OBJ_HANDLE_NULL, INVEN_UI_MODE_INVENTORY);
    }
}

static void repair(int64_t item_obj)
{
    skill_ui_begin(hero(), REPAIR_BUTTON);
    if (intgame_mode_get() == INTGAME_MODE_SKILL) {
        inven_ui_item_target(item_obj);
    }
    back_to_pack();
}

static void cast(int spell, int64_t item_obj)
{
    spell_ui_activate(hero(), spell);
    if (intgame_mode_get() == INTGAME_MODE_SPELL) {
        inven_ui_item_target(item_obj);
    }
    back_to_pack();
}

// In a fight in real time the world holds still behind this page, so nothing of
// this would happen while it's open.
static void make_way_for(int action)
{
    bool takes_time = action == ACTION_USE || action == ACTION_REPAIR || action >= ACTION_CAST;

    if (takes_time && flip_in_combat() && !combat_turn_based_is_active()) {
        inven_ui_destroy();
    }
}

static void do_action(int action, int64_t item_obj)
{
    switch (action) {
    case ACTION_NONE:
        break;
    case ACTION_WEAR:
        flip_item_wear(item_obj, hero(), -1);
        break;
    case ACTION_TAKE_OFF:
        flip_item_take_off(item_obj);
        break;
    case ACTION_USE:
        use(item_obj, hero());
        break;
    case ACTION_USE_ON:
    case ACTION_READ:
        use(item_obj, OBJ_HANDLE_NULL);
        break;
    case ACTION_THROW:
        throw_it(item_obj);
        break;
    case ACTION_DROP:
        inven_ui_item_drop(item_obj);
        break;
    case ACTION_FAVORITE:
    case ACTION_NO_FAVORITE:
        toggle_favorite(item_obj);
        break;
    case ACTION_EXPLAIN:
        flip_item_open_explanation(item_obj);
        break;
    case ACTION_REPAIR:
        repair(item_obj);
        break;
    default:
        if (action >= ACTION_CAST) {
            cast(action - ACTION_CAST, item_obj);
        } else {
            give(item_obj, receivers[action - ACTION_GIVE]);
        }
        break;
    }
}

static void do_and_show(int action)
{
    do_action(action, acting_on);
    make_way_for(action);
    if (is_active()) {
        refresh();
        flip_items_settle(&pack);
    }
}

// What was asked about before losing a thing that the story needs.
static int asked_action;

static void do_it_anyway(void)
{
    if (is_carried(acting_on)) {
        do_and_show(asked_action);
    }
}

static bool story_objects(int action)
{
    asked_action = action;
    switch (action) {
    case ACTION_DROP:
        return flip_story_asks(acting_on, "Drop it", do_it_anyway);
    case ACTION_THROW:
        return flip_story_asks(acting_on, "Throw it", do_it_anyway);
    case ACTION_USE:
    case ACTION_USE_ON:
        return flip_story_is_eaten(acting_on) && flip_story_asks(acting_on, "Use it up", do_it_anyway);
    default:
        return false;
    }
}

static void act(int action)
{
    char blocker[80];

    flip_redraw();
    if (action == ACTION_NONE || !is_carried(acting_on)) {
        return;
    }

    // The list of actions has said so already, but Y goes past it.
    find_blocker(action, acting_on, blocker, sizeof(blocker));
    if (blocker[0] != '\0') {
        flip_message_str(blocker);
        return;
    }

    if (!story_objects(action)) {
        do_and_show(action);
    }
}

static void add_named(int action, const char* label)
{
    char cost[40];
    char blocker[80];

    find_cost(action, acting_on, cost, sizeof(cost));
    find_blocker(action, acting_on, blocker, sizeof(blocker));
    flip_choice_add_with(action, label, cost, blocker);
}

static void add_action(Action action)
{
    add_named(action, action_names[action]);
}

static void add_spells(void)
{
    char label[FLIP_CHOICE_LENGTH];
    int spell;

    for (spell = 0; spell < SPELL_COUNT; spell++) {
        if (spell_is_known(hero(), spell) && works_on_things(spell) && flip_item_needs_spell(acting_on, spell)) {
            snprintf(label, sizeof(label), "Cast %.60s on it", spell_name(spell));
            add_named(ACTION_CAST + spell, label);
        }
    }
}

static void add_followers(void)
{
    int count = flip_party(receivers);
    char name[FLIP_ITEM_NAME_LENGTH];
    char label[FLIP_CHOICE_LENGTH];
    int index;

    for (index = 1; index < count; index++) {
        if (inven_ui_can_open_inven(hero(), receivers[index])) {
            flip_describe_name(receivers[index], name, sizeof(name));
            snprintf(label, sizeof(label), "Give to %.60s...", name);
            flip_choice_add(ACTION_GIVE + index, label);
        }
    }
}

static void show_actions(void)
{
    int64_t item_obj = focused();
    char name[FLIP_ITEM_NAME_LENGTH];
    FlipAction favorite = flip_favorite_of(item_obj);
    Action usual = usual_action(item_obj);
    bool usable = item_check_usable(hero(), item_obj) == ITEM_CANNOT_OK;

    acting_on = item_obj;
    flip_describe_name(item_obj, name, sizeof(name));
    flip_choice_begin(name);

    // Something harmless is in focus at first.
    add_action(usual != ACTION_NONE ? usual : ACTION_EXPLAIN);
    if (usual != ACTION_WEAR && !flip_item_is_worn(item_obj) && flip_item_place(item_obj) != -1) {
        add_action(ACTION_WEAR);
    }
    if (usable && usual != ACTION_USE_ON && has_flag(item_obj, OIF_NEEDS_TARGET)) {
        add_action(ACTION_USE_ON);
    }
    if (usable && (usual == ACTION_WEAR || usual == ACTION_TAKE_OFF)) {
        add_action(ACTION_USE);
    }

    if (flip_item_is_damaged(item_obj)) {
        add_action(ACTION_REPAIR);
    }
    add_spells();
    add_followers();

    if (flip_favorite_is(&favorite)) {
        add_action(ACTION_NO_FAVORITE);
    } else if (flip_favorite_can_be(&favorite)) {
        add_action(ACTION_FAVORITE);
    }
    if (usual != ACTION_THROW) {
        add_action(ACTION_THROW);
    }

    // Last, so that nobody gets there by pressing A twice.
    add_action(ACTION_DROP);

    flip_choice_open(act);
}

// ----- What could be worn in a place -----

static int64_t candidates[FLIP_CHOICE_MAX];

static void place_chosen(int index)
{
    if (is_carried(candidates[index])) {
        flip_item_wear(candidates[index], hero(), focused_place());
    }
    flip_redraw();
}

static bool goes_here(int64_t item_obj)
{
    int place = focused_place();

    return flip_item_place(item_obj) == (place == ITEM_INV_LOC_RING2 ? ITEM_INV_LOC_RING1 : place);
}

// For an empty place: everything that would go there.
static void show_candidates(void)
{
    char title[60];
    char cost[40];
    char blocker[80];
    int count = 0;
    int index;

    snprintf(title, sizeof(title), "%s: put on", flip_item_place_name(focused_place()));
    flip_choice_begin(title);
    for (index = 0; index < pack.count && count < FLIP_CHOICE_MAX; index++) {
        const FlipItem* item = &(pack.rows[index]);

        if (goes_here(item->obj)) {
            find_cost(ACTION_WEAR, item->obj, cost, sizeof(cost));
            find_blocker(ACTION_WEAR, item->obj, blocker, sizeof(blocker));
            flip_choice_add_with(count, item->name, cost, blocker);
            candidates[count++] = item->obj;
        }
    }

    if (count > 0) {
        flip_choice_open(place_chosen);
    } else {
        flip_reader_open(flip_item_place_name(focused_place()), "You carry nothing that goes here.");
    }
}

// ----- Buttons -----

static void explain(void)
{
    if (focused() != OBJ_HANDLE_NULL) {
        flip_item_open_explanation(focused());
    }
}

// From one follower to the next, with the hero alone in between.
static void go_to_follower(int by)
{
    int64_t obj = hero();

    do {
        obj = flip_party_next(obj, by);
    } while (obj != hero() && !inven_ui_can_open_inven(hero(), obj));

    if (obj != hero()) {
        exchange_with(obj);
    }
}

static void press_a(void)
{
    if (focused() != OBJ_HANDLE_NULL) {
        show_actions();
    } else if (on_body) {
        show_candidates();
    }
}

static bool press(FlipButton button)
{
    refresh();
    flip_redraw();

    if ((button == FLIP_A || button == FLIP_Y) && !on_body && !flip_items_are_steady(&pack)) {
        return true;
    }

    switch (button) {
    case FLIP_A:
        press_a();
        break;
    case FLIP_Y:
        acting_on = focused();
        act(usual_action(acting_on));
        break;
    case FLIP_X:
        explain();
        break;
    case FLIP_B:
    case FLIP_START:
        inven_ui_destroy();
        break;
    case FLIP_L1:
    case FLIP_R1:
        flip_window_switch(FLIP_WINDOW_INVENTORY, button == FLIP_L1 ? -1 : 1);
        break;
    case FLIP_L2:
    case FLIP_R2:
        go_to_follower(button == FLIP_L2 ? -1 : 1);
        break;
    default:
        break;
    }

    return true;
}

static void step_on_body(int dx, int dy)
{
    if (column + dx > 2) {
        on_body = false;
    } else {
        column = SDL_max(column + dx, 0);
        line = SDL_clamp(line + dy, 0, 2);
    }
}

static void step(int dx, int dy)
{
    refresh();
    flip_redraw();

    if (on_body) {
        step_on_body(dx, dy);
    } else if (dx < 0) {
        on_body = true;
        column = 2;
    } else if (dy != 0) {
        flip_items_step(&pack, dy);
    }
}

// Things change by themselves: a salve works, something gets identified, a
// follower repairs, somebody hits.
static void tick(float seconds)
{
    static float waited;
    static int health;
    static bool fights;
    bool fights_now;

    waited += seconds;
    if (waited <= REFRESH_SECONDS) {
        return;
    }

    waited = 0.0f;
    fights_now = combat_critter_is_combat_mode_active(hero());
    if (refresh() || health != object_hp_current(hero()) || fights != fights_now) {
        health = object_hp_current(hero());
        fights = fights_now;
        flip_redraw();
    }
}

static void put_focus_on(int64_t item_obj)
{
    int index;

    for (index = 0; index < 9; index++) {
        if (item_wield_get(hero(), places[index / 3][index % 3]) == item_obj) {
            on_body = true;
            column = index % 3;
            line = index / 3;
            return;
        }
    }

    on_body = false;
    flip_items_focus(&pack, item_obj);
}

static void enter(void)
{
    static int64_t shown_hero;
    int64_t weapon = item_wield_get(hero(), ITEM_INV_LOC_WEAPON);

    if (!is_fresh) {
        return;
    }
    is_fresh = false;
    refresh();

    // It stays where it was, as long as something is there. Otherwise it starts
    // on what one opens this page for.
    if (hero() != shown_hero || focused() == OBJ_HANDLE_NULL) {
        shown_hero = hero();
        if (weapon != OBJ_HANDLE_NULL) {
            put_focus_on(weapon);
        } else {
            on_body = pack.count == 0;
            pack.list.selected = 0;
        }
    }
}

static void leave(void)
{
    is_fresh = !is_active();
}

void flip_inventory_show(int64_t item_obj)
{
    if (!inven_ui_is_created()) {
        inven_ui_open(hero(), OBJ_HANDLE_NULL, INVEN_UI_MODE_INVENTORY);
    }

    if (is_active() && is_carried(item_obj)) {
        refresh();
        put_focus_on(item_obj);
        is_fresh = false;
        flip_redraw();
    }
}

// ----- Drawing -----

// A fight goes on behind this page, unseen. Then health matters more than weight.
static void draw_burden(int x)
{
    int carried = item_total_weight(hero());
    int most = stat_level_get(hero(), STAT_CARRY_WEIGHT);
    char text[60];

    if (combat_critter_is_combat_mode_active(hero())) {
        snprintf(text, sizeof(text), "Fighting! Health %d of %d", object_hp_current(hero()), object_hp_max(hero()));
        flip_text(x, LINE_Y, FLIP_TEXT_READ, flip_color_poor, text);
        return;
    }

    snprintf(text, sizeof(text), "Carrying %d of %d stone", carried, most);
    flip_text(x, LINE_Y, FLIP_TEXT_READ, carried * 4 > most * 3 ? flip_color_fair : flip_color_text, text);
}

static void draw_line(void)
{
    char text[120];
    int x;

    snprintf(text, sizeof(text), "%d gold", item_gold_get(hero()));
    x = flip_text(FLIP_PAGE_MARGIN, LINE_Y, FLIP_TEXT_READ, flip_color_gold, text) + 24;

    draw_burden(x);

    if (flip_party_next(hero(), 1) != hero()) {
        x = 640 - FLIP_PAGE_MARGIN - flip_text_width(FLIP_TEXT_READ, "Followers")
            - flip_button_width(FLIP_TEXT_READ, FLIP_L2) - flip_button_width(FLIP_TEXT_READ, FLIP_R2) - 12;
        x = flip_button(x, LINE_Y, FLIP_TEXT_READ, FLIP_L2) + 4;
        x = flip_button(x, LINE_Y, FLIP_TEXT_READ, FLIP_R2) + 8;
        flip_text(x, LINE_Y, FLIP_TEXT_READ, flip_color_text, "Followers");
    }
}

static void draw_cell(int x_index, int y_index)
{
    static const SDL_Color ground = { 46, 34, 24, 255 };
    int place = places[y_index][x_index];
    int64_t item_obj = item_wield_get(hero(), place);
    SDL_Rect cell = { GRID_X + (LEFT_WIDTH - GRID_SIZE) / 2 + x_index * CELL, TOP + y_index * CELL, CELL - 4, CELL - 4 };
    SDL_Rect picture = { cell.x + 5, cell.y + 5, cell.w - 10, cell.h - 10 };

    if (on_body && x_index == column && y_index == line) {
        flip_focus(&cell);
    } else {
        flip_fill_round(&cell, 5, ground);
    }

    if (item_obj != OBJ_HANDLE_NULL) {
        flip_item_picture(&picture, item_obj);
    } else {
        const char* name = flip_item_place_name(place);

        flip_text(cell.x + (cell.w - flip_text_width(FLIP_TEXT_LABEL, name)) / 2,
            cell.y + (cell.h - flip_text_line_height(FLIP_TEXT_LABEL)) / 2,
            FLIP_TEXT_LABEL,
            flip_color_muted,
            name);
    }
}

static void draw_row(int index, const SDL_Rect* row)
{
    const FlipItem* item = &(pack.rows[index]);

    if (!on_body && index == pack.list.selected) {
        flip_focus(row);
    } else if (index > pack.list.first && pack.rows[index - 1].kind != item->kind) {
        // A line where another kind starts.
        SDL_Rect rule = { row->x + 6, row->y, row->w - 12, 1 };

        flip_fill(&rule, (SDL_Color) { 96, 72, 42, 255 });
    }

    flip_item_draw_row(row, item, flip_color_text);
}

static void draw_pack(void)
{
    SDL_Rect area = { PACK_X, TOP, PACK_WIDTH, ROWS_SHOWN * ROW_HEIGHT };
    int first = pack.list.first;
    int index;

    if (pack.count == 0) {
        flip_text(PACK_X + 8, TOP, FLIP_TEXT_READ, flip_color_muted, "Nothing else");
    }

    for (index = first; index < SDL_min(pack.count, first + ROWS_SHOWN); index++) {
        SDL_Rect row = { area.x, area.y + (index - first) * ROW_HEIGHT, area.w - 10, ROW_HEIGHT };

        draw_row(index, &row);
    }
    flip_list_scrollbar(&area, &(pack.list), pack.count, ROWS_SHOWN);
}

static void draw_band(void)
{
    int64_t item_obj = focused();
    char name[FLIP_ITEM_NAME_LENGTH] = "Nothing here";
    const char* word = "";

    if (on_body) {
        word = flip_item_place_name(focused_place());
    } else if (pack.count > 0) {
        word = flip_item_kind_name(flip_items_focused(&pack)->kind);
    } else {
        name[0] = '\0';
    }

    if (item_obj != OBJ_HANDLE_NULL) {
        flip_describe_name(item_obj, name, sizeof(name));
    }
    flip_item_draw_band(BAND_Y, item_obj, name, word);
}

static void draw_hints(void)
{
    int64_t item_obj = focused();
    const char* a = "";
    const char* y = "";

    if (item_obj != OBJ_HANDLE_NULL) {
        a = "Do...";
        y = action_names[usual_action(item_obj)];
    } else if (on_body) {
        a = "Put on...";
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_A, a },
        { FLIP_Y, y },
        { FLIP_X, item_obj != OBJ_HANDLE_NULL ? "Explain" : "" },
        { FLIP_B, "Close" },
        { 0, NULL },
    });
}

static void draw(void)
{
    int index;

    refresh();
    flip_page_begin_window(FLIP_WINDOW_INVENTORY);
    draw_line();
    for (index = 0; index < 9; index++) {
        draw_cell(index % 3, index / 3);
    }
    flip_item_draw_totals(GRID_X + 4, TOP + GRID_SIZE - 1, hero());
    flip_item_draw_ammo(GRID_X + 4, TOP + GRID_SIZE + 19, hero());
    draw_pack();
    draw_band();
    draw_hints();
}

static void guide(void)
{
    flip_guide_dpad("Move, left to what you wear");
    flip_guide_button(FLIP_A, "All that can be done with it", NULL);
    flip_guide_button(FLIP_Y, "Do the usual: use, put on, take off", NULL);
    flip_guide_button(FLIP_X, "Explain it", NULL);
    flip_guide_pair(FLIP_L1, FLIP_R1, "Character, logbook, map...", NULL);
    flip_guide_pair(FLIP_L2, FLIP_R2, "Share with a follower", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    char name[FLIP_ITEM_NAME_LENGTH] = "nothing";

    refresh();
    if (focused() != OBJ_HANDLE_NULL) {
        flip_describe_name(focused(), name, sizeof(name));
    }

    SDL_snprintf(text,
        size,
        "%s row=%d of=%d count=%d differs=%s gold=%d health=%d worn=%d focus=%s",
        on_body ? flip_item_place_name(focused_place()) : "pack",
        pack.list.selected,
        pack.count,
        !on_body && pack.count > 0 ? flip_items_focused(&pack)->count : 0,
        !on_body && pack.count > 0 ? flip_items_focused(&pack)->difference : "",
        item_gold_get(hero()),
        object_hp_current(hero()),
        focused() != OBJ_HANDLE_NULL && flip_item_is_worn(focused()),
        name);
}

const FlipLayer flip_inventory_layer = {
    .name = "inventory",
    .active = is_active,
    .view = FLIP_VIEW_WHOLE,
    .still = FLIP_STILL_IN_FIGHT,
    .stick_steps = true,
    .enter = enter,
    .leave = leave,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
