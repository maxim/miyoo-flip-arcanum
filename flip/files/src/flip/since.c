#include "flip/since.h"

#include "flip/flip.h"
#include "flip/place.h"
#include "tig/tig.h"

// Counted in time played, not in the game's hours, and without the time the
// Flip was asleep.

typedef enum Start {
    START_NEW,
    START_SAVED,
    START_LOADED,

    // Back in the game after the Flip was switched off, without knowing more.
    START_CAME_BACK,
} Start;

static Start start;
static Uint64 start_ms;

// The save that this counts from: "Slot0012".
#define SLOT_LENGTH 8
static char slot[SLOT_LENGTH + 1];

static void begin(Start how, const char* name)
{
    start = how;
    start_ms = SDL_GetTicks();
    SDL_strlcpy(slot, name, sizeof(slot));
}

void flip_since_saved(const char* name)
{
    // What's kept when the Flip is switched off can't be loaded from the menu.
    if (!flip_place_is_name(name)) {
        begin(START_SAVED, name);
    }
}

void flip_since_loaded(const char* name)
{
    begin(flip_place_is_name(name) ? START_CAME_BACK : START_LOADED, name);
    if (!flip_place_is_name(name)) {
        flip_place_loaded_by_player();
    }
}

void flip_since_reset(void)
{
    begin(START_NEW, "");
}

FlipSince flip_since_get(void)
{
    FlipSince since = { .start = start, .ms = flip_since_ms() };

    SDL_strlcpy(since.slot, slot, sizeof(since.slot));
    return since;
}

void flip_since_set(const FlipSince* since)
{
    if (since->start < START_NEW || since->start > START_CAME_BACK) {
        return;
    }

    begin((Start)since->start, "");
    memcpy(slot, since->slot, SLOT_LENGTH);
    start_ms -= since->ms;
}

bool flip_since_is_new(void)
{
    return start == START_NEW;
}

Uint64 flip_since_ms(void)
{
    return SDL_GetTicks() - start_ms;
}

void flip_since_pretend(int minutes)
{
    // Before the start of the program, if need be: only the difference counts.
    start_ms = SDL_GetTicks() - (Uint64)minutes * 60000;
}

// The player may have deleted it. Then nobody knows how much came after the one before.
static bool is_save_gone(void)
{
    char pattern[TIG_MAX_PATH];
    TigFileList list;
    bool gone;

    if (start != START_SAVED && start != START_LOADED) {
        return false;
    }

    SDL_snprintf(pattern, sizeof(pattern), "save\\%s*.gsi", slot);
    tig_file_list_create(&list, pattern);
    gone = list.count == 0;
    tig_file_list_destroy(&list);

    return gone;
}

static void write_time(char* text, size_t size)
{
    int minutes = (int)(flip_since_ms() / 60000);

    if (minutes == 0) {
        SDL_strlcpy(text, "less than a minute", size);
    } else if (minutes < 60) {
        SDL_snprintf(text, size, minutes == 1 ? "%d minute" : "%d minutes", minutes);
    } else {
        SDL_snprintf(text, size, "%d:%02d hours", minutes / 60, minutes % 60);
    }
}

void flip_since_text(char* text, size_t size)
{
    static const char* const sentences[] = {
        [START_NEW] = "This game hasn't been saved yet. You've played it for %s.",
        [START_SAVED] = "The last save was %s ago.",
        [START_LOADED] = "Nothing has been saved since you loaded this game, %s ago.",
        [START_CAME_BACK] = "Nothing has been saved since you came back, %s ago.",
    };
    char time[40];

    if (is_save_gone()) {
        SDL_strlcpy(text, "This game's last save has been deleted.", size);
        return;
    }

    write_time(time, sizeof(time));
    SDL_snprintf(text, size, sentences[start], time);
}

void flip_since_loss(char* text, size_t size)
{
    char time[40];

    if (start == START_NEW) {
        SDL_strlcpy(text, "This game hasn't been saved yet: all of it would be lost.", size);
        return;
    }

    if (start == START_CAME_BACK || is_save_gone()) {
        SDL_strlcpy(text, "You'd lose everything since then.", size);
        return;
    }

    write_time(time, sizeof(time));
    SDL_snprintf(text, size, "You'd lose %s of play.", time);
}
