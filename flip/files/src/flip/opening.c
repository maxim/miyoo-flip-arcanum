#include "flip/opening.h"

#include <stdio.h>
#include <string.h>

#include "flip/fight.h"
#include "flip/party.h"
#include "flip/target.h"
#include "flip/things.h"
#include "game/critter.h"
#include "game/obj.h"
#include "game/obj_pool.h"

// How long buttons from before the fight don't count.
#define SURPRISE_SECONDS 1.0f

// How long it takes at most from what the player does to the fight it starts, such
// as from casting a spell to the wolf that minds.
#define OURS_SECONDS 3.0f

#define MAX_KINDS 3

static bool was_in_combat;
static float ours_for;

// For the first second. Longer in real time, until the player does something.
static float surprise_for;
static bool is_held;
static bool begins;

// The player has done something since it began.
static bool has_acted;

// What A was for until then.
static FlipVerb verb_before;
static int64_t obj_before;
static bool was_picked_before;

static char attackers[128];

// ----- Who attacks -----

// "Wolf" to "Wolves". The game only has the names of one.
static void add_plural(char* name, size_t size)
{
    size_t length = strlen(name);
    char last = length > 0 ? name[length - 1] : '\0';

    if (length > 3 && strcmp(name + length - 3, "man") == 0) {
        name[length - 2] = 'e';
    } else if (last == 'f') {
        name[length - 1] = '\0';
        SDL_strlcat(name, "ves", size);
    } else if (last == 'y' && length > 1 && strchr("aeiou", name[length - 2]) == NULL) {
        name[length - 1] = '\0';
        SDL_strlcat(name, "ies", size);
    } else if (last == 's' || last == 'x' || last == 'h') {
        SDL_strlcat(name, "es", size);
    } else {
        SDL_strlcat(name, "s", size);
    }
}

static const char* number_word(int number)
{
    static const char* const words[] = { "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine" };

    return number <= 9 ? words[number - 2] : "Many";
}

// Seen from the hero, on the screen.
static const char* way_to(int64_t obj)
{
    SDL_FPoint hero = flip_feet_of(flip_hero());
    SDL_FPoint there = flip_feet_of(obj);
    float dx = there.x - hero.x;
    float dy = there.y - hero.y;

    if (SDL_fabsf(dx) > SDL_fabsf(dy)) {
        return dx < 0.0f ? "to the left" : "to the right";
    }

    return dy < 0.0f ? "further up" : "further down";
}

bool flip_opening_tell_afar(char* text, size_t size)
{
    int64_t followers[FLIP_MAX_FOLLOWERS];
    int count = flip_followers(followers);
    int index;

    for (index = 0; index < count; index++) {
        int64_t friend = followers[index];
        int64_t opponent = obj_field_handle_get(friend, OBJ_F_NPC_COMBAT_FOCUS);
        char name[40];
        char other[40];

        if ((obj_field_int32_get(friend, OBJ_F_NPC_FLAGS) & ONF_FIGHTING) == 0
            || opponent == OBJ_HANDLE_NULL || !obj_handle_is_valid(opponent) || critter_is_dead(opponent)) {
            continue;
        }

        flip_thing_name(friend, name, sizeof(name));
        flip_thing_name(opponent, other, sizeof(other));
        snprintf(text, size, "%s fights %s, %s", name, other, way_to(opponent));
        return true;
    }

    return false;
}

