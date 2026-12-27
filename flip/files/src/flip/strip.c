#include "flip/strip.h"

#include <stdio.h>
#include <string.h>

#include "flip/action.h"
#include "flip/fight.h"
#include "flip/layer.h"
#include "flip/locks.h"
#include "flip/opening.h"
#include "flip/paint.h"
#include "flip/panels.h"
#include "flip/pointer.h"
#include "flip/speech.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/view.h"
#include "flip/walk.h"
#include "flip/weapons.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/item.h"
#include "game/map.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/reload.h"
#include "game/stat.h"
#include "ui/combat_ui.h"

#define LEFT 8
#define RIGHT (FLIP_SCREEN_WIDTH - 8)
#define PROMPT_Y 449
#define STATUS_Y 422

#define BAR_WIDTH 84
#define BAR_HEIGHT 12

// Working out the price means finding the way there.
#define PRICE_SECONDS 0.12f

#define DOT_PITCH 9
#define DOT_HEIGHT 14
#define DOTS_WIDTH 144 // for all of them: with many, they get narrower
#define MOST_DOTS 36

// What another button does, and what that costs. Empty if there's nothing to tell.
typedef struct Tag {
    char text[80];
    bool possible;
} Tag;

// Everything that's shown, so a change is easy to see.
typedef struct Shown {
    char verb[24];
    char name[64];
    char detail[64];
    char trouble[64];
    bool is_helpless;
    bool has_button;
    bool muted;
    bool can_cancel;
    bool can_leave; // put the weapon away
    const char* offer;
    FlipButton offer_button;

    int health;
    int health_most;
    int fatigue;
    int fatigue_most;
    bool poisoned;
    bool tired;

    bool is_dead;
    bool in_combat;
    bool in_turns;
    bool our_turn;
    bool can_end_turn; // not in the first second of a fight
    int points;
    int points_most;
    int points_used; // by what A does
    Tag quick; // L2
    Tag other_weapon; // R2
    char weapon[40];
    int loaded;
    int capacity;
    int spare;
} Shown;

static Shown shown;

static FlipPrice price;
static bool has_price;
static bool can_leave;
static Tag quick;
static Tag other_weapon;
static float until_price;

// What somebody else wants to say.
static Shown said;
static bool is_said;

static const char* offer; // or NULL
static FlipButton offer_button;

// Who has a bar over their head. See `keep_heads`.
#define HEADS_KEEP_MS 250

typedef struct HeadsFor {
    int64_t map;
    int64_t actor;
    int64_t actor_place;
    int64_t hero_place;
} HeadsFor;

static int64_t heads[FLIP_MAX_THINGS];
static int head_count;
static HeadsFor heads_for;
static Uint64 heads_until;

// ----- What A does -----

static void copy(char* to, size_t size, const char* text)
{
    SDL_strlcpy(to, text != NULL ? text : "", size);
}

void flip_strip_say(const char* verb, const char* name, const char* detail, const char* trouble, int points)
{
    copy(said.verb, sizeof(said.verb), verb);
    copy(said.name, sizeof(said.name), name);
    copy(said.detail, sizeof(said.detail), detail);
    copy(said.trouble, sizeof(said.trouble), trouble);
    said.points_used = points;
    is_said = true;
}

void flip_strip_offer(FlipButton button, const char* label)
{
    offer = label;
    offer_button = button;
}

// What the original tells when the mouse is on it. Picking or bashing a lock says by
// itself that there is one.
static const char* lock_trouble(const FlipTarget* target)
{
    if (target->obj == OBJ_HANDLE_NULL || !object_is_lockable(target->obj)) {
        return "";
    }

    if ((obj_field_int32_get(target->obj, OBJ_F_FLAGS) & OF_TRAP_SPOTTED) != 0) {
        return "Trapped";
    }

    return target->verb == FLIP_VERB_OPEN || target->verb == FLIP_VERB_SEARCH ? flip_lock_trouble(target->obj) : "";
}

static void add_detail(Shown* now, const char* text)
{
    if (now->detail[0] != '\0') {
        SDL_strlcat(now->detail, " \xB7 ", sizeof(now->detail));
    }
    SDL_strlcat(now->detail, text, sizeof(now->detail));
}

