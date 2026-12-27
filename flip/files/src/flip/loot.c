#include "flip/grounds.h"

#include "flip/describe.h"
#include "flip/flip.h"
#include "flip/guide.h"
#include "flip/items.h"
#include "flip/page.h"
#include "flip/party.h"
#include "flip/picker.h"
#include "flip/reader.h"
#include "flip/story.h"
#include "game/critter.h"
#include "game/item.h"
#include "game/mp_utils.h"
#include "game/obj.h"
#include "game/obj_id.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/player.h"
#include "game/skill.h"
#include "game/stat.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"

// Everything in a container or on a body, and what of ours could go in, as two
// lists. The game's own window stays open unseen: it keeps the lid open and
// closes by itself when it has to, and all taking and putting goes through it.
// Picking pockets is the same list, but the engine's window closes after each
// attempt.

#define REFILL_SECONDS 0.4f

typedef enum Side {
    SIDE_TAKE,
    SIDE_PUT,
    SIDE_COUNT,
} Side;

// The things on the side that's shown, sorted and joined as in the inventory.
static FlipItems things;

// The same as entries, one for each row of `things`.
static FlipPicker picker;

// What the entries were made from: both packs, and what the hero can carry.
static Uint64 filled_from;

// Whose things the lists showed last. Only compared.
static int64_t shown_target;
static float refill_seconds;

// What was asked about, because it would slow the hero down or be lost to the
// story, and from whom to whom it goes.
static int64_t asked_item;
static int64_t asked_from;
static int64_t asked_to;

// The question covers this page. What's gone after it, the player gave.
static bool asked_how_many;

static bool is_open(void)
{
    return inven_ui_is_looting() || inven_ui_is_stealing();
}

// ----- Before it opens -----

// What was found empty last. Opening it once more is for putting things in.
static ObjectID found_empty;

static int count_things(int64_t owner_obj)
{
    int64_t* items;
    int count = item_list_get(owner_obj, &items);
    int visible = 0;
    int index;

    for (index = 0; index < count; index++) {
        visible += !flip_item_is_hidden(items[index]);
    }
    item_list_free(items);

    return visible;
}

// The engine has opened it already, and does this when its window closes. Returns
// true if it was only a pile on the ground, which is gone now.
static bool close_lid(int64_t container_obj)
{
    bool stays_open = (obj_field_int32_get(container_obj, OBJ_F_CONTAINER_FLAGS) & OCOF_STICKY) != 0;

    if (!stays_open && tig_art_id_frame_get(obj_field_int32_get(container_obj, OBJ_F_CURRENT_AID)) == 1) {
        object_dec_current_aid(container_obj);
    }
    return mp_item_junk_pile_collapse(container_obj);
}

bool flip_loot_is_pointless(int64_t target_obj)
{
    ObjectID id = obj_get_id(target_obj);
    bool is_body = obj_type_is_critter(obj_field_int32_get(target_obj, OBJ_F_TYPE));
    const char* what = "%s: empty. Open it again to put things in.";
    char name[80];
    char text[160];

    if (!flip_enabled() || count_things(target_obj) > 0) {
        return false;
    }

    if (!is_body && objid_is_equal(id, found_empty)) {
        found_empty.type = OID_TYPE_NULL;
        return false;
    }

    found_empty = id;
    flip_describe_name(target_obj, name, sizeof(name));
    intgame_mode_set(INTGAME_MODE_MAIN);
    if (is_body || close_lid(target_obj)) {
        what = "%s: nothing to take";
    }

    SDL_snprintf(text, sizeof(text), what, name);
    flip_message_str(text);
    return true;
}

// ----- Weight -----

static int load_with(int weight)
{
    int64_t hero = player_get_local_pc_obj();
    int most = stat_level_get(hero, STAT_CARRY_WEIGHT);
    int level = 0;

    weight += item_total_weight(hero);

    while (level < MAX_ENCUMBRANCE_LEVEL - 1 && weight >= most * critter_encumbrance_level_ratio(level) / 100) {
        level++;
    }

    return level;
}

static bool gets_heavier(int weight)
{
    return load_with(weight) > load_with(0);
}

static void write_load(void)
{
    int64_t hero = player_get_local_pc_obj();

    SDL_snprintf(picker.footer, sizeof(picker.footer), "You carry %d of %d stone. Load: %s",
        item_total_weight(hero),
        stat_level_get(hero, STAT_CARRY_WEIGHT),
        critter_encumbrance_level_name(load_with(0)));
}

