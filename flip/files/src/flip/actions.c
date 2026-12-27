#include "flip/panels.h"

#include <string.h>

#include "flip/action.h"
#include "flip/aim.h"
#include "flip/describe.h"
#include "flip/flip.h"
#include "flip/guide.h"
#include "flip/notice.h"
#include "flip/party.h"
#include "flip/reader.h"
#include "game/feature.h"
#include "game/item.h"
#include "game/magictech.h"
#include "game/mt_item.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/player.h"
#include "game/spell.h"
#include "ui/called_shot.h"
#include "ui/follower_ui.h"
#include "ui/spell_ui.h"

// Everything the character can do now, in tabs. The same panel chooses the
// quick action.

// The game goes on behind the panel, so it's filled again this often.
#define REFILL_SECONDS 0.4f

#define KEPT_SPELL_SLOTS 5
#define SPELLS_PER_ITEM 5
#define SKILLS 4

typedef enum Tab {
    TAB_FAVORITES,
    TAB_SPELLS,
    TAB_SKILLS,
    TAB_ITEMS,
    TAB_ATTACK,
    TAB_PARTY,
    TAB_COUNT,
} Tab;

static const char* const tab_names[TAB_COUNT] = {
    "Favorites",
    "Spells",
    "Skills",
    "Items",
    "Attack",
    "Party",
};

static FlipPicker picker;
static bool choosing;
static float refill_seconds;

// Whom the orders are for, or OBJ_HANDLE_NULL for everyone. Only compared, as
// they may have left since.
static int64_t whom;

static FlipAction quick_action;

// Whether the player chose it. Otherwise it's what was done last.
static bool quick_is_chosen;

// Whom a quick order is for. On another map they have another handle.
static ObjectID quick_follower;

// ----- What's on each tab -----

static void add(FlipActionKind kind, int data, int64_t thing)
{
    FlipAction action = { kind, data, thing };

    flip_action_add(&picker, &action);
}

static void fill_kept_spells(void)
{
    int slot;

    if (choosing) {
        return;
    }

    flip_picker_section(&picker, "Kept up");
    for (slot = 0; slot < KEPT_SPELL_SLOTS; slot++) {
        if (spell_ui_maintain_spell(slot) >= 0) {
            add(FLIP_ACTION_END_SPELL, slot, spell_ui_maintain_spell(slot));
        }
    }
}

static void fill_favorites(void)
{
    FlipAction action;
    int index;

    flip_picker_section(&picker, "Favorites");
    for (index = 0; index < FLIP_MAX_FAVORITES; index++) {
        if (flip_favorite(index, &action)) {
            flip_action_add(&picker, &action);
        }
    }

    flip_picker_section(&picker, "Recent");
    for (index = 0; flip_action_recent(index, &action); index++) {
        if (!flip_favorite_is(&action)) {
            flip_action_add(&picker, &action);
        }
    }

    fill_kept_spells();
}

// Several of the same kind are one entry.
static void add_with(FlipActionKind kind, int64_t item)
{
    FlipAction action = flip_action_with(kind, item);

    flip_action_add(&picker, &action);
}

// A staff casts the spells that aren't set off by something else.
static void fill_item_spells(int64_t item)
{
    char name[40];
    int slot;

    if (obj_field_int32_get(item, OBJ_F_TYPE) != OBJ_TYPE_WEAPON || !item_is_identified(item)) {
        return;
    }

    flip_describe_name(item, name, sizeof(name));
    flip_picker_section(&picker, name);
    for (slot = 0; slot < SPELLS_PER_ITEM; slot++) {
        int spell = mt_item_spell(item, slot);

        if (spell >= 0 && spell < SPELL_COUNT && !magictech_has_item_triggers(spell)) {
            add(FLIP_ACTION_ITEM_SPELL, spell, obj_field_handle_get(item, OBJ_F_PROTOTYPE_HANDLE));
        }
    }
}

static void for_each_item(void (*visit)(int64_t item))
{
    int64_t* items;
    int count = item_list_get(player_get_local_pc_obj(), &items);
    int index;

    for (index = 0; index < count; index++) {
        if ((obj_field_int32_get(items[index], OBJ_F_ITEM_FLAGS) & OIF_NO_DISPLAY) == 0) {
            visit(items[index]);
        }
    }

    item_list_free(items);
}

