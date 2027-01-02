#include "flip/lastsave.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "flip/flip.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/pointer.h"
#include "flip/probe.h"
#include "flip/since.h"
#include "game/area.h"
#include "game/critter.h"
#include "game/gamelib.h"
#include "game/map.h"
#include "game/player.h"
#include "game/uap.h"
#include "tig/tig.h"

// The engine's names start with "SlotNNNN".
#define SLOT_LENGTH 8

// The engine's own quick save. The original knows no other, so it stays the first.
#define FIRST_SLOT "SlotAuto"
#define FIRST_LABEL "Auto-Save"

// ----- Names -----

static const char* label_of(const char* name)
{
    return strlen(name) > SLOT_LENGTH ? name + SLOT_LENGTH : name;
}

const char* flip_save_title(const char* name)
{
    return SDL_strcasecmp(name, FIRST_SLOT FIRST_LABEL) == 0 ? "Quick Save" : label_of(name);
}

const char* flip_save_place(int map, int64_t location)
{
    int area = 0;

    if (map == map_by_type(MAP_TYPE_START_MAP)) {
        area = area_get_nearest_area_in_range(location, true);
    } else if (!map_get_area(map, &area)) {
        area = 0;
    }

    return area > 0 && !area_is_unnamed(area) ? area_get_name(area) : NULL;
}

// ----- Age -----

// The save after another gets a later time, also if both are made at once.
#define A_BIT_AHEAD 60

// When it was written, or 0.
static time_t written_at(const char* name)
{
    char path[TIG_MAX_PATH];
    TigFileInfo file;

    snprintf(path, sizeof(path), "save\\%s.gsi", name);
    return tig_file_exists(path, &file) ? file.modify_time : 0;
}

static void write_age(char* text, size_t size, long long number, const char* unit)
{
    snprintf(text, size, "%lld %s%s ago", number, unit, number == 1 ? "" : "s");
}

void flip_save_age(const char* name, char* text, size_t size)
{
    time_t written = written_at(name);
    time_t now = time(NULL);
    long long minutes;

    text[0] = '\0';
    if (written == 0 || now < written - A_BIT_AHEAD) {
        return;
    }

    minutes = (long long)SDL_max(now - written, 0) / 60;
    if (minutes == 0) {
        SDL_strlcpy(text, "less than a minute ago", size);
    } else if (minutes < 60) {
        write_age(text, size, minutes, "minute");
    } else if (minutes < 24 * 60) {
        write_age(text, size, minutes / 60, "hour");
    } else {
        write_age(text, size, minutes / (24 * 60), "day");
    }
}

// ----- The newest one -----

// "Bo in Shrouded Hills", or only the place if the title has the name already.
// Empty if it can't be read.
static void read_who(const char* name, char* text, size_t size)
{
    GameSaveInfo info;
    const char* place;

    text[0] = '\0';
    if (!gamelib_saveinfo_load(name, &info)) {
        return;
    }

    place = flip_save_place(info.map, info.pc_location);
    if (place == NULL) {
        SDL_strlcpy(text, info.pc_name, size);
    } else if (strstr(flip_save_title(name), info.pc_name) != NULL) {
        SDL_strlcpy(text, place, size);
    } else {
        snprintf(text, size, "%s in %s", info.pc_name, place);
    }
    gamelib_saveinfo_exit(&info);
}

// The save is only read again if it's another one, or was written again.
static const char* who_and_where(const char* name)
{
    static char known[TIG_MAX_PATH];
    static time_t known_written;
    static char who[80];

    if (strcmp(known, name) != 0 || known_written != written_at(name)) {
        SDL_strlcpy(known, name, sizeof(known));
        known_written = written_at(name);
        read_who(name, who, sizeof(who));
    }

    return who;
}

void flip_last_save_tell(char* text, size_t size)
{
    const char* name = gamelib_last_save_name();
    const char* who;
    char age[40];

    text[0] = '\0';
    if (name[0] == '\0') {
        return;
    }

    // The age comes first, because a long line loses its end.
    who = who_and_where(name);
    flip_save_age(name, age, sizeof(age));
    snprintf(text, size, "%s%s%s%s%s", flip_save_title(name), age[0] != '\0' ? ", " : "", age, who[0] != '\0' ? ": " : "", who);
}