// "Two Wolves attack", or "Wolf and Kite Scout attack".
static void find_attackers(void)
{
    static FlipThing things[FLIP_MAX_THINGS];
    char names[MAX_KINDS][40];
    int count = flip_things_around(things, FLIP_MAX_THINGS);
    int people = 0;
    int kinds = 0;
    int index;

    for (index = 0; index < count; index++) {
        char name[40];
        int kind;

        if (!flip_is_enemy(things[index].obj)) {
            continue;
        }

        people++;
        flip_thing_name(things[index].obj, name, sizeof(name));
        for (kind = 0; kind < kinds && strcmp(names[kind], name) != 0; kind++) {
        }
        if (kind == kinds && kinds < MAX_KINDS) {
            SDL_strlcpy(names[kinds++], name, sizeof(names[0]));
        }
    }

    if (people == 0) {
        if (!flip_opening_tell_afar(attackers, sizeof(attackers))) {
            SDL_strlcpy(attackers, "A fight begins", sizeof(attackers));
        }
    } else if (people == 1) {
        snprintf(attackers, sizeof(attackers), "%s attacks", names[0]);
    } else if (kinds == 1) {
        add_plural(names[0], sizeof(names[0]));
        snprintf(attackers, sizeof(attackers), "%s %s attack", number_word(people), names[0]);
    } else if (people == 2) {
        snprintf(attackers, sizeof(attackers), "%s and %s attack", names[0], names[1]);
    } else {
        snprintf(attackers, sizeof(attackers), "%s and %d others attack", names[0], people - 1);
    }
}

// ----- The moment itself -----

static void begin(void)
{
    const FlipTarget* target = flip_target();

    verb_before = target != NULL ? target->verb : FLIP_VERB_NONE;
    obj_before = target != NULL ? target->obj : OBJ_HANDLE_NULL;
    was_picked_before = flip_target_was_picked();

    find_attackers();
    surprise_for = SURPRISE_SECONDS;
    is_held = !flip_fight_is_on();
    has_acted = false;
    flip_target_fight_begins();
}

void flip_opening_tick(float seconds)
{
    bool in_combat = flip_in_combat();

    ours_for = SDL_max(ours_for - seconds, 0.0f);
    surprise_for = SDL_max(surprise_for - seconds, 0.0f);

    begins = in_combat && !was_in_combat && ours_for <= 0.0f;
    if (begins) {
        begin();
    }
    // Whoever is dead has to fall, and then the menu comes up.
    if (!in_combat || flip_fight_is_on() || critter_is_dead(flip_hero())) {
        is_held = false;
    }
    if (!in_combat) {
        surprise_for = 0.0f;
    }
    was_in_combat = in_combat;
}

void flip_opening_is_ours(void)
{
    ours_for = OURS_SECONDS;
}

// ----- What it changes -----

// Whoever chooses a target since the fight began knows what A is for.
static bool has_chosen(void)
{
    const FlipTarget* target = flip_target();

    return target != NULL
        && flip_target_was_picked()
        && !(was_picked_before && target->obj == obj_before);
}

bool flip_opening_refuses(FlipButton button)
{
    const FlipTarget* target = flip_target();

    if (surprise_for <= 0.0f) {
        return false;
    }

    // Someone A was about to attack anyway is still meant.
    if (button == FLIP_A) {
        return !has_chosen()
            && (target == NULL || target->verb != verb_before || target->obj != obj_before);
    }

    return button == FLIP_Y;
}

bool flip_opening_begins(void)
{
    return begins;
}

bool flip_opening_holds(void)
{
    return is_held;
}

void flip_opening_go_on(void)
{
    is_held = false;
    has_acted = true;
}

void flip_opening_is_known(void)
{
    is_held = false;
    surprise_for = 0.0f;
}

// Once the player acts, they should see what A does, unless it does nothing yet.
static bool is_news(void)
{
    return is_held
        || (surprise_for > 0.0f && (!has_acted || flip_opening_refuses(FLIP_A)));
}

bool flip_opening_text(char* text, size_t size)
{
    int64_t actor = flip_fight_actor();
    char name[64];

    if (!is_news()) {
        return false;
    }

    if (is_held || !flip_fight_is_on()) {
        snprintf(text, size, "%s, in real time", attackers);
    } else if (flip_fight_is_our_turn()) {
        snprintf(text, size, "%s: your turn", attackers);
    } else if (actor != OBJ_HANDLE_NULL) {
        flip_thing_name(actor, name, sizeof(name));
        snprintf(text, size, "%s: %s's turn", attackers, name);
    } else {
        SDL_strlcpy(text, attackers, size);
    }

    return true;
}

void flip_opening_reset(void)
{
    was_in_combat = false;
    is_held = false;
    begins = false;
    surprise_for = 0.0f;
    ours_for = 0.0f;
}