static void fill_spells(void)
{
    int64_t hero = player_get_local_pc_obj();
    int spell;

    fill_kept_spells();

    for (spell = 0; spell < SPELL_COUNT; spell++) {
        if (LEVEL_FROM_SPELL(spell) == 0) {
            flip_picker_section(&picker, spell_college_name(COLLEGE_FROM_SPELL(spell)));
        }
        if (spell_is_known(hero, spell)) {
            add(FLIP_ACTION_SPELL, spell, OBJ_HANDLE_NULL);
        }
    }

    for_each_item(fill_item_spells);
}

static void fill_skills(void)
{
    int skill;

    flip_picker_section(&picker, "Skills");
    for (skill = 0; skill < SKILLS; skill++) {
        add(FLIP_ACTION_SKILL, skill, OBJ_HANDLE_NULL);
    }
    add(FLIP_ACTION_PICK_LOCKS, 0, OBJ_HANDLE_NULL);
}

static bool is_usable(int64_t item)
{
    return item_check_usable(player_get_local_pc_obj(), item) == ITEM_CANNOT_OK;
}

static bool is_reading(int64_t item)
{
    return obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_WRITTEN;
}

static void add_if_for_use(int64_t item)
{
    if (is_usable(item) && !is_reading(item) && !flip_action_throws(item)) {
        add_with(FLIP_ACTION_ITEM, item);
    }
}

static void add_if_for_reading(int64_t item)
{
    if (is_usable(item) && is_reading(item)) {
        add_with(FLIP_ACTION_ITEM, item);
    }
}

static void add_if_for_throwing(int64_t item)
{
    if (flip_action_throws(item)) {
        add_with(FLIP_ACTION_THROW, item);
    }
}

static void fill_items(void)
{
    flip_picker_section(&picker, "Use");
    for_each_item(add_if_for_use);

    flip_picker_section(&picker, "Throw");
    for_each_item(add_if_for_throwing);

    flip_picker_section(&picker, "Read");
    for_each_item(add_if_for_reading);
}

static void add_if_weapon(int64_t item)
{
    if (obj_field_int32_get(item, OBJ_F_TYPE) == OBJ_TYPE_WEAPON) {
        add_with(FLIP_ACTION_WEAPON, item);
    }
}

static void fill_attack(void)
{
    int part;

    flip_picker_section(&picker, "Weapon");
    for_each_item(add_if_weapon);
    add(FLIP_ACTION_WEAPON, 0, OBJ_HANDLE_NULL);

    if (called_shot_enabled()) {
        flip_picker_section(&picker, "Where to hit");
        for (part = 0; part < HIT_LOC_COUNT; part++) {
            add(FLIP_ACTION_AIM, part, OBJ_HANDLE_NULL);
        }
    }

    flip_picker_section(&picker, "Fight");
    if (feature_enabled(FEATURE_FIREARM_RELOADING)) {
        add(FLIP_ACTION_RELOAD, 0, OBJ_HANDLE_NULL);
    }
    add(FLIP_ACTION_FIGHT, 0, OBJ_HANDLE_NULL);
    add(FLIP_ACTION_TURNS, 0, OBJ_HANDLE_NULL);
}

// 0 is everyone, then the followers one by one.
static int place_of_whom(const int64_t* followers, int count)
{
    int index;

    for (index = 0; index < count; index++) {
        if (followers[index] == whom) {
            return index + 1;
        }
    }

    return 0;
}

static void turn_to_someone_else(int direction)
{
    int64_t followers[FLIP_MAX_FOLLOWERS];
    int count = flip_followers(followers);
    int place = (place_of_whom(followers, count) + direction + count + 1) % (count + 1);

    whom = place > 0 ? followers[place - 1] : OBJ_HANDLE_NULL;
}

static void fill_party(void)
{
    int64_t followers[FLIP_MAX_FOLLOWERS];
    int count = flip_followers(followers);
    char name[40] = "Everyone";
    int order;

    if (count == 0) {
        return;
    }

    if (place_of_whom(followers, count) == 0) {
        whom = OBJ_HANDLE_NULL;
    } else {
        flip_describe_name(whom, name, sizeof(name));
    }

    flip_picker_section(&picker, name);
    for (order = 0; order < follower_ui_order_count(); order++) {
        add(FLIP_ACTION_ORDER, order, whom);
    }
}

