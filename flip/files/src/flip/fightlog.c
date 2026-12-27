#include "flip/fightlog.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "flip/fight.h"
#include "flip/flip.h"
#include "flip/layer.h"
#include "flip/paint.h"
#include "flip/strip.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/view.h"
#include "game/combat.h"
#include "game/combat_feedback.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/object.h"

#define MAX_LINES 4
#define LEFT 8
#define PADDING 8

// The whole screen, if it takes that much. Where it lies over somebody it moves away.
#define WIDEST (FLIP_SCREEN_WIDTH - 2 * (LEFT + PADDING))

// What names keep when a line would get longer than that: what came of it matters more.
#define SHORT_NAME 150

#define ARROW " \xBB "
#define NO_DAMAGE "no damage"

// How long it stays on the screen when nothing new happens, and how long it takes
// to fade then.
#define READING_SECONDS 5.0f
#define FADE_SECONDS 0.4f
#define FADE_STEPS 5

// Once the fight is over, nobody asks for it any more.
#define FORGET_SECONDS 7.0f

// How often we look whether it covers somebody.
#define LOOK_SECONDS 0.2f

// Below the notices.
#define TOP 60

// What follows an attack this closely is part of it.
#define SAME_ATTACK_SECONDS 0.5f

typedef struct Person {
    int64_t obj;
    char name[40];
    SDL_Color color;
} Person;

typedef struct Line {
    Person attacker; // without a name if nobody attacked
    Person target;
    const char* part; // of the body, if it was aimed at, or NULL
    char means[40]; // the weapon or the spell, or empty
    char hurt[48]; // "11 damage"
    char end[16]; // "dies"
    char others[160]; // "Critical hit, Stunned"

    // The same as it's written on the screen.
    char who[96];
    char whom[96];
    char deed[232];
} Line;

// The newest is last.
static Line lines[MAX_LINES];
static int count;
static float since_line;

// Those before this one have faded already.
static int first_shown;

// The corner it's in, and whether someone is behind it wherever it goes. Then only
// the last line is shown.
static int corner;
static bool is_thin;
static float until_look;
static int bottom_of_screen; // what's free, above the strip

// The attack that's being worked out, until something comes of it.
static Person attacker;
static int64_t attacked;
static const char* attacked_part;
static char attacked_with[40];
static bool has_attack;

// The engine floats the damage too, but we have it already.
static int64_t told_damage_of;

static Person describe(int64_t obj)
{
    Person person = { 0 };

    person.obj = obj;
    if (obj == flip_hero()) {
        SDL_strlcpy(person.name, "You", sizeof(person.name));
    } else {
        flip_thing_name(obj, person.name, sizeof(person.name));
    }

    if (flip_is_ours(obj)) {
        person.color = flip_color_good;
    } else {
        person.color = flip_is_enemy(obj) ? flip_color_poor : flip_color_gold;
    }

    return person;
}

static Line* add_line(int64_t target)
{
    if (count == MAX_LINES) {
        SDL_memmove(&(lines[0]), &(lines[1]), (MAX_LINES - 1) * sizeof(*lines));
        count--;
        first_shown = SDL_max(first_shown - 1, 0);
    }

    SDL_zero(lines[count]);
    lines[count].target = describe(target);
    return &(lines[count++]);
}

static void add_words(char* text, size_t size, const char* words)
{
    if (words[0] != '\0') {
        SDL_strlcat(text, text[0] != '\0' ? ", " : "", size);
        SDL_strlcat(text, words, size);
    }
}

static int width_of(const Line* line)
{
    int width = flip_text_width(FLIP_TEXT_LABEL, line->whom)
        + flip_text_width(FLIP_TEXT_LABEL, ": ")
        + flip_text_width(FLIP_TEXT_LABEL, line->deed);

    if (line->who[0] != '\0') {
        width += flip_text_width(FLIP_TEXT_LABEL, line->who) + flip_text_width(FLIP_TEXT_LABEL, ARROW);
    }

    return width;
}

