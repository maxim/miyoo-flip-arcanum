#include <stdio.h>

#include "flip/describe.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/items.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/party.h"
#include "flip/story.h"
#include "flip/view.h"
#include "flip/worth.h"
#include "game/critter.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/player.h"
#include "game/skill.h"
#include "game/stat.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/mainmenu_ui.h"

// Two people's things next to each other: shops, followers, and somebody who
// identifies or repairs for money. What's in a container and theft are in
// loot.c.
//
// Theirs are on the left and the hero's on the right, as in the game's own
// window. Y does what one came for: buy or sell, take or give.

#define LINE_Y (FLIP_PAGE_TOP + 1)
#define TOP (LINE_Y + 30)
#define COLUMN_WIDTH 302
#define COLUMN_GAP 8
#define ROW_HEIGHT 28
#define MOST_ROWS 8
#define BAND_Y (TOP + MOST_ROWS * ROW_HEIGHT + 6)

#define REFRESH_SECONDS 0.25f

typedef enum Side {
    THEIRS,
    OURS,
    SIDE_COUNT,
} Side;

static FlipItems columns[SIDE_COUNT];
static Side side;

// What they say about the thing in focus, and what it costs.
static int64_t quoted_obj;
static char quote[1000];
static int price;

static int64_t hero(void)
{
    return player_get_local_pc_obj();
}

static int64_t other(void)
{
    return inven_ui_other_obj_get();
}

static InvenUiMode mode(void)
{
    return inven_ui_mode_get();
}

static bool is_active(void)
{
    return inven_ui_is_created() && mode() != INVEN_UI_MODE_INVENTORY;
}

// Somebody works on the hero's things, and has none to show.
static bool is_service(void)
{
    return mode() == INVEN_UI_MODE_NPC_IDENTIFY || mode() == INVEN_UI_MODE_NPC_REPAIR;
}

// In a shop. Followers share without money.
static bool is_shop(void)
{
    return mode() == INVEN_UI_MODE_BARTER && !inven_ui_other_is_follower();
}

static bool is_exchange(void)
{
    return mode() == INVEN_UI_MODE_BARTER && inven_ui_other_is_follower();
}

// What a follower has isn't the hero's to take any more once they've left, and
// nobody reaches into a pack that's somewhere else. That ends the page, whatever
// is on top of it.
void flip_trade_follow_party(void)
{
    int64_t left_obj = other();
    char name[80];
    char text[120];

    if (!is_active() || !is_exchange() || (flip_party_has(left_obj) && !critter_is_dead(left_obj))) {
        return;
    }

    if (intgame_mode_get() == INTGAME_MODE_QUANTITY) {
        intgame_quantity_answer(0);
    }
    inven_ui_destroy();

    // A death is told already.
    if (obj_handle_is_valid(left_obj) && !critter_is_dead(left_obj)) {
        flip_describe_name(left_obj, name, sizeof(name));
        snprintf(text, sizeof(text), "%s isn't with you any more.", name);
        flip_notice_add_important(flip_color_text, text);
    }
}

// The last step of making a hero.
static bool in_menu(void)
{
    return mainmenu_ui_is_active();
}

// How good both are in a fight goes below their things, in an exchange.
static int rows_shown(void)
{
    return is_exchange() ? MOST_ROWS - 1 : MOST_ROWS;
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

    changed = flip_items_fill(&(columns[OURS]), hero(), true, NULL);
    changed = flip_items_fill(&(columns[THEIRS]), is_service() ? OBJ_HANDLE_NULL : other(), true, NULL) || changed;
    if (is_service()) {
        side = OURS;
    }

    return changed;
}

static int64_t focused(void)
{
    return flip_items_focused_obj(&(columns[side]));
}

// ----- The price -----

static void forget_quote(void)
{
    quoted_obj = OBJ_HANDLE_NULL;
}

// Asks once for every thing that comes into focus, as that can run a script of
// the game.
static void ask_price(void)
{
    if (focused() == quoted_obj) {
        return;
    }

    quoted_obj = focused();
    quote[0] = '\0';
    price = 0;
    if (quoted_obj != OBJ_HANDLE_NULL && (is_shop() || is_service())) {
        SDL_strlcpy(quote, inven_ui_item_quote(quoted_obj, &price), sizeof(quote));
    }
    flip_redraw();
}