static void add_price(Shown* now, const FlipTarget* target)
{
    char text[40];
    int part = flip_fight_part();

    if (price.gets_up) {
        add_detail(now, "gets up");
    }
    if (price.walks_closer) {
        add_detail(now, "walks closer");
    }
    if (price.chance >= 0) {
        if (part != HIT_LOC_TORSO) {
            add_detail(now, flip_fight_part_name(part));
        }
        snprintf(text, sizeof(text), "%d%%", price.chance);
        add_detail(now, text);
    }

    snprintf(text, sizeof(text), "%d AP", price.points);
    add_detail(now, text);

    if (price.fatigue > 0) {
        snprintf(text, sizeof(text), "%d fatigue", price.fatigue);
        add_detail(now, text);
    } else if (target->verb == FLIP_VERB_ATTACK && price.can_pay && !flip_fight_must_reload()) {
        snprintf(text, sizeof(text), "%d more after this", price.more);
        add_detail(now, text);
    }

    if (price.trouble != NULL) {
        copy(now->trouble, sizeof(now->trouble), price.trouble);
    } else if (!price.can_pay) {
        copy(now->trouble, sizeof(now->trouble), "Not enough AP");
    }
}

static void find_attack(Shown* now)
{
    char text[16];

    if (flip_fight_must_reload()) {
        bool jammed = reload_wielded_is_jammed(flip_hero());

        copy(now->verb, sizeof(now->verb), jammed ? "Clear the jam" : "Reload");
        copy(now->name, sizeof(now->name), now->weapon);
        return;
    }

    if (has_price) {
        return;
    }

    if (price.walks_closer) {
        add_detail(now, "walks closer");
    } else if (price.chance >= 0) {
        snprintf(text, sizeof(text), "%d%%", price.chance);
        add_detail(now, text);
    }
    copy(now->trouble, sizeof(now->trouble), price.trouble);
}

// Pressing something doesn't help then, and it has to be clear why.
static bool find_helplessness(Shown* now)
{
    const char* trouble = flip_hero_trouble();

    if (trouble == NULL) {
        return false;
    }

    now->is_helpless = true;
    copy(now->name, sizeof(now->name), trouble);
    copy(now->detail, sizeof(now->detail), "Nothing works until it passes");
    return true;
}

// What A would do about those who attack, once it counts.
static void find_first_answer(Shown* now, const FlipTarget* target)
{
    if (!flip_opening_refuses(FLIP_A) && !flip_fight_is_on() && target != NULL && target->enemy
        && flip_hero_trouble() == NULL) {
        now->offer = "Attack";
        now->offer_button = FLIP_A;
    } else if (flip_opening_holds()) {
        copy(now->detail, sizeof(now->detail), "Any button goes on");
    }
}

// The engine shows a picture and goes to its menu a few seconds later.
static void find_end(Shown* now)
{
    copy(now->name, sizeof(now->name), "You're dead.");
    copy(now->detail, sizeof(now->detail), "The menu comes up in a moment.");
}

static void find_prompt(Shown* now)
{
    const FlipTarget* target = flip_target();
    int64_t actor;

    if (now->is_dead) {
        find_end(now);
        return;
    }

    // What's wrong with the hero doesn't pass while the world waits for a button.
    if (!flip_opening_holds() && find_helplessness(now)) {
        return;
    }

    if (flip_opening_text(now->name, sizeof(now->name))) {
        find_first_answer(now, target);
        return;
    }

    if (now->in_turns && !now->our_turn) {
        actor = flip_fight_actor();
        now->muted = true;
        if (actor != OBJ_HANDLE_NULL) {
            flip_thing_name(actor, now->name, sizeof(now->name));
            SDL_strlcat(now->name, "'s turn", sizeof(now->name));
        } else {
            copy(now->verb, sizeof(now->verb), "Wait\x85");
        }
        return;
    }

    if (target == NULL) {
        // On the ground, A sends the hero there.
        now->has_button = flip_pointer_is_shown();
        copy(now->verb, sizeof(now->verb), now->has_button ? "Walk here" : "");
        if (now->in_combat && !now->has_button) {
            flip_opening_tell_afar(now->name, sizeof(now->name));
        }
        return;
    }

    now->has_button = true;
    copy(now->verb, sizeof(now->verb), flip_verb_name(target->verb));
    copy(now->name, sizeof(now->name), target->name);
    copy(now->trouble, sizeof(now->trouble), target->buried ? "Out of reach" : lock_trouble(target));
    if (target->verb == FLIP_VERB_ATTACK) {
        find_attack(now);
    }
    if (flip_is_bystander(target)) {
        copy(now->trouble, sizeof(now->trouble), "Not your enemy");
    }

    // In real time it's free, but the hero gets up before anything else.
    if (now->in_combat && !now->in_turns && critter_is_prone(flip_hero())) {
        add_detail(now, "gets up");
    }

    if (now->our_turn && has_price) {
        add_price(now, target);
        now->muted = flip_fight_refusal(&price) != NULL;
        now->points_used = SDL_min(price.points, now->points);
    }
}