// Asks first if taking this much slows the hero down.
static bool weight_asks(const char* title, const char* yes, int weight, void (*go_on)(void))
{
    char text[160];

    if (!gets_heavier(weight)) {
        return false;
    }

    SDL_snprintf(text, sizeof(text), "You carry %d of %d stone, and this is %d more. Your load would be %s, which slows you down.",
        item_total_weight(player_get_local_pc_obj()),
        stat_level_get(player_get_local_pc_obj(), STAT_CARRY_WEIGHT),
        weight,
        critter_encumbrance_level_name(load_with(weight)));
    flip_ask(title, text, "Leave it", yes, go_on);
    return true;
}

// ----- The lists -----

static int64_t owner(void)
{
    return picker.tab == SIDE_TAKE ? inven_ui_target_obj_get() : player_get_local_pc_obj();
}

static int64_t receiver(void)
{
    return picker.tab == SIDE_TAKE ? player_get_local_pc_obj() : inven_ui_target_obj_get();
}

// Coins and bullets are one item with a number, everything else one item each.
static int quantity(int64_t item)
{
    int field;

    return item_stack_fields_get(item, &field) != -1 ? obj_field_int32_get(item, field) : 1;
}

// What taking it comes to. A theft takes only some of a stack.
static int weight_to_take(int64_t item)
{
    int weight;

    inven_ui_loot_check(item, &weight);
    return weight;
}

static void write_note(int64_t item, const char* difference, FlipPickerEntry* entry)
{
    if (picker.tab == SIDE_TAKE && inven_ui_is_stealing() && quantity(item) > skill_steal_quantity(item)) {
        SDL_snprintf(entry->note, sizeof(entry->note), "%d at a time, %d stone",
            skill_steal_quantity(item),
            weight_to_take(item));
        return;
    }

    SDL_snprintf(entry->note, sizeof(entry->note), "%s%s%s%d stone",
        flip_item_is_worn(item) ? "worn, " : "",
        difference,
        difference[0] != '\0' ? ", " : "",
        item_weight(item, player_get_local_pc_obj()));
}

static void write_reason(int64_t item, FlipPickerEntry* entry)
{
    int64_t hero = player_get_local_pc_obj();
    const char* words = "";
    int reason;
    int weight;
    int left;

    if (item_check_remove(item) != ITEM_CANNOT_OK) {
        words = "It can't be parted with.";
    } else {
        reason = picker.tab == SIDE_TAKE
            ? inven_ui_loot_check(item, &weight)
            : item_check_insert(item, inven_ui_target_obj_get(), NULL);

        switch (reason) {
        case ITEM_CANNOT_OK:
            break;
        case ITEM_CANNOT_TOO_HEAVY:
            left = stat_level_get(hero, STAT_CARRY_WEIGHT) - item_total_weight(hero);
            if (picker.tab == SIDE_TAKE) {
                SDL_snprintf(entry->reason, sizeof(entry->reason), "Too heavy, only %d stone left", SDL_max(left, 0));
                return;
            }
            words = "Too heavy";
            break;
        case ITEM_CANNOT_NO_ROOM:
            words = "No room for it";
            break;
        case ITEM_CANNOT_PICKUP_TECH_ITEMS:
            words = "You shun technology";
            break;
        default:
            words = item_error_str(reason);
            break;
        }
    }

    SDL_strlcpy(entry->reason, words, sizeof(entry->reason));
}

// A number for the entry that stays the same while it means the same things, so
// that the focus stays on it when one of several is taken.
static int identity(const FlipItemState* state)
{
    int numbers[] = { state->variant, state->health, state->health_most, state->uses, state->stolen, state->worn };
    Uint32 mark = 2166136261u;
    int index;

    for (index = 0; index < (int)SDL_arraysize(numbers); index++) {
        mark = (mark ^ (Uint32)numbers[index]) * 16777619u;
    }

    return (int)mark;
}

static void add_entry(const FlipItem* item)
{
    FlipPickerEntry* entry = flip_picker_add(&picker, 0, identity(&(item->state)), item->state.prototype);

    if (entry == NULL) {
        return;
    }

    SDL_strlcpy(entry->name, item->name, sizeof(entry->name));
    entry->icon = (tig_art_id_t)obj_field_int32_get(item->obj, OBJ_F_ITEM_INV_AID);
    entry->icon_on_light = true;
    entry->favorite = item->favorite_obj != OBJ_HANDLE_NULL;
    write_note(item->obj, item->difference, entry);
    write_reason(item->obj, entry);
    if (item->count > 1) {
        SDL_snprintf(entry->count, sizeof(entry->count), "%d", item->count);
    }
}