static void tick(float seconds)
{
    static float waited;
    static int their_gold;

    waited += seconds;
    if (waited > REFRESH_SECONDS) {
        waited = 0.0f;

        // Their purse isn't in the list, but it says what they can pay.
        if (refresh() || their_gold != item_gold_get(inven_ui_target_obj_get())) {
            their_gold = item_gold_get(inven_ui_target_obj_get());
            flip_redraw();
        }
    }

    ask_price();
}

// What changes hands for it: a merchant pays no more than they have. For coins
// and bullets it's the price of one.
static int payment_at(int asked)
{
    return is_shop() && side == OURS ? SDL_min(asked, item_gold_get(inven_ui_target_obj_get())) : asked;
}

static int payment(void)
{
    return payment_at(price);
}

static int payment_now(int64_t item_obj)
{
    int asked;

    inven_ui_item_quote(item_obj, &asked);
    return payment_at(asked);
}

// They can't pay what it's worth to them. The player may sell it anyway.
static bool pays_less(void)
{
    return payment() < price;
}

static bool is_stack(void)
{
    return item_stack_fields_get(focused(), NULL) != -1;
}

// The engine asks how many, except about the last one.
static bool asks_how_many(void)
{
    int field;

    return item_stack_fields_get(focused(), &field) != -1 && obj_field_int32_get(focused(), field) > 1;
}

static void write_payment(char* text, size_t size)
{
    if (pays_less() && payment() == 0) {
        snprintf(text, size, "has no gold");
    } else if (pays_less()) {
        snprintf(text, size, "only has %d gold", payment());
    } else {
        snprintf(text, size, is_stack() ? "%d gold each" : "%d gold", price);
    }
}

// What they say when there's no deal stays until the focus moves. After a deal
// it's only the price of what has just been sold.
static void keep_answer(bool deal)
{
    if (!inven_ui_is_created()) {
        return;
    }

    refresh();
    flip_items_settle(&(columns[side]));
    if (!deal && inven_ui_npc_says()[0] != '\0') {
        SDL_strlcpy(quote, inven_ui_npc_says(), sizeof(quote));
        price = 0;
        quoted_obj = focused();
    } else {
        forget_quote();
    }
    flip_redraw();
}

// ----- What can be done -----

typedef enum Action {
    ACTION_HAND_OVER,
    ACTION_HAND_OVER_AND_WEAR,
    ACTION_WEAR,
    ACTION_TAKE_OFF,
    ACTION_GAMBLE,
    ACTION_SERVE,
    ACTION_DROP,
    ACTION_NOTHING,
} Action;

static int64_t acting_on;

// In the shop before the game, going back undoes all of it.
static int gold_at_start;

static void rest(void);

// The price that was shown for it.
static int shown_payment;

// Whose it is now: the hero, the other one, or nobody here any more.
static int64_t owner_of(int64_t item_obj)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;

    if (!obj_handle_is_valid(item_obj) || !item_parent(item_obj, &owner_obj)) {
        return OBJ_HANDLE_NULL;
    }

    return owner_obj == hero() || owner_obj == other() ? owner_obj : OBJ_HANDLE_NULL;
}

static const char* hand_over_name(void)
{
    switch (mode()) {
    case INVEN_UI_MODE_BARTER:
        if (is_shop()) {
            return side == THEIRS ? "Buy" : "Sell";
        }
        return side == THEIRS ? "Take" : "Give";
    default:
        return "";
    }
}

static Action usual_action(void)
{
    if (focused() == OBJ_HANDLE_NULL || mode() == INVEN_UI_MODE_IDENTIFY) {
        return ACTION_NOTHING;
    }

    return is_service() ? ACTION_SERVE : ACTION_HAND_OVER;
}

static const char* usual_name(void)
{
    switch (usual_action()) {
    case ACTION_SERVE:
        return mode() == INVEN_UI_MODE_NPC_IDENTIFY ? "Identify" : "Repair";
    case ACTION_HAND_OVER:
        return hand_over_name();
    default:
        return "";
    }
}

static bool has_price(void)
{
    return is_shop() || is_service();
}

// Where it would be worn on the other side, or -1.
static int place_there(int action)
{
    return action == ACTION_HAND_OVER_AND_WEAR ? flip_item_place_for(focused(), side == OURS ? other() : hero()) : -1;
}