// "Wolf", or "Ada (Harm)" with what they did it with.
static void write_who(Line* line, bool with_means)
{
    bool means = with_means && line->means[0] != '\0';

    snprintf(line->who, sizeof(line->who), means ? "%s (%s)" : "%s", line->attacker.name, line->means);
}

// "Wolf (Arms)", or "Wolf". A long name gives way, and not the part.
static void write_whom(Line* line, int widest)
{
    char name[sizeof(line->target.name)];

    SDL_strlcpy(name, line->target.name, sizeof(name));
    flip_text_shorten(name, FLIP_TEXT_LABEL, widest);
    snprintf(line->whom, sizeof(line->whom), line->part != NULL ? "%s (%s)" : "%s", name, line->part);
}

// What came of it goes first, as the end of a line may not fit: "11 damage, dies,
// Critical hit". When a line is too long, the weapon goes, and then the names get
// shorter.
static void write_line(Line* line)
{
    // It says nothing about a spell that did something else.
    bool only_others = strcmp(line->hurt, NO_DAMAGE) == 0 && line->others[0] != '\0';

    line->deed[0] = '\0';
    add_words(line->deed, sizeof(line->deed), only_others ? "" : line->hurt);
    add_words(line->deed, sizeof(line->deed), line->end);
    add_words(line->deed, sizeof(line->deed), line->others);

    write_who(line, true);
    write_whom(line, WIDEST);
    if (width_of(line) > WIDEST) {
        write_who(line, false);
    }
    if (width_of(line) > WIDEST) {
        flip_text_shorten(line->who, FLIP_TEXT_LABEL, SHORT_NAME);
        write_whom(line, SHORT_NAME);
    }
}

// The attack that's being worked out begins a line, and what follows closely belongs
// to it.
static Line* line_about(int64_t target)
{
    Line* line = count > 0 ? &(lines[count - 1]) : NULL;

    if (has_attack && attacked == target) {
        line = add_line(target);
        line->attacker = attacker;
        line->part = attacked_part;
        SDL_strlcpy(line->means, attacked_with, sizeof(line->means));
        has_attack = false;
    } else if (line == NULL || line->target.obj != target || since_line >= SAME_ATTACK_SECONDS) {
        line = add_line(target);
    }

    return line;
}

static void finish_line(Line* line)
{
    write_line(line);
    since_line = 0.0f;
    flip_redraw();
}

static void add_hurt(int64_t target, const char* hurt)
{
    Line* line = line_about(target);

    add_words(line->hurt, sizeof(line->hurt), hurt);
    finish_line(line);
}

static void add_other(int64_t target, const char* other)
{
    Line* line = line_about(target);

    add_words(line->others, sizeof(line->others), other);
    finish_line(line);
}

// ----- What the engine tells -----

void flip_log_attack(int64_t source, int64_t target, int64_t weapon, int hit_loc)
{
    has_attack = false;
    if (!flip_enabled() || !flip_is_critter(source) || !flip_is_critter(target)) {
        return;
    }

    attacker = describe(source);
    attacked = target;
    attacked_part = hit_loc != HIT_LOC_TORSO ? flip_fight_part_name(hit_loc) : NULL;
    attacked_with[0] = '\0';
    if (weapon != OBJ_HANDLE_NULL) {
        flip_thing_name(weapon, attacked_with, sizeof(attacked_with));
    }
    has_attack = true;
}

void flip_log_spell(int64_t source, int64_t target, int spell)
{
    if (!flip_enabled() || !flip_is_critter(source) || !flip_is_critter(target)) {
        return;
    }

    attacker = describe(source);
    attacked = target;
    attacked_part = NULL;
    SDL_strlcpy(attacked_with, magictech_spell_name(spell), sizeof(attacked_with));
    has_attack = true;
}

void flip_log_outcome(int64_t target, bool hits)
{
    if (!flip_enabled() || !has_attack || !flip_in_combat()) {
        return;
    }

    // The original never says that a blow missed. The community's rules do, and then
    // it's in the log by now.
    if (!hits && attacked == target) {
        add_hurt(target, COMBAT_FEEDBACK_MISS);
    }

    // The original turns a fumble on whoever made it. A shot or a throw then comes to
    // nothing, and a grenade lies at their feet, all without a word.
    if (hits && attacked != target && attacker.obj == target) {
        add_hurt(attacked, "Fumbled");
    }
}