static void use_said(Shown* now)
{
    now->has_button = said.verb[0] != '\0';
    now->muted = false;
    now->can_cancel = true;
    now->offer = offer;
    now->offer_button = offer_button;
    now->points_used = SDL_min(said.points_used, now->points);
    SDL_memcpy(now->verb, said.verb, sizeof(now->verb));
    SDL_memcpy(now->name, said.name, sizeof(now->name));
    SDL_memcpy(now->detail, said.detail, sizeof(now->detail));
    SDL_memcpy(now->trouble, said.trouble, sizeof(now->trouble));
}

// ----- How the hero is doing -----

static void find_weapon(Shown* now)
{
    int64_t hero = flip_hero();
    int64_t weapon = item_wield_get(hero, ITEM_INV_LOC_WEAPON);
    int ammo;

    now->spare = -1;
    if (weapon == OBJ_HANDLE_NULL) {
        copy(now->weapon, sizeof(now->weapon), "Fists");
        return;
    }

    flip_thing_name(weapon, now->weapon, sizeof(now->weapon));
    if (obj_field_int32_get(weapon, OBJ_F_TYPE) != OBJ_TYPE_WEAPON) {
        return;
    }

    now->capacity = reload_applies(hero, weapon) ? reload_display_capacity(weapon) : 0;
    now->loaded = now->capacity > 0 ? reload_loaded_get(weapon) : 0;
    ammo = item_weapon_ammo_type(weapon);
    if (ammo != 10000) {
        now->spare = item_ammo_quantity_get(hero, ammo);
    }
}

static void find_state(Shown* now)
{
    int64_t hero = flip_hero();

    now->is_dead = critter_is_dead(hero);
    now->health = object_hp_current(hero);
    now->health_most = object_hp_max(hero);
    now->fatigue = critter_fatigue_current(hero);
    now->fatigue_most = critter_fatigue_max(hero);
    now->tired = flip_fight_is_tired();
    now->poisoned = stat_level_get(hero, STAT_POISON_LEVEL) > 0;
    now->in_combat = combat_critter_is_combat_mode_active(hero);
    now->in_turns = flip_fight_is_on();
    now->our_turn = flip_fight_is_our_turn();
    now->can_end_turn = now->our_turn && !flip_opening_refuses(FLIP_Y);
    if (now->our_turn) {
        now->points = flip_fight_points();
        now->points_most = flip_fight_points_at_start();
    }
    if (now->in_combat) {
        now->can_leave = can_leave;
        find_weapon(now);
    }
    if (now->in_combat && !is_said) {
        now->quick = quick;
        now->other_weapon = other_weapon;
    }
    if (now->is_dead) {
        SDL_zero(now->quick);
        SDL_zero(now->other_weapon);
        now->our_turn = false;
        now->can_end_turn = false;
        now->can_leave = false;
    }
}

static bool any_enemy(void)
{
    const FlipTarget* target;
    int index;

    for (index = 0; (target = flip_target_at(index)) != NULL; index++) {
        if (target->enemy) {
            return true;
        }
    }

    return false;
}

static void find_quick(void)
{
    SDL_zero(quick);
    if (!flip_quick_action_tell(quick.text, sizeof(quick.text), &quick.possible)) {
        SDL_zero(quick);
    }
}

static void add_words(char* text, size_t size, const char* words)
{
    if (words[0] != '\0') {
        SDL_strlcat(text, " \xB7 ", size);
        SDL_strlcat(text, words, size);
    }
}