// Why this can't be done with the thing in focus. Empty if it can, or if they
// say it themselves. Somebody who works on a thing needn't be able to take it.
static const char* find_refusal(int action)
{
    int reason = ITEM_CANNOT_OK;
    bool hero_pays = is_service() || (is_shop() && side == THEIRS);

    if (focused() != OBJ_HANDLE_NULL && !is_service()) {
        reason = inven_ui_item_refusal(focused(), place_there(action));
    }
    if (reason != ITEM_CANNOT_OK) {
        return item_error_str(reason);
    }

    if (action == ACTION_HAND_OVER_AND_WEAR) {
        const char* blocker = flip_item_wear_blocker(focused(), side == OURS ? other() : hero(), -1);

        if (blocker[0] != '\0') {
            return blocker;
        }
    }

    return hero_pays && price > item_gold_get(hero()) ? "You don't have that much gold." : "";
}

// With the price, and nothing if it wouldn't work.
static const char* usual_hint(void)
{
    static char hint[40];

    if (find_refusal(usual_action())[0] != '\0') {
        return "";
    }
    if (!has_price()) {
        return usual_name();
    }
    if (quoted_obj != focused() || price <= 0) {
        return "";
    }

    if (pays_less()) {
        snprintf(hint, sizeof(hint), "%s...", usual_name());
    } else {
        snprintf(hint, sizeof(hint), "%s (%d)", usual_name(), price);
    }
    return hint;
}

static void hand_over(int64_t item_obj, bool then_wear)
{
    int64_t receiver_obj = owner_of(item_obj) == hero() ? other() : hero();

    // Straight onto the body if there's nothing in its place, or else through
    // the pack.
    inven_ui_item_hand_over(item_obj, then_wear ? flip_item_place_for(item_obj, receiver_obj) : -1);

    // Not if the deal failed.
    if (then_wear && inven_ui_is_created() && owner_of(item_obj) == receiver_obj && !flip_item_is_worn(item_obj)) {
        flip_item_wear(item_obj, receiver_obj, -1);
    }
}

static bool is_deal(int action)
{
    return action == ACTION_HAND_OVER || action == ACTION_HAND_OVER_AND_WEAR || action == ACTION_SERVE;
}

static void show_actions(void);

// What was asked about before losing a thing that the story needs.
static int asked_action;

// Selling only counts if they'd take it.
static bool loses(int action)
{
    return action == ACTION_DROP
        || (action == ACTION_HAND_OVER && is_shop() && side == OURS && payment_now(acting_on) > 0);
}

static void do_action(int action)
{
    int64_t owner_before = owner_of(acting_on);

    // It may be gone since it was shown.
    if (owner_before == OBJ_HANDLE_NULL) {
        return;
    }

    // Nobody pays another price than the one they agreed to.
    if (is_deal(action) && has_price() && payment_now(acting_on) != shown_payment) {
        forget_quote();
        if (acting_on == focused()) {
            show_actions();
        }
        return;
    }

    switch (action) {
    case ACTION_HAND_OVER:
        hand_over(acting_on, false);
        break;
    case ACTION_HAND_OVER_AND_WEAR:
        hand_over(acting_on, true);
        break;
    case ACTION_WEAR:
        flip_item_wear(acting_on, owner_before, -1);
        break;
    case ACTION_TAKE_OFF:
        flip_item_take_off(acting_on);
        break;
    case ACTION_GAMBLE:
        inven_ui_item_gamble(acting_on);
        break;
    case ACTION_SERVE:
        inven_ui_item_serve(acting_on);
        break;
    case ACTION_DROP:
        inven_ui_item_drop(acting_on);
        break;
    default:
        return;
    }

    if (is_deal(action) && has_price()) {
        rest();
    }

    // Money and ammunition can be gone once they've changed hands. And nobody says
    // anything when the hero only puts something on.
    keep_answer((owner_of(acting_on) != owner_before || !is_deal(action)) && action != ACTION_GAMBLE);
}

static void do_it_anyway(void)
{
    do_action(asked_action);
}

static void act(int action)
{
    asked_action = action;
    if (owner_of(acting_on) != OBJ_HANDLE_NULL && loses(action)
        && flip_story_asks(acting_on, action == ACTION_DROP ? "Drop it" : "Sell it", do_it_anyway)) {
        return;
    }

    do_action(action);
}