static void about(const FlipPickerEntry* entry, char* text, size_t size)
{
    FlipAction action = flip_action_of(entry);

    flip_action_explain(&action, text, size);
}

static void fill(void)
{
    static void (*const fillers[TAB_COUNT])(void) = {
        fill_favorites,
        fill_spells,
        fill_skills,
        fill_items,
        fill_attack,
        fill_party,
    };
    static const char* const nothing[TAB_COUNT] = {
        "Nothing yet. Y on the other tabs makes something a favorite. What you've used last shows up here too.",
        "You don't know any spells.",
        "",
        "There's nothing to use, throw or read in your pack.",
        "",
        "Nobody is with you.",
    };

    picker.tabs = tab_names;
    picker.tab_count = TAB_COUNT;
    picker.grid = picker.tab != TAB_ATTACK && picker.tab != TAB_PARTY;

    // Names that say little by themselves. Weapons need the room for their list.
    picker.about = picker.tab != TAB_ATTACK ? about : NULL;
    SDL_strlcpy(picker.nothing, nothing[picker.tab], sizeof(picker.nothing));
    SDL_strlcpy(picker.footer, choosing ? "Choose what L2 does from now on." : "", sizeof(picker.footer));

    flip_picker_begin(&picker);
    fillers[picker.tab]();
    flip_picker_end(&picker);
    refill_seconds = 0.0f;
}

// ----- The panel -----

static void go_to_tab(int tab)
{
    picker.tab = (tab + TAB_COUNT) % TAB_COUNT;
    flip_picker_restart(&picker);
    fill();
}

static void close_panel(void)
{
    flip_layer_close(&flip_actions_layer);
}

static void choose(const FlipAction* action)
{
    quick_action = *action;
    quick_is_chosen = true;

    quick_follower.type = OID_TYPE_NULL;
    if (action->kind == FLIP_ACTION_ORDER && action->thing != OBJ_HANDLE_NULL) {
        quick_follower = obj_get_id(action->thing);
    }
}

static void pick(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    FlipAction action;

    if (entry == NULL) {
        return;
    }

    action = flip_action_of(entry);
    if (choosing) {
        choose(&action);
        close_panel();
        return;
    }

    if (entry->reason[0] != '\0') {
        return;
    }

    if (!quick_is_chosen && flip_favorite_can_be(&action)) {
        quick_action = action;
    }

    // First, because the engine may open something of its own.
    close_panel();
    flip_action_start(&action);
}

// Says what has changed, if anything has: the engine may have refused, with its
// own reason.
static void toggle_favorite(const FlipAction* action, const char* name)
{
    bool was_favorite = flip_favorite_is(action);
    char text[160];

    flip_favorite_toggle(action);
    if (flip_favorite_is(action) != was_favorite) {
        SDL_snprintf(text, sizeof(text), was_favorite ? "%s is no longer a favorite." : "%s is a favorite now.", name);
        flip_message_str(text);
    }

    fill();
    flip_picker_settle(&picker);
}

// Making a favorite takes a tap. Losing one takes holding the button, because Y
// is also the one that ends a turn.
static void favorite(bool held)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    FlipAction action;
    char name[80];

    if (entry == NULL) {
        return;
    }

    // What was said about the last one doesn't matter any more.
    flip_notice_dismiss();

    action = flip_action_of(entry);
    SDL_strlcpy(name, entry->name, sizeof(name));
    if (!flip_favorite_can_be(&action)) {
        return;
    }

    if (flip_favorite_is(&action) && !held) {
        flip_message_str("It's a favorite already. Hold Y to take it off.");
    } else {
        toggle_favorite(&action, name);
    }
}

static void tap(FlipButton button)
{
    if (button == FLIP_Y) {
        favorite(false);
    }
}

static void hold(FlipButton button)
{
    if (button == FLIP_Y) {
        favorite(true);
    }
}