// With its price, as it's in the grid of actions.
static void tell_action(Tag* tag, const char* name, const FlipAction* action, int64_t item)
{
    char cost[48];
    char reason[80];

    flip_action_cost_with(action, item, cost, sizeof(cost));
    flip_action_blocker_with(action, item, reason, sizeof(reason));

    copy(tag->text, sizeof(tag->text), name);
    add_words(tag->text, sizeof(tag->text), cost);
    tag->possible = reason[0] == '\0';
}

// A gun that's loaded by hand has to be held on to: only holding R2 changes it.
static void find_other_weapon(void)
{
    static const FlipAction reload = { FLIP_ACTION_RELOAD, 0, OBJ_HANDLE_NULL };
    int64_t hero = flip_hero();
    int64_t next;
    FlipAction draw;
    char name[64];
    char text[80];
    bool by_hand = flip_weapon_loads_by_hand();

    SDL_zero(other_weapon);
    if (by_hand && reload_has_work(hero)) {
        tell_action(&other_weapon, reload_wielded_is_jammed(hero) ? "Clear the jam" : "Load", &reload, OBJ_HANDLE_NULL);
        return;
    }

    next = flip_weapon_after();
    if (next == OBJ_HANDLE_NULL) {
        return;
    }

    draw = flip_action_with(FLIP_ACTION_WEAPON, next);
    flip_thing_name(next, name, sizeof(name));
    snprintf(text, sizeof(text), by_hand ? "Hold: %s" : "%s", name);
    tell_action(&other_weapon, text, &draw, next);
}

// What L2 and R2 do and cost. Only our own turn has room for more decisions.
static void find_tags(void)
{
    if (flip_in_combat() && (!flip_fight_is_on() || flip_fight_is_our_turn())) {
        find_quick();
        find_other_weapon();
    } else {
        SDL_zero(quick);
        SDL_zero(other_weapon);
    }
}

// Whether A is about something else than when the price was worked out.
static bool is_price_old(void)
{
    static int64_t price_for;
    static int price_part;
    int64_t obj = flip_target() != NULL ? flip_target()->obj : OBJ_HANDLE_NULL;
    int part = flip_fight_part();
    bool is_old = obj != price_for || part != price_part;

    price_for = obj;
    price_part = part;
    return is_old;
}

void flip_strip_tick(float seconds)
{
    // Compared byte by byte, so what's between the fields has to be 0 as well.
    static Shown now;

    SDL_zero(now);
    until_price -= seconds;
    if (is_price_old() || until_price <= 0.0f) {
        until_price = PRICE_SECONDS;
        has_price = flip_fight_price(flip_target(), &price);
        can_leave = flip_fight_can_leave() && !any_enemy();
        find_tags();
    }

    find_state(&now);
    if (is_said) {
        use_said(&now);
        is_said = false;
        offer = NULL;
    } else {
        find_prompt(&now);
    }

    if (SDL_memcmp(&now, &shown, sizeof(now)) != 0) {
        shown = now;
        flip_redraw();
    }
}

// ----- Drawing -----

// What another button does, on the right.
static int draw_other(void)
{
    const char* label;
    FlipButton button;
    int width;

    if (shown.can_cancel) {
        button = FLIP_B;
        label = "Cancel";
    } else if (shown.can_leave) {
        button = FLIP_B;
        label = "Weapon away";
    } else if (shown.can_end_turn) {
        button = FLIP_Y;
        label = "End turn";
    } else {
        return RIGHT;
    }

    width = flip_hint_width(FLIP_TEXT_LABEL, button, label);
    flip_hint(RIGHT - width, PROMPT_Y + 1, FLIP_TEXT_LABEL, button, label);
    return RIGHT - width - 12;
}

static int draw_offer(int right)
{
    int width;

    if (shown.offer == NULL) {
        return right;
    }

    width = flip_hint_width(FLIP_TEXT_LABEL, shown.offer_button, shown.offer);
    flip_hint(right - width, PROMPT_Y + 1, FLIP_TEXT_LABEL, shown.offer_button, shown.offer);
    return right - width - 12;
}

static int detail_width(void)
{
    int width = 0;

    if (shown.detail[0] != '\0') {
        width += flip_text_width(FLIP_TEXT_LABEL, shown.detail) + 12;
    }
    if (shown.trouble[0] != '\0') {
        width += flip_text_width(FLIP_TEXT_LABEL, shown.trouble) + 12;
    }

    return width;
}