// What fits, and what it's called, depends on both sides.
static Uint64 mark_now(void)
{
    int64_t hero = player_get_local_pc_obj();
    Uint64 mark = flip_items_mark(hero) * 31 + flip_items_mark(inven_ui_target_obj_get());

    return (mark * 31 + (Uint64)stat_level_get(hero, STAT_CARRY_WEIGHT)) * SIDE_COUNT + (Uint64)picker.tab;
}

static void write_head(void)
{
    static char names[SIDE_COUNT][40];
    static const char* const tabs[SIDE_COUNT] = { names[0], names[1] };

    flip_describe_name(inven_ui_target_obj_get(), names[SIDE_TAKE], sizeof(names[0]));
    SDL_strlcpy(names[SIDE_PUT], "Your pack", sizeof(names[0]));
    picker.tabs = tabs;
    picker.tab_count = SIDE_COUNT;
    SDL_strlcpy(picker.nothing, picker.tab == SIDE_TAKE ? "It's empty." : "Your pack is empty.", sizeof(picker.nothing));
}

// Does nothing while nothing has changed, which is nearly always.
static void fill(void)
{
    Uint64 mark;
    int index;

    // The game may have closed it since the last frame. While it asks how many,
    // the thing itself is in no list, and the page stays as it was.
    if (!is_open() || intgame_mode_get() == INTGAME_MODE_QUANTITY) {
        return;
    }

    write_load();
    refill_seconds = 0.0f;
    mark = mark_now();
    if (mark == filled_from) {
        return;
    }
    filled_from = mark;

    write_head();
    flip_items_fill(&things, owner(), true, NULL);
    flip_picker_begin(&picker);
    for (index = 0; index < things.count; index++) {
        add_entry(&(things.rows[index]));
    }
    flip_picker_end(&picker);
}

// One of what's in focus. A favorite goes last, as it isn't one any more then.
static int64_t focused_item(void)
{
    return picker.focus < things.count ? things.rows[picker.focus].obj : OBJ_HANDLE_NULL;
}

// ----- What the buttons do -----

static void go_to_side(int side)
{
    picker.tab = (side + SIDE_COUNT) % SIDE_COUNT;
    flip_picker_restart(&picker);
    things = (FlipItems) { 0 };
    fill();
    flip_redraw();
}

// Once there's nothing left, the next press would only close it.
static void close_if_empty(void)
{
    if (is_open() && picker.tab == SIDE_TAKE && !inven_ui_is_stealing()
        && intgame_mode_get() != INTGAME_MODE_QUANTITY
        && count_things(inven_ui_target_obj_get()) == 0) {
        inven_ui_destroy();
    }
}

// What joined a stack is gone, and doesn't need telling.
static void tell_if_taken(int64_t item)
{
    int64_t new_owner_obj;

    if (obj_handle_is_valid(item) && item_parent(item, &new_owner_obj)) {
        flip_news_taken(new_owner_obj, item);
    }
}

static void hand_over(int64_t item)
{
    // The line below the list says how heavy the load is, so the message about it
    // needn't cover the tabs.
    critter_encumbrance_recalc_feedback_disable();
    inven_ui_item_hand_over(item, -1);
    tell_if_taken(item);
    critter_encumbrance_recalc_feedback_enable();
    asked_how_many = intgame_mode_get() == INTGAME_MODE_QUANTITY;
}

// What went away now, the player took away.
static void show_what_is_left(void)
{
    close_if_empty();
    if (is_open()) {
        fill();
        flip_picker_settle(&picker);
    }
    flip_redraw();
}

// Since the question it may be gone, the lid closed, or another one opened.
static void move_asked(void)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;

    if (is_open()
        && obj_handle_is_valid(asked_item)
        && item_parent(asked_item, &owner_obj)
        && owner_obj == asked_from
        && owner() == asked_from
        && receiver() == asked_to) {
        hand_over(asked_item);
        show_what_is_left();
    }
}

// Whether there's a question first, which goes on by itself.
static bool move_asks(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);

    // It can't be done anyway.
    if (entry->reason[0] != '\0') {
        return false;
    }

    if (picker.tab == SIDE_TAKE) {
        return weight_asks(entry->name, "Take it", weight_to_take(asked_item), move_asked);
    }

    // With a follower it isn't lost.
    return !flip_party_has(asked_to)
        && flip_story_asks(asked_item, inven_ui_is_stealing() ? "Slip it in" : "Put it in", move_asked);
}

static void move_one(void)
{
    asked_item = focused_item();
    asked_from = owner();
    asked_to = receiver();

    if (asked_item != OBJ_HANDLE_NULL && !move_asks()) {
        hand_over(asked_item);
    }
}