static void add_deal(Action action, const char* label)
{
    const char* blocker = find_refusal(action);
    char cost[40] = "";

    if (has_price() && price > 0) {
        write_payment(cost, sizeof(cost));
    } else if (has_price() && blocker[0] == '\0') {
        blocker = "They won't do that.";
    }
    flip_choice_add_with(action, label, cost, blocker);
}

static void add_wearing(int64_t item_obj)
{
    const char* label = is_exchange() && side == OURS ? "Put on yourself" : "Put on";

    flip_choice_add_with(ACTION_WEAR, label, "", flip_item_wear_blocker(item_obj, owner_of(item_obj), -1));
}

static void show_actions(void)
{
    int64_t item_obj = focused();
    bool wearable = flip_item_place(item_obj) != -1;
    char name[FLIP_ITEM_NAME_LENGTH];
    char label[FLIP_CHOICE_LENGTH];

    ask_price();
    acting_on = item_obj;
    shown_payment = payment();
    flip_describe_name(item_obj, name, sizeof(name));
    flip_choice_begin(name);
    add_deal(usual_action(), usual_name());

    if (wearable && ((is_shop() && side == THEIRS) || is_exchange())) {
        snprintf(label, sizeof(label), "%s and put on", hand_over_name());
        add_deal(ACTION_HAND_OVER_AND_WEAR, label);
    }
    if (side == OURS || is_exchange()) {
        if (flip_item_is_worn(item_obj)) {
            flip_choice_add(ACTION_TAKE_OFF, "Take off");
        } else if (wearable) {
            add_wearing(item_obj);
        }
        flip_choice_add(ACTION_DROP, "Drop");
    }
    if (is_shop() && side == THEIRS && !in_menu()) {
        flip_choice_add(ACTION_GAMBLE, "Gamble for it");
    }

    flip_choice_open(act);
}

// ----- Buttons -----

// Pressing A over and over would buy one thing after the other, and in a town
// nothing undoes that. So after a deal, A only counts again after a rest.
#define REST_MS 500

static Uint64 busy_until;

static void rest(void)
{
    busy_until = SDL_GetTicks() + REST_MS;
}

static bool is_resting(void)
{
    if (SDL_GetTicks() >= busy_until) {
        return false;
    }

    rest();
    return true;
}

// The shop has just opened, and isn't only back from under something.
static bool is_fresh = true;
static bool asked_how_many;

static void enter(void)
{
    static int64_t last_obj;

    if (is_fresh) {
        is_fresh = false;
        gold_at_start = item_gold_get(hero());
    }
    if (asked_how_many) {
        asked_how_many = false;
        rest();
    }

    // Somebody new: start with what they have.
    if (other() != last_obj) {
        last_obj = other();
        columns[THEIRS] = (FlipItems) { 0 };
        side = THEIRS;
    }

    forget_quote();
    refresh();
    if (columns[side].count == 0) {
        side = OURS;
    }
}

static void leave(void)
{
    is_fresh = !is_active();
    asked_how_many = intgame_mode_get() == INTGAME_MODE_QUANTITY;
}

static void explain(void)
{
    if (focused() != OBJ_HANDLE_NULL) {
        flip_item_open_explanation(focused());
    }
}

// Followers go round with the hero alone in between, as in the inventory.
static void go_to_follower(int by)
{
    int64_t obj = other();

    do {
        obj = flip_party_next(obj, by);
    } while (obj != hero() && !inven_ui_can_open_inven(hero(), obj));

    inven_ui_destroy();
    if (obj == hero()) {
        inven_ui_open(hero(), OBJ_HANDLE_NULL, INVEN_UI_MODE_INVENTORY);
    } else {
        inven_ui_open(hero(), obj, INVEN_UI_MODE_BARTER);
    }
}

static void go_back(void)
{
    if (!in_menu()) {
        inven_ui_destroy();
    } else if (item_gold_get(hero()) != gold_at_start) {
        flip_ask("Back to the points?",
            "All you've bought here goes back, and you get your gold again.",
            "Stay here",
            "Go back",
            mainmenu_ui_back);
    } else {
        mainmenu_ui_back();
    }
}

static void finish(void)
{
    if (in_menu()) {
        mainmenu_ui_press_button(0);
    } else {
        inven_ui_destroy();
    }
}