// On dark ground, because small red letters get lost on wood.
static void draw_trouble(int x, int y)
{
    SDL_Rect backdrop = {
        x - 5,
        y - 1,
        flip_text_width(FLIP_TEXT_LABEL, shown.trouble) + 10,
        flip_text_line_height(FLIP_TEXT_LABEL) + 2,
    };

    flip_backdrop(&backdrop);
    flip_text(x, y, FLIP_TEXT_LABEL, flip_color_poor, shown.trouble);
}

static void draw_prompt(int right)
{
    char text[128];
    SDL_Color color = shown.is_helpless ? flip_color_poor : shown.muted ? flip_color_muted : flip_color_text;
    int small = PROMPT_Y + flip_text_line_height(FLIP_TEXT_READ) - flip_text_line_height(FLIP_TEXT_LABEL) - 1;
    int details = detail_width();
    int x = LEFT;
    int room;

    if (shown.verb[0] == '\0' && shown.name[0] == '\0') {
        return;
    }

    if (shown.has_button) {
        x = flip_button(x, PROMPT_Y, FLIP_TEXT_READ, FLIP_A) + 6;
    }

    snprintf(text, sizeof(text), "%s%s%s", shown.verb, shown.verb[0] != '\0' && shown.name[0] != '\0' ? ": " : "", shown.name);
    room = SDL_max(right - x - details, 60);
    flip_text_shorten(text, FLIP_TEXT_READ, room);
    x = flip_text_outlined(x, PROMPT_Y, FLIP_TEXT_READ, color, text);

    if (shown.detail[0] != '\0') {
        x = flip_text_outlined(x + 12, small, FLIP_TEXT_LABEL, flip_color_gold, shown.detail);
    }
    if (shown.trouble[0] != '\0') {
        draw_trouble(x + 12, small);
    }
}

// One dot for each action point: used ones are empty, and those A would take
// are pale.
static int draw_points(int x, int y)
{
    int most = SDL_min(shown.points_most, MOST_DOTS);
    int left = shown.points - shown.points_used;
    int pitch = SDL_min(DOT_PITCH, DOTS_WIDTH / SDL_max(most, 1));
    char text[16];
    int index;

    for (index = 0; index < most; index++) {
        SDL_Rect dot = { x + index * pitch, y + 3, pitch > 5 ? pitch - 2 : pitch - 1, DOT_HEIGHT };

        if (index < left) {
            flip_fill(&dot, flip_color_gold);
        } else if (index < shown.points) {
            flip_fill(&dot, flip_color_text);
        } else {
            flip_fill(&dot, (SDL_Color) { 90, 78, 60, 255 });
        }
    }

    snprintf(text, sizeof(text), "%d AP", shown.points);
    return flip_text(x + most * pitch + 5, y, FLIP_TEXT_LABEL, flip_color_gold, text) + 14;
}

static int draw_bar(int x, int y, int value, int most, SDL_Color color)
{
    int line_height = flip_text_line_height(FLIP_TEXT_LABEL);
    SDL_Rect bar = { x, y + (line_height - BAR_HEIGHT) / 2, BAR_WIDTH, BAR_HEIGHT };
    char text[16];

    flip_bar(&bar, most > 0 ? (float)value / (float)most : 0.0f, color);
    snprintf(text, sizeof(text), "%d", value);
    return flip_text(x + BAR_WIDTH + 5, y, FLIP_TEXT_LABEL, flip_color_text, text) + 12;
}

static SDL_Color health_color(void)
{
    return shown.poisoned ? (SDL_Color) { 98, 158, 60, 255 } : (SDL_Color) { 190, 48, 36, 255 };
}

// Red like health once it's a matter of life.
static SDL_Color fatigue_color(void)
{
    return shown.tired ? (SDL_Color) { 214, 84, 40, 255 } : (SDL_Color) { 62, 112, 190, 255 };
}

static void ammunition_text(char* text, size_t size)
{
    if (shown.capacity > 0) {
        snprintf(text, size, "%d/%d  +%d", shown.loaded, shown.capacity, SDL_max(shown.spare, 0));
    } else if (shown.spare >= 0) {
        snprintf(text, size, "%d", shown.spare);
    } else {
        text[0] = '\0';
    }
}