static int weight_of_all(void)
{
    int64_t hero = player_get_local_pc_obj();
    int64_t* items;
    int count = item_list_get(owner(), &items);
    int weight = 0;
    int index;

    for (index = 0; index < count; index++) {
        if (!flip_item_is_hidden(items[index])) {
            weight += item_weight(items[index], hero);
        }
    }
    item_list_free(items);

    return weight;
}

static void take_everything(void)
{
    if (is_open()) {
        int64_t* items;
        int count = item_list_get(owner(), &items);
        int index;

        critter_encumbrance_recalc_feedback_disable();
        inven_ui_take_all();
        critter_encumbrance_recalc_feedback_enable();

        for (index = 0; index < count; index++) {
            tell_if_taken(items[index]);
        }
        if (count > 0) {
            item_list_free(items);
        }
        show_what_is_left();
    }
}

static void take_all(void)
{
    if (picker.tab != SIDE_TAKE || inven_ui_is_stealing() || picker.count == 0) {
        return;
    }

    if (!weight_asks("Take all of it?", "Take all", weight_of_all(), take_everything)) {
        take_everything();
    }
}

static void explain(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    int64_t item = focused_item();
    char text[2048];

    if (item == OBJ_HANDLE_NULL) {
        return;
    }

    flip_item_explain(item, player_get_local_pc_obj(), text, sizeof(text));
    flip_reader_clear(&flip_reader_page, entry->name);
    flip_reader_add(&flip_reader_page, FLIP_READER_LABEL, entry->reason);
    flip_reader_add(&flip_reader_page, FLIP_READER_PLAIN, text);
    flip_reader_open_page();
}

static bool press(FlipButton button)
{
    // Things may have moved since it was filled.
    fill();

    switch (button) {
    case FLIP_A:
        if (flip_picker_is_steady(&picker)) {
            move_one();
        }
        break;
    case FLIP_Y:
        take_all();
        break;
    case FLIP_X:
        explain();
        break;
    case FLIP_B:
        inven_ui_destroy();
        break;
    case FLIP_L1:
        go_to_side(picker.tab - 1);
        break;
    case FLIP_R1:
        go_to_side(picker.tab + 1);
        break;
    default:
        return flip_usual_press(button);
    }

    show_what_is_left();
    return true;
}

static void step(int dx, int dy)
{
    flip_picker_step(&picker, dx, dy);
    fill();
    flip_redraw();
}

static void tick(float seconds)
{
    refill_seconds += seconds;
    if (refill_seconds >= REFILL_SECONDS) {
        fill();
    }
}

static void start_over(void)
{
    picker.tab = SIDE_TAKE;
    filled_from = 0;
    things = (FlipItems) { 0 };
    flip_picker_restart(&picker);
}

static void enter(void)
{
    // While something covered it, the game may have opened another one.
    if (inven_ui_target_obj_get() != shown_target) {
        start_over();
        shown_target = inven_ui_target_obj_get();
    }

    fill();
    if (asked_how_many) {
        flip_picker_settle(&picker);
        asked_how_many = false;
    }
}

static void leave(void)
{
    // Only covered, by a question or the guide.
    if (is_open()) {
        return;
    }

    start_over();
    shown_target = OBJ_HANDLE_NULL;
}

static const char* verb(void)
{
    if (inven_ui_is_stealing()) {
        return picker.tab == SIDE_TAKE ? "Steal it" : "Slip it in";
    }
    return picker.tab == SIDE_TAKE ? "Take" : "Put in";
}

static void draw(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    FlipHint hints[] = {
        { FLIP_A, entry != NULL && entry->reason[0] == '\0' ? verb() : NULL },
        { FLIP_Y, entry != NULL && picker.tab == SIDE_TAKE && !inven_ui_is_stealing() ? "Take all" : NULL },
        { FLIP_X, entry != NULL ? "Explain" : NULL },
        { FLIP_B, "Close" },
    };

    flip_picker_draw(&picker, hints, SDL_arraysize(hints));
}

static void guide(void)
{
    const char* action = "Put one in, or some of the coins or bullets";

    if (picker.tab == SIDE_TAKE) {
        action = inven_ui_is_stealing()
            ? "Steal one, or some of the coins or bullets"
            : "Take one, or all the coins or bullets";
    }

    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, action, NULL);
    if (picker.tab == SIDE_TAKE && !inven_ui_is_stealing()) {
        flip_guide_button(FLIP_Y, "Take all you can carry", NULL);
    }
    flip_guide_button(FLIP_X, "Explain it", NULL);
    flip_guide_pair(FLIP_L1, FLIP_R1, "Take, or put in", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    flip_picker_describe(&picker, text, size);
}

const FlipLayer flip_loot_layer = {
    .name = "loot",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_open,
    .view = FLIP_VIEW_WORLD,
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