// Nothing else is next to this window, so L1 and R1 do the same as L2 and R2.
static void turn(int by)
{
    if (is_exchange()) {
        go_to_follower(by);
    } else if (!is_service()) {
        side = by < 0 ? THEIRS : OURS;
    }
}

static void buy_anyway(void)
{
    act(ACTION_HAND_OVER);
}

// Before one press costs a good part of what there is. Returns true if it asks.
static bool asks_to_buy(int64_t item_obj)
{
    int gold = item_gold_get(hero());
    char name[FLIP_ITEM_NAME_LENGTH];
    char unfit[60];
    char text[300];

    if (!is_shop() || side != THEIRS || price <= 0 || find_refusal(ACTION_HAND_OVER)[0] != '\0') {
        return false;
    }

    // How many comes next, with what they cost together.
    if (asks_how_many()) {
        return false;
    }

    flip_describe_name(item_obj, name, sizeof(name));
    if (flip_worth_is_unfit(item_obj, hero(), unfit, sizeof(unfit))) {
        snprintf(text, sizeof(text), "%s. It costs %d of your %d gold.", unfit, price, gold);
        flip_ask(name, text, "Leave it", "Buy it anyway", buy_anyway);
        return true;
    }

    // Making a hero, where a wrong press can still be taken back, but only all
    // of them at once.
    if (in_menu()) {
        snprintf(text, sizeof(text), "It costs %d gold and leaves you %d.", price, gold - price);
        flip_ask_likely(name, text, "Leave it", "Buy it", buy_anyway);
        return true;
    }

    return false;
}

static void press_y(void)
{
    int64_t item_obj = focused();

    if (usual_action() == ACTION_NOTHING) {
        return;
    }

    // Selling the shirt off one's back, or for less than it's worth to them,
    // shouldn't happen by accident.
    ask_price();
    if (is_shop() && side == OURS && (flip_item_is_worn(item_obj) || pays_less())) {
        show_actions();
        return;
    }

    acting_on = item_obj;
    shown_payment = payment();
    if (!asks_to_buy(item_obj)) {
        act(usual_action());
    }
}

static bool press(FlipButton button)
{
    refresh();
    flip_redraw();

    if ((button == FLIP_A || button == FLIP_Y) && !flip_items_are_steady(&(columns[side]))) {
        return true;
    }
    if (button == FLIP_A && is_resting()) {
        return true;
    }

    switch (button) {
    case FLIP_A:
        if (usual_action() != ACTION_NOTHING) {
            show_actions();
        }
        break;
    case FLIP_Y:
        press_y();
        break;
    case FLIP_X:
        explain();
        break;
    case FLIP_B:
        go_back();
        break;
    case FLIP_START:
        finish();
        break;
    case FLIP_L1:
    case FLIP_L2:
        turn(-1);
        break;
    case FLIP_R1:
    case FLIP_R2:
        turn(1);
        break;
    default:
        break;
    }

    return true;
}

static void step(int dx, int dy)
{
    refresh();
    if (dx != 0) {
        side = dx < 0 && !is_service() ? THEIRS : OURS;
        flip_redraw();
    } else {
        flip_items_step(&(columns[side]), dy);
    }
}

// ----- Drawing -----

static int column_x(Side which)
{
    return which == THEIRS ? FLIP_PAGE_MARGIN : FLIP_PAGE_MARGIN + COLUMN_WIDTH + COLUMN_GAP;
}

static int column_width(void)
{
    return is_service() ? FLIP_PAGE_WIDTH : COLUMN_WIDTH;
}

static void draw_title(void)
{
    char name[FLIP_ITEM_NAME_LENGTH];
    char title[160];

    if (in_menu()) {
        flip_page_begin("Buy what you need", NULL);
        return;
    }

    // A merchant's things are in a chest somewhere, which is the other side then.
    flip_describe_name(is_service() || is_shop() ? inven_ui_target_obj_get() : other(), name, sizeof(name));
    switch (mode()) {
    case INVEN_UI_MODE_BARTER:
        snprintf(title, sizeof(title), is_shop() ? "Trade with %s" : "Share with %s", name);
        break;
    case INVEN_UI_MODE_NPC_IDENTIFY:
        snprintf(title, sizeof(title), "%s identifies", name);
        break;
    case INVEN_UI_MODE_NPC_REPAIR:
        snprintf(title, sizeof(title), "%s repairs", name);
        break;
    default:
        SDL_strlcpy(title, name, sizeof(title));
        break;
    }
    flip_page_begin(title, NULL);
}