void flip_log_death(int64_t obj)
{
    Line* line;

    if (!flip_enabled() || !flip_is_critter(obj) || !flip_in_combat()) {
        return;
    }

    line = line_about(obj);
    SDL_strlcpy(line->end, obj == flip_hero() ? "die" : "dies", sizeof(line->end));
    finish_line(line);
}

void flip_log_damage(int64_t target, int damage, int fatigue)
{
    char deed[64];

    if (!flip_enabled() || !flip_is_critter(target) || !flip_in_combat()) {
        return;
    }

    if (fatigue > 0 && damage > 0) {
        snprintf(deed, sizeof(deed), "%d damage, %d fatigue", damage, fatigue);
    } else if (fatigue > 0) {
        snprintf(deed, sizeof(deed), "%d fatigue", fatigue);
    } else if (damage > 0) {
        snprintf(deed, sizeof(deed), "%d damage", damage);
    } else {
        SDL_strlcpy(deed, NO_DAMAGE, sizeof(deed));
    }

    add_hurt(target, deed);
    told_damage_of = target;
}

static bool has_digit(const char* text)
{
    while (*text != '\0') {
        if (isdigit((unsigned char)*text++)) {
            return true;
        }
    }

    return false;
}

void flip_log_float(int64_t obj, const char* text)
{
    if (!flip_enabled() || text == NULL || text[0] == '\0' || !flip_is_critter(obj) || !flip_in_combat()) {
        return;
    }

    if (obj == told_damage_of && has_digit(text)) {
        told_damage_of = OBJ_HANDLE_NULL;
        return;
    }

    // Loading a gun has nothing to do with the last attack.
    if (SDL_strncmp(text, "Load", 4) == 0 || SDL_strncmp(text, "Reload", 6) == 0) {
        since_line = SAME_ATTACK_SECONDS;
    }

    add_other(obj, text);
}

// ----- On the screen -----

static bool is_shown(void)
{
    return first_shown < count;
}

static float strength(void)
{
    float faded = (since_line - READING_SECONDS) / FADE_SECONDS;

    // In steps, so it isn't drawn anew more often than it changes.
    return 1.0f - ceilf(SDL_clamp(faded, 0.0f, 1.0f) * FADE_STEPS) / FADE_STEPS;
}

static void look_who_is_behind(float seconds);

static void fade(void)
{
    static float before = 1.0f;
    float now = strength();

    if (now != before) {
        before = now;
        flip_redraw();
    }
    if (now <= 0.0f) {
        first_shown = count;
    }
}

void flip_fightlog_tick(float seconds)
{
    since_line += seconds;
    told_damage_of = OBJ_HANDLE_NULL;

    if (count > 0 && since_line > FORGET_SECONDS && !flip_in_combat()) {
        flip_fightlog_clear();
    }

    fade();
    look_who_is_behind(seconds);
}

void flip_fightlog_clear(void)
{
    count = 0;
    first_shown = 0;
    has_attack = false;
    flip_redraw();
}

static SDL_Color faded(SDL_Color color, float strength)
{
    color.a = (Uint8)((float)color.a * strength);
    return color;
}

static void draw_line(const Line* line, int x, int y, float strength)
{
    SDL_Color text = faded(flip_color_text, strength);
    int end = x + WIDEST;

    if (line->who[0] != '\0') {
        x = flip_text(x, y, FLIP_TEXT_LABEL, faded(line->attacker.color, strength), line->who);
        x = flip_text(x, y, FLIP_TEXT_LABEL, faded(flip_color_muted, strength), ARROW);
    }

    x = flip_text(x, y, FLIP_TEXT_LABEL, faded(line->target.color, strength), line->whom);
    x = flip_text(x, y, FLIP_TEXT_LABEL, text, ": ");
    flip_text_fitted(x, y, SDL_max(end - x, 0), FLIP_TEXT_LABEL, text, line->deed);
}

// ----- Where it is -----

