#include "flip/autosave.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "flip/flip.h"
#include "flip/grounds.h"
#include "flip/hero.h"
#include "flip/lastsave.h"
#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/pad.h"
#include "flip/page.h"
#include "flip/place.h"
#include "flip/since.h"
#include "game/critter.h"
#include "game/gamelib.h"
#include "game/map.h"
#include "game/object.h"
#include "game/stat.h"
#include "tig/tig.h"
#include "ui/dialog_ui.h"

#define MINUTES(number) ((number) * 60 * 1000)

// It takes the Flip about half a second. So it's best when the player has just
// stopped to read or look anyway: after a talk, or in a new place.
#define AFTER_PAUSE_MS MINUTES(3)

// Without such a pause, when nobody has touched a button for a moment.
#define AT_LATEST_MS MINUTES(10)
#define REST_SECONDS 2.0f

// How long after a talk still counts as after it: the hero may have to step back.
#define PAUSE_SECONDS 3.0f

// After one that failed, for instance on a full card.
#define TRY_AGAIN_MS MINUTES(2)

#define SLOT_LENGTH 8

static bool is_disabled;

static Uint64 not_before;
static float rested;
static float pause_left;
static bool was_talking;
static int last_map;

// A new hero is saved before their first talk, with Virgil. He says what this is all
// about, so there's another one right after it, as soon as one works.
static FlipFirstTalk first_talk;

void flip_autosave_disable(void)
{
    is_disabled = true;
}

void flip_autosave_reset(void)
{
    not_before = 0;
    rested = 0.0f;
    pause_left = 0.0f;
    was_talking = false;
    last_map = -1;
    first_talk = NO_TALK;
}

void flip_autosave_pretend(int minutes)
{
    Uint64 ago = (Uint64)minutes * 60000;

    not_before = not_before > ago ? not_before - ago : 0;
}

FlipFirstTalk flip_autosave_first_talk(void)
{
    return first_talk;
}

void flip_autosave_set_first_talk(FlipFirstTalk talk)
{
    first_talk = talk;
}

// ----- Which save -----

// "Auto-Save Bo". What a file can't be called becomes a line.
static void write_label(int64_t pc, char* label, size_t size)
{
    char name[40];
    char* letter;

    flip_hero_name(pc, name, sizeof(name));
    for (letter = name; *letter != '\0'; letter++) {
        if (!isalnum((unsigned char)*letter) && *letter != ' ' && *letter != '-') {
            *letter = '_';
        }
    }
    snprintf(label, size, "Auto-Save %s", name);
}

// "SlotK3X9", made of the number the engine gave this hero for good. So a hero always
// goes back to their own, also if two have the same name, and nothing else gets a slot
// with letters. The first one is no A, which the engine puts first in its list, and no Q,
// which the quick saves have.
static void write_slot(int64_t pc, char* slot, size_t size)
{
    static const char first[] = "BCDEFGHIJKLMNOPRSTUVWXYZ";
    static const char others[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    ObjectID id = obj_get_id(pc);
    Uint32 number = SDL_murmur3_32(&(id.d.g), sizeof(id.d.g), 0);
    char code[5] = { 0 };
    int index;

    code[0] = first[number % (sizeof(first) - 1)];
    number /= sizeof(first) - 1;
    for (index = 1; index < 4; index++) {
        code[index] = others[number % (sizeof(others) - 1)];
        number /= sizeof(others) - 1;
    }
    snprintf(slot, size, "Slot%s", code);
}

static void save(int64_t pc)
{
    // Once is enough, until one has worked again.
    static bool told_failure;
    char slot[SLOT_LENGTH + 1];
    char label[60];

    not_before = SDL_GetTicks() + TRY_AGAIN_MS;
    pause_left = 0.0f;
    rested = 0.0f;

    write_slot(pc, slot, sizeof(slot));
    write_label(pc, label, sizeof(label));
    if (gamelib_save(slot, label)) {
        not_before = 0;
        told_failure = false;
        if (first_talk == TALK_OVER) {
            first_talk = NO_TALK;
        }
        flip_notice_add(flip_color_muted, "Saved by itself.");
    } else if (!told_failure) {
        told_failure = true;
        flip_save_failed();
    }
}

// ----- When -----

static void watch_pauses(float seconds)
{
    bool talking = dialog_ui_is_local_pc_in_dialog();
    int map = map_current_map();

    pause_left = SDL_max(pause_left - seconds, 0.0f);
    if ((was_talking && !talking) || (last_map != -1 && map != last_map)) {
        pause_left = PAUSE_SECONDS;
    }

    // Not when the map changes: a new game begins with that, too.
    if (was_talking && !talking && first_talk == TALK_TO_COME) {
        first_talk = TALK_OVER;
    }
    was_talking = talking;
    last_map = map;
}

static bool is_touched(void)
{
    int index;

    for (index = 0; index < FLIP_BUTTON_COUNT; index++) {
        if (flip_pad.held[index]) {
            return true;
        }
    }

    return fabsf(flip_pad.left.x) + fabsf(flip_pad.left.y) + fabsf(flip_pad.right.x) + fabsf(flip_pad.right.y) > 0.0f;
}

static bool is_due(void)
{
    Uint64 ago = flip_since_ms();

    if (flip_since_is_new() || first_talk == TALK_OVER) {
        return true;
    }
    if (pause_left > 0.0f && ago >= AFTER_PAUSE_MS) {
        return true;
    }

    return ago >= AT_LATEST_MS && rested >= REST_SECONDS;
}

// It would only bring back somebody who's as good as dead.
static bool is_well(int64_t pc)
{
    return critter_is_active(pc)
        && 3 * object_hp_current(pc) >= object_hp_max(pc)
        && stat_level_get(pc, STAT_POISON_LEVEL) <= 0;
}

void flip_autosave_tick(int64_t pc)
{
    static Uint64 last;
    Uint64 now = SDL_GetTicks();
    float seconds = SDL_min((now - last) / 1000.0f, 0.1f);

    last = now;
    if (flip_since_is_new() && first_talk == NO_TALK) {
        first_talk = TALK_TO_COME;
    }
    watch_pauses(seconds);
    rested = is_touched() ? 0.0f : rested + seconds;

    if (is_disabled || now < not_before || !is_due()) {
        return;
    }

    // Nothing is open, not even a panel of ours.
    if (flip_layer_top() != &flip_world_layer || !flip_place_is_quiet(pc) || !is_well(pc)) {
        return;
    }

    save(pc);
}