static void load_now(void)
{
    flip_key(uap_fixes_enabled() ? SDL_SCANCODE_F9 : SDL_SCANCODE_F8);
}

// The one that was asked about. No two saves have the same time.
static char asked_name[TIG_MAX_PATH];
static time_t asked_written;

// The key loads the newest one. That may be another by now, if a quick save was
// still waiting when it asked.
static void load_asked(void)
{
    const char* name = gamelib_last_save_name();

    if (strcmp(name, asked_name) == 0 && written_at(name) == asked_written) {
        load_now();
    } else {
        flip_last_save_load();
    }
}

void flip_last_save_load(void)
{
    static char nothing[] = "There are no saves yet.";
    const char* name = gamelib_last_save_name();
    const char* who;
    char title[80];
    char age[40];
    char loss[100];
    char text[260];

    if (name[0] == '\0') {
        flip_message_str(nothing);
        return;
    }
    if (critter_is_dead(player_get_local_pc_obj())) {
        load_now();
        return;
    }

    snprintf(title, sizeof(title), "Load %s?", flip_save_title(name));
    who = who_and_where(name);
    flip_save_age(name, age, sizeof(age));
    flip_since_loss(loss, sizeof(loss));
    snprintf(text, sizeof(text), "%s%s%s%s%s", who, who[0] != '\0' && age[0] != '\0' ? ", " : "", age, who[0] != '\0' || age[0] != '\0' ? ". " : "", loss);

    SDL_strlcpy(asked_name, name, sizeof(asked_name));
    asked_written = written_at(name);
    flip_ask(title, text, "Stay here", "Load it", load_asked);
}

// ----- Quick saves -----

// Each has a slot of its own. No new save gets one with a letter in it, so whatever
// the player calls their saves, none of them is taken for one of these. The letter
// can't be an A: the engine puts those first in its list.
typedef struct QuickSave {
    const char* slot;
    const char* label;
} QuickSave;

#define QUICK_SAVE_COUNT 3

static const QuickSave quick_saves[QUICK_SAVE_COUNT] = {
    { FIRST_SLOT, FIRST_LABEL },
    { "SlotQck2", "Quick Save 2" },
    { "SlotQck3", "Quick Save 3" },
};

// Where it is in the list, or -1.
static int find_slot(const GameSaveList* saves, const char* slot)
{
    unsigned int index;

    for (index = 0; index < saves->count; index++) {
        if (SDL_strncasecmp(saves->names[index], slot, SLOT_LENGTH) == 0) {
            return (int)index;
        }
    }

    return -1;
}

// One that isn't there yet, or else the oldest.
static const QuickSave* next_quick_save(void)
{
    const QuickSave* chosen = &(quick_saves[0]);
    GameSaveList saves;
    int oldest = -1;
    int number;

    gamelib_savelist_create(&saves);
    gamelib_savelist_sort(&saves, GAME_SAVE_LIST_ORDER_DATE, true);

    for (number = 0; number < QUICK_SAVE_COUNT; number++) {
        int index = find_slot(&saves, quick_saves[number].slot);

        if (index == -1) {
            chosen = &(quick_saves[number]);
            break;
        }

        // The list starts with the newest.
        if (index > oldest) {
            oldest = index;
            chosen = &(quick_saves[number]);
        }
    }

    gamelib_savelist_destroy(&saves);

    return chosen;
}

// The engine saves when it gets to this key. Which one is next isn't known before,
// because another press may still be waiting.
void flip_quick_save(void)
{
    flip_key(FLIP_KEY_QUICK_SAVE);
}

bool flip_quick_save_run(SDL_Scancode key)
{
    const QuickSave* save = key == FLIP_KEY_QUICK_SAVE ? next_quick_save() : &(quick_saves[0]);

    flip_probe_quick_save();
    if (gamelib_save(save->slot, save->label)) {
        return true;
    }

    flip_save_failed();
    return false;
}

void flip_save_failed(void)
{
    flip_notice_add_important(flip_color_poor, "Couldn't save. The card may be full.");
}