static void draw_heading(Side which)
{
    int64_t obj = which == OURS ? hero() : other();
    int x = is_service() ? FLIP_PAGE_MARGIN : column_x(which);
    char name[FLIP_ITEM_NAME_LENGTH];
    char text[80];
    int right = x + column_width() - 10;

    // Nobody to name, and no money.
    if (which == THEIRS && in_menu()) {
        flip_text(x + 8, LINE_Y, FLIP_TEXT_READ, flip_color_gold, "For sale");
        return;
    }

    // Weight matters to those who carry, and money where there's a price.
    if (which == OURS || is_shop()) {
        snprintf(text, sizeof(text), "%d gold", item_gold_get(which == OURS ? hero() : inven_ui_target_obj_get()));
    } else {
        snprintf(text, sizeof(text), "%d of %d stone", item_total_weight(obj), stat_level_get(obj, STAT_CARRY_WEIGHT));
    }
    right -= flip_text_width(FLIP_TEXT_READ, text);
    flip_text(right, LINE_Y, FLIP_TEXT_READ, flip_color_gold, text);

    if (which == OURS) {
        SDL_strlcpy(name, "You", sizeof(name));
    } else if (is_shop()) {
        SDL_strlcpy(name, "For sale", sizeof(name));
    } else {
        flip_describe_name(inven_ui_target_obj_get(), name, sizeof(name));
    }
    flip_text_fitted(x + 8, LINE_Y, right - x - 20, FLIP_TEXT_READ, which == side ? flip_color_text : flip_color_muted, name);
}

// Things of no use to the hero stand back in a shop.
static SDL_Color row_color(Side which, int64_t item_obj)
{
    char unfit[60];

    if (which != side || (which == THEIRS && is_shop() && flip_worth_is_unfit(item_obj, hero(), unfit, sizeof(unfit)))) {
        return flip_color_muted;
    }

    return flip_color_text;
}

static void draw_row(Side which, const SDL_Rect* row, const FlipItem* item)
{
    int cost = is_shop() ? inven_ui_item_price(item->obj) : 0;
    char word[16] = "";

    if (cost > 0) {
        snprintf(word, sizeof(word), item->count > 1 ? "%d each" : "%d", cost);
    }
    flip_item_draw_row_with(row, item, row_color(which, item->obj), word);
}

static void draw_column(Side which)
{
    FlipItems* column = &(columns[which]);
    SDL_Rect area = { is_service() ? FLIP_PAGE_MARGIN : column_x(which), TOP, column_width(), rows_shown() * ROW_HEIGHT };
    int first;
    int index;

    draw_heading(which);
    flip_list_follow(&(column->list), column->count, rows_shown());
    first = column->list.first;
    if (column->count == 0) {
        flip_text(area.x + 8, TOP, FLIP_TEXT_READ, flip_color_muted, "Nothing");
    }

    for (index = first; index < SDL_min(column->count, first + rows_shown()); index++) {
        SDL_Rect row = { area.x, TOP + (index - first) * ROW_HEIGHT, area.w - 8, ROW_HEIGHT };

        if (which == side && index == column->list.selected) {
            flip_focus(&row);
        }
        draw_row(which, &row, &(column->rows[index]));
    }
    flip_list_scrollbar(&area, &(column->list), column->count, rows_shown());

    if (is_exchange()) {
        int64_t obj = which == OURS ? hero() : other();
        int y = area.y + area.h + 4;

        flip_item_draw_ammo(flip_item_draw_totals(area.x + 8, y, obj) + 14, y, obj);
    }
}

// Whoever would have it next: what's given away is compared with what the
// follower wears.
static int64_t next_user(void)
{
    return is_exchange() && side == OURS ? other() : hero();
}