// Without enough room, the name gets shorter, and not the ammunition.
static void draw_weapon(int left, int y)
{
    char name[sizeof(shown.weapon)];
    char ammunition[32];
    bool empty = (shown.capacity > 0 && shown.loaded == 0) || shown.spare == 0;
    SDL_Color color = empty ? flip_color_poor : flip_color_text;
    int x = RIGHT - 6;

    ammunition_text(ammunition, sizeof(ammunition));
    if (ammunition[0] != '\0') {
        x -= flip_text_width(FLIP_TEXT_LABEL, ammunition);
        flip_text(x, y, FLIP_TEXT_LABEL, color, ammunition);
        x -= 10;
    }

    SDL_strlcpy(name, shown.weapon, sizeof(name));
    flip_text_shorten(name, FLIP_TEXT_LABEL, x - left);
    flip_text(x - flip_text_width(FLIP_TEXT_LABEL, name), y, FLIP_TEXT_LABEL, color, name);
}

static int tag_height(const Tag* tag)
{
    return tag->text[0] != '\0' ? flip_text_line_height(FLIP_TEXT_LABEL) + 6 : 0;
}

int flip_strip_tags_height(void)
{
    return tag_height(&(shown.quick)) + tag_height(&(shown.other_weapon));
}

static int tag_width(const Tag* tag, FlipButton button)
{
    return tag->text[0] != '\0'
        ? flip_button_width(FLIP_TEXT_LABEL, button) + 5 + flip_text_width(FLIP_TEXT_LABEL, tag->text) + 12
        : 0;
}

int flip_strip_tags_width(void)
{
    return SDL_max(tag_width(&(shown.quick), FLIP_L2), tag_width(&(shown.other_weapon), FLIP_R2)) + 4;
}

// Returns where it begins.
static int draw_tag(const Tag* tag, FlipButton button, int bottom)
{
    SDL_Color color = tag->possible ? flip_color_text : flip_color_poor;
    SDL_Rect backdrop;
    int x;

    if (tag->text[0] == '\0') {
        return bottom;
    }

    backdrop.w = tag_width(tag, button);
    backdrop.h = tag_height(tag) - 2;
    backdrop.x = FLIP_SCREEN_WIDTH - 4 - backdrop.w;
    backdrop.y = bottom - 2 - backdrop.h;

    flip_backdrop(&backdrop);
    x = flip_button(backdrop.x + 6, backdrop.y + 2, FLIP_TEXT_LABEL, button) + 5;
    flip_text(x, backdrop.y + 2, FLIP_TEXT_LABEL, color, tag->text);
    return backdrop.y;
}

// Just above the strip, on the right.
static void draw_tags(int bottom)
{
    draw_tag(&(shown.other_weapon), FLIP_R2, draw_tag(&(shown.quick), FLIP_L2, bottom));
}

static int draw_fight(void)
{
    SDL_Rect backdrop = { 4, STATUS_Y - 4, FLIP_SCREEN_WIDTH - 8, FLIP_SCREEN_HEIGHT - STATUS_Y + 2 };
    int x = LEFT + 4;

    flip_backdrop(&backdrop);
    x = draw_bar(x, STATUS_Y, shown.health, shown.health_most, health_color());
    x = draw_bar(x, STATUS_Y, shown.fatigue, shown.fatigue_most, fatigue_color());
    if (shown.our_turn) {
        x = draw_points(x, STATUS_Y);
    }
    draw_weapon(x, STATUS_Y);
    draw_tags(backdrop.y);
    return backdrop.y;
}

// Outside of a fight only what's missing something, small and out of the way.
static void draw_quiet_state(void)
{
    SDL_Rect bar = { RIGHT - BAR_WIDTH, FLIP_SCREEN_HEIGHT - 16, BAR_WIDTH, 8 };

    if (shown.fatigue < shown.fatigue_most) {
        flip_bar(&bar, (float)shown.fatigue / (float)SDL_max(shown.fatigue_most, 1), fatigue_color());
        bar.y -= 11;
    }
    if (shown.health < shown.health_most || shown.poisoned) {
        flip_bar(&bar, (float)shown.health / (float)SDL_max(shown.health_most, 1), health_color());
    }
}