static void explain(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    FlipAction action;
    char text[2048];

    if (entry == NULL) {
        return;
    }

    action = flip_action_of(entry);
    flip_action_explain(&action, text, sizeof(text));

    flip_reader_clear(&flip_reader_page, entry->name);
    flip_reader_add(&flip_reader_page, FLIP_READER_LABEL, entry->note);
    flip_reader_add(&flip_reader_page, FLIP_READER_LABEL, entry->reason);
    flip_reader_add(&flip_reader_page, FLIP_READER_PLAIN, text);
    if (flip_reader_page.row_count > 0) {
        flip_reader_open_page();
    }
}

static bool press(FlipButton button)
{
    switch (button) {
    case FLIP_A:
        fill();
        if (flip_picker_is_steady(&picker)) {
            pick();
        } else {
            flip_redraw();
        }
        break;
    case FLIP_B:
        close_panel();
        break;
    case FLIP_X:
        explain();
        break;
    case FLIP_L1:
        go_to_tab(picker.tab - 1);
        break;
    case FLIP_R1:
        go_to_tab(picker.tab + 1);
        break;
    default:
        break;
    }

    return true;
}

static void step(int dx, int dy)
{
    if (dx != 0 && picker.tab == TAB_PARTY) {
        turn_to_someone_else(dx);
        fill();
        flip_picker_settle(&picker);
        return;
    }

    flip_picker_step(&picker, dx, dy);
}

static void tick(float seconds)
{
    refill_seconds += seconds;
    if (refill_seconds >= REFILL_SECONDS) {
        fill();
    }
}

static void draw(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    FlipHint hints[] = {
        { FLIP_A, NULL },
        { FLIP_Y, NULL },
        { FLIP_X, NULL },
        { FLIP_LEFT, NULL },
        { FLIP_B, "Close" },
    };

    if (entry != NULL) {
        FlipAction action = flip_action_of(entry);

        if (choosing) {
            hints[0].label = "Choose";
        } else if (entry->reason[0] == '\0') {
            hints[0].label = entry->kind == FLIP_ACTION_END_SPELL ? "End it" : "Do it";
        }
        if (flip_favorite_can_be(&action)) {
            hints[1].label = entry->favorite ? "Hold: unfavorite" : "Favorite";
        }
        if (picker.tab != TAB_PARTY && entry->kind < FLIP_ACTION_AIM) {
            hints[2].label = "Explain";
        }
        if (picker.tab == TAB_PARTY) {
            hints[3].label = "Someone else";
        }
    }

    flip_picker_draw(&picker, hints, SDL_arraysize(hints));
}

static void guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, choosing ? "Choose it for L2" : "Do it", NULL);
    flip_guide_button(FLIP_Y, "Make it a favorite", "Take it off");
    flip_guide_button(FLIP_X, "Explain it", NULL);
    flip_guide_pair(FLIP_L1, FLIP_R1, "Other tab", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    flip_picker_describe(&picker, text, size);
}

const FlipLayer flip_actions_layer = {
    .name = "actions",
    .still = FLIP_STILL_IN_FIGHT,
    .stick_steps = true,
    .press = press,
    .tap = tap,
    .hold = hold,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};

static void open_panel(bool to_choose)
{
    if (player_get_local_pc_obj() == OBJ_HANDLE_NULL) {
        return;
    }

    choosing = to_choose;
    whom = OBJ_HANDLE_NULL;
    go_to_tab(TAB_FAVORITES);
    if (picker.count == 0) {
        go_to_tab(TAB_SPELLS);
    }
    if (picker.count == 0) {
        go_to_tab(TAB_ITEMS);
    }
    flip_layer_open(&flip_actions_layer);
}

void flip_actions_open(void)
{
    open_panel(false);
}

// ----- The quick action -----

void flip_quick_action_choose(void)
{
    open_panel(true);
}

// False if it's an order to someone who isn't here.
static bool find_quick_follower(void)
{
    if (quick_action.kind != FLIP_ACTION_ORDER || quick_follower.type == OID_TYPE_NULL) {
        return true;
    }

    quick_action.thing = obj_pool_perm_lookup(quick_follower);
    return quick_action.thing != OBJ_HANDLE_NULL;
}