static void draw_band(void)
{
    SDL_Rect rule = { 0, BAND_Y - 4, FLIP_SCREEN_WIDTH, 1 };
    int line_height = flip_text_line_height(FLIP_TEXT_READ);
    int64_t item_obj = focused();
    const char* refusal = find_refusal(usual_action());
    int width = FLIP_PAGE_WIDTH;
    int y = BAND_Y;
    char name[FLIP_ITEM_NAME_LENGTH];
    FlipLine lines[2];
    int count;
    int index;

    flip_fill(&rule, (SDL_Color) { 126, 94, 48, 255 });

    if (item_obj != OBJ_HANDLE_NULL) {
        if (next_user() != hero()) {
            char user[60];

            flip_describe_name(next_user(), name, sizeof(name));
            snprintf(user, sizeof(user), "for %.50s", name);
            width -= flip_text_width(FLIP_TEXT_LABEL, user) + 12;
            flip_text(FLIP_PAGE_MARGIN + width + 12, y + 3, FLIP_TEXT_LABEL, flip_color_muted, user);
        }
        flip_describe_name(item_obj, name, sizeof(name));
        flip_text_fitted(FLIP_PAGE_MARGIN, y, width, FLIP_TEXT_READ, flip_color_gold, name);
        y += line_height;
    }

    // What they say comes first, because it has the price.
    count = quote[0] != '\0' ? flip_text_wrap(FLIP_TEXT_READ, FLIP_PAGE_WIDTH, quote, lines, 2) : 0;
    for (index = 0; index < SDL_min(count, 2); index++) {
        flip_text_line(FLIP_PAGE_MARGIN, y, FLIP_TEXT_READ, price > 0 ? flip_color_text : flip_color_fair, &(lines[index]));
        y += line_height;
    }

    if (refusal[0] != '\0') {
        flip_text_fitted(FLIP_PAGE_MARGIN, y, FLIP_PAGE_WIDTH, FLIP_TEXT_READ, flip_color_poor, refusal);
        y += line_height;
    }

    if (item_obj != OBJ_HANDLE_NULL) {
        SDL_Rect details = { FLIP_PAGE_MARGIN, y, FLIP_PAGE_WIDTH, FLIP_PAGE_BOTTOM - y };

        // Nobody would find out by themselves.
        if (in_menu()) {
            details.h -= line_height;
            flip_text(FLIP_PAGE_MARGIN,
                FLIP_PAGE_BOTTOM - line_height,
                FLIP_TEXT_LABEL,
                flip_color_muted,
                "Changed your mind? B and Start again bring all your gold back.");
        }
        flip_item_draw_details(&details, item_obj, next_user());
    }
}

static void draw(void)
{
    draw_title();
    if (!is_service()) {
        draw_column(THEIRS);
    }
    draw_column(OURS);
    draw_band();

    flip_page_hints((FlipHint[]) {
        { FLIP_A, usual_action() != ACTION_NOTHING ? "Do..." : "" },
        { FLIP_Y, usual_hint() },
        { FLIP_X, focused() != OBJ_HANDLE_NULL ? "Explain" : "" },
        { FLIP_R2, is_exchange() ? "Someone else" : "" },
        { FLIP_START, in_menu() ? "Start the game" : "" },
        { FLIP_B, in_menu() ? "Back" : "Close" },
        { 0, NULL },
    });
}

static void guide(void)
{
    flip_guide_dpad(is_service() ? "Move" : "Move, left and right to the other side");
    flip_guide_button(FLIP_A, "All that can be done with it", NULL);
    if (is_shop()) {
        flip_guide_button(FLIP_Y, "Buy it, or sell it", NULL);
    } else if (is_exchange()) {
        flip_guide_button(FLIP_Y, "Take it, or give it", NULL);
    } else {
        flip_guide_button(FLIP_Y, usual_name(), NULL);
    }
    flip_guide_button(FLIP_X, "Explain it", NULL);
    if (is_exchange()) {
        flip_guide_pair(FLIP_L1, FLIP_R1, "Another follower", NULL);
    }
    if (in_menu()) {
        flip_guide_button(FLIP_START, "Start the game", NULL);
    }
    flip_guide_button(FLIP_B, in_menu() ? "Back" : "Close", NULL);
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
        "side=%s row=%d theirs=%d ours=%d first=%d gold=%d price=%d payment=%d refused=%s differs=%s says=%s focus=%s",
        side == THEIRS ? "theirs" : "ours",
        columns[side].list.selected,
        columns[THEIRS].count,
        columns[OURS].count,
        columns[side].list.first,
        item_gold_get(hero()),
        price,
        payment(),
        find_refusal(usual_action()),
        flip_items_focused(&(columns[side])) != NULL ? flip_items_focused(&(columns[side]))->difference : "",
        quote,
        name);
}

const FlipLayer flip_trade_layer = {
    .name = "trade",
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