int flip_strip_draw(void)
{
    int top = PROMPT_Y;
    int right = RIGHT - BAR_WIDTH - 12;

    if (shown.in_combat) {
        top = draw_fight();
        right = draw_offer(draw_other());
    } else if (shown.can_cancel) {
        right = draw_offer(draw_other());
    } else {
        draw_quiet_state();
    }

    draw_prompt(right);
    return top;
}

// ----- Over the heads -----

// Looking through everybody around takes too long to do it for each picture. So who
// gets a bar is only found again when it may have changed, or after a while. Where
// they are and how they are is always looked up.
static void find_heads(void)
{
    static FlipThing things[FLIP_MAX_THINGS];
    int count = flip_things_around(things, FLIP_MAX_THINGS);
    int index;

    head_count = 0;
    for (index = 0; index < count; index++) {
        int64_t obj = things[index].obj;

        if (flip_is_critter(obj) && !critter_is_dead(obj) && (flip_is_ours(obj) || flip_is_enemy(obj))) {
            heads[head_count++] = obj;
        }
    }
}

static int64_t place_of(int64_t obj)
{
    return obj != OBJ_HANDLE_NULL && obj_handle_is_valid(obj) ? flip_place_of(obj) : 0;
}

static void keep_heads(void)
{
    HeadsFor now = {
        .map = map_current_map(),
        .actor = flip_fight_actor(),
        .hero_place = place_of(flip_hero()),
    };

    now.actor_place = place_of(now.actor);

    if (SDL_memcmp(&now, &heads_for, sizeof(now)) != 0 || SDL_GetTicks() >= heads_until) {
        find_heads();
        heads_for = now;
        heads_until = SDL_GetTicks() + HEADS_KEEP_MS;
    }
}

static void draw_head(int64_t obj, bool aimed_at)
{
    int width = aimed_at ? 46 : 32;
    SDL_FPoint head;
    SDL_Rect bar;
    TigRect rect;

    object_get_rect(obj, 0, &rect);
    head = flip_view_to_screen(flip_feet_of(obj).x, (float)rect.y);
    bar = (SDL_Rect) { (int)head.x - width / 2, (int)head.y - 10, width, aimed_at ? 7 : 5 };

    // Zoomed in, whom A is about may be off the screen. Then it's at the edge, on their side.
    if (aimed_at) {
        bar.x = SDL_clamp(bar.x, 8, FLIP_SCREEN_WIDTH - 8 - bar.w);
        bar.y = SDL_clamp(bar.y, 8, STATUS_Y - 16);
    }

    // Only the target's own is worth a line through what somebody says.
    if (!aimed_at && flip_speech_covers(&bar)) {
        return;
    }

    flip_bar(&bar, (float)object_hp_current(obj) / (float)SDL_max(object_hp_max(obj), 1),
        flip_is_ours(obj) ? flip_color_good : health_color());
}

static bool shows_head(int64_t obj)
{
    return obj != OBJ_HANDLE_NULL && obj_handle_is_valid(obj)
        && flip_is_critter(obj) && !critter_is_dead(obj) && flip_thing_is_seen(obj);
}

void flip_strip_draw_heads(void)
{
    const FlipTarget* target = flip_target();
    int64_t aimed_at = target != NULL ? target->obj : OBJ_HANDLE_NULL;
    int index;

    if (!shown.in_combat) {
        return;
    }

    keep_heads();
    for (index = 0; index < head_count; index++) {
        if (heads[index] != aimed_at && shows_head(heads[index])) {
            draw_head(heads[index], false);
        }
    }

    // Also when it's neither a friend nor an enemy.
    if (shows_head(aimed_at)) {
        draw_head(aimed_at, true);
    }
}

void flip_strip_text(char* text, size_t size)
{
    snprintf(text, size, "%s%s%s%s%s%s%s",
        shown.verb,
        shown.verb[0] != '\0' && shown.name[0] != '\0' ? ": " : "",
        shown.name,
        shown.detail[0] != '\0' ? " (" : "",
        shown.detail,
        shown.detail[0] != '\0' ? ")" : "",
        shown.trouble);
}

void flip_strip_tags_text(char* text, size_t size)
{
    snprintf(text, size, "L2=%s%s R2=%s%s",
        shown.quick.text, shown.quick.text[0] != '\0' && !shown.quick.possible ? " (no)" : "",
        shown.other_weapon.text, shown.other_weapon.text[0] != '\0' && !shown.other_weapon.possible ? " (no)" : "");
}