void flip_quick_action(void)
{
    char reason[80];

    if (quick_action.kind == FLIP_ACTION_NONE) {
        flip_quick_action_choose();
        return;
    }

    // It mustn't become an order to everyone.
    if (!find_quick_follower()) {
        flip_message_str("They aren't here.");
        return;
    }

    flip_action_blocker(&quick_action, reason, sizeof(reason));
    if (reason[0] != '\0') {
        flip_message_str(reason);
        return;
    }

    flip_action_start(&quick_action);
    flip_aim_at_target();
}

// As it would be in the grid, or NULL.
static const FlipPickerEntry* quick_entry(void)
{
    static FlipPicker only;

    flip_picker_begin(&only);
    if (quick_action.kind != FLIP_ACTION_NONE && find_quick_follower()) {
        flip_action_add(&only, &quick_action);
    }

    return only.count > 0 ? &(only.entries[0]) : NULL;
}

const char* flip_quick_action_name(void)
{
    const FlipPickerEntry* entry = quick_entry();

    return entry != NULL ? entry->name : "";
}

bool flip_quick_action_tell(char* text, size_t size, bool* possible)
{
    const FlipPickerEntry* entry = quick_entry();

    if (entry == NULL) {
        return false;
    }

    SDL_snprintf(text, size, "%s%s%s", entry->name, entry->note[0] != '\0' ? " \xB7 " : "", entry->note);
    *possible = entry->reason[0] == '\0';
    return true;
}

// ----- In the save -----

#define QUICK_FILE "save\\Current\\flip-quick.bin"
#define QUICK_VERSION 1

// A handle means nothing in the next session, but the object behind it has a
// number that stays.
typedef struct SavedAction {
    int version;
    int kind;
    int data;
    bool is_chosen;
    ObjectID thing;
} SavedAction;

void flip_actions_save(void)
{
    SavedAction saved;
    TigFile* file;

    if (!flip_enabled()) {
        return;
    }

    // Nothing of what's between the fields should get into the file.
    SDL_zero(saved);
    saved.version = QUICK_VERSION;
    saved.kind = quick_action.kind;
    saved.data = quick_action.data;
    saved.is_chosen = quick_is_chosen;
    saved.thing.type = OID_TYPE_NULL;
    if (quick_follower.type != OID_TYPE_NULL) {
        saved.thing = quick_follower;
    } else if (quick_action.thing != OBJ_HANDLE_NULL && obj_handle_is_valid(quick_action.thing)) {
        saved.thing = obj_get_id(quick_action.thing);
    }

    file = tig_file_fopen(QUICK_FILE, "wb");
    if (file != NULL) {
        tig_file_fwrite(&saved, sizeof(saved), 1, file);
        tig_file_fclose(file);
    }
}

static bool read_quick(SavedAction* saved)
{
    TigFile* file = tig_file_exists(QUICK_FILE, NULL) ? tig_file_fopen(QUICK_FILE, "rb") : NULL;
    bool whole;

    if (file == NULL) {
        return false;
    }

    whole = tig_file_fread(saved, sizeof(*saved), 1, file) == 1;
    tig_file_fclose(file);

    return whole && saved->version == QUICK_VERSION;
}

// Whether what it does can still be done is checked when it's used.
void flip_actions_load(void)
{
    SavedAction saved;

    quick_action = (FlipAction) { 0 };
    quick_is_chosen = false;
    quick_follower.type = OID_TYPE_NULL;
    if (!flip_enabled() || !read_quick(&saved)) {
        return;
    }

    quick_action.kind = (FlipActionKind)saved.kind;
    quick_action.data = saved.data;
    quick_is_chosen = saved.is_chosen;
    if (saved.kind == FLIP_ACTION_ORDER) {
        quick_follower = saved.thing;
    } else if (saved.thing.type != OID_TYPE_NULL) {
        quick_action.thing = obj_pool_perm_lookup(saved.thing);

        // Without it, a weapon would become bare hands.
        if (quick_action.thing == OBJ_HANDLE_NULL) {
            quick_action = (FlipAction) { 0 };
        }
    }
}

void flip_actions_reset(void)
{
    quick_action = (FlipAction) { 0 };
    quick_is_chosen = false;
    quick_follower.type = OID_TYPE_NULL;
    flip_favorites_reset();
    flip_action_forget_recent();
}