// The lower left is best: the eyes are at the strip anyway. The lower right has
// what L2 and R2 do, and a long line goes above that.
static SDL_Rect place_in(int which, int first)
{
    SDL_Rect place = { LEFT, 0, 0, 0 };
    int index;

    for (index = first; index < count; index++) {
        place.w = SDL_max(place.w, SDL_min(width_of(&(lines[index])), WIDEST));
    }
    place.w += 2 * PADDING;
    place.h = (count - first) * flip_text_line_height(FLIP_TEXT_LABEL) + 8;

    if (which == 1 || which == 2) {
        place.x = FLIP_SCREEN_WIDTH - LEFT - place.w;
    }
    place.y = which == 0 ? bottom_of_screen - place.h : TOP;
    if (which == 2 || (which == 0 && place.x + place.w > FLIP_SCREEN_WIDTH - flip_strip_tags_width())) {
        place.y = bottom_of_screen - flip_strip_tags_height() - place.h;
    }
    return place;
}

static bool is_behind(int64_t obj, const SDL_Rect* place)
{
    TigRect rect;
    SDL_FPoint from;
    SDL_FPoint to;
    SDL_Rect person;

    if (obj == OBJ_HANDLE_NULL || !obj_handle_is_valid(obj)) {
        return false;
    }

    object_get_rect(obj, 0, &rect);
    from = flip_view_to_screen((float)rect.x, (float)rect.y);
    to = flip_view_to_screen((float)(rect.x + rect.width), (float)(rect.y + rect.height));
    person = (SDL_Rect) { (int)from.x, (int)from.y, (int)(to.x - from.x), (int)(to.y - from.y) };
    return SDL_HasRectIntersection(&person, place);
}

static bool covers_someone(int which, int first)
{
    const FlipTarget* target = flip_target();
    SDL_Rect place = place_in(which, first);

    return is_behind(flip_hero(), &place)
        || is_behind(flip_fight_actor(), &place)
        || (target != NULL && target->enemy && is_behind(target->obj, &place));
}

// Lower left, upper right, lower right, upper left.
#define CORNERS 4

static void look_who_is_behind(float seconds)
{
    int before = corner;
    bool was_thin = is_thin;
    int turn;

    until_look -= seconds;
    if (!is_shown()) {
        corner = 0;
        is_thin = false;
        return;
    }
    if (until_look > 0.0f || bottom_of_screen == 0) {
        return;
    }
    until_look = LOOK_SECONDS;

    // It stays where it is as long as that's free.
    is_thin = true;
    for (turn = 0; turn < CORNERS && is_thin; turn++) {
        int which = (before + turn) % CORNERS;

        if (!covers_someone(which, first_shown)) {
            corner = which;
            is_thin = false;
        }
    }

    if (corner != before || is_thin != was_thin) {
        flip_redraw();
    }
}

int flip_fightlog_draw(int bottom)
{
    int line_height = flip_text_line_height(FLIP_TEXT_LABEL);
    int first = is_thin ? count - 1 : first_shown;
    float shown = strength();
    SDL_Rect backdrop;
    int index;

    bottom_of_screen = bottom;
    if (!is_shown() || shown <= 0.0f) {
        return bottom;
    }

    backdrop = place_in(corner, first);
    flip_backdrop_faded(&backdrop, shown);
    for (index = first; index < count; index++) {
        draw_line(&(lines[index]), backdrop.x + PADDING, backdrop.y + 4 + (index - first) * line_height, shown);
    }

    return corner == 0 ? backdrop.y : bottom;
}

void flip_fightlog_text(char* text, size_t size)
{
    int index;

    text[0] = '\0';
    for (index = 0; index < count; index++) {
        const Line* line = &(lines[index]);
        char one[256];

        snprintf(one, sizeof(one), "%s%s%s%s: ",
            index > 0 ? "|" : "",
            line->who,
            line->who[0] != '\0' ? " > " : "",
            line->whom);
        SDL_strlcat(text, one, size);
        SDL_strlcat(text, line->deed, size);
    }
}

void flip_fightlog_place(char* text, size_t size)
{
    snprintf(text, size, "corner=%d lines=%d", corner, !is_shown() ? 0 : is_thin ? 1 : count - first_shown);
}
