#include "flip/log.h"

#include <string.h>

#include "flip/panels.h"
#include "flip/reader.h"
#include "game/obj.h"
#include "game/obj_pool.h"

#define MAX_ENTRIES 100

typedef struct Entry {
    // Who, or nobody. They may be gone by now.
    int64_t speaker_obj;
    char who[64];
    char* text;
} Entry;

// A ring: once it's full, the newest entry replaces the oldest.
typedef struct Log {
    Entry entries[MAX_ENTRIES];
    int first;
    int count;
} Log;

static Log speeches;
static Log messages;

static Entry* entry_at(Log* log, int index)
{
    return &(log->entries[(log->first + index) % MAX_ENTRIES]);
}

static bool is_last(Log* log, const char* who, const char* text)
{
    const Entry* last;

    if (log->count == 0) {
        return false;
    }

    last = entry_at(log, log->count - 1);
    return strcmp(last->who, who) == 0 && strcmp(last->text, text) == 0;
}

static void add(Log* log, int64_t speaker_obj, const char* who, const char* text)
{
    char* copy;
    Entry* entry;

    // People in the street say the same thing over and over.
    if (text[0] == '\0' || is_last(log, who, text)) {
        return;
    }

    copy = SDL_strdup(text);
    if (copy == NULL) {
        return;
    }

    if (log->count == MAX_ENTRIES) {
        SDL_free(entry_at(log, 0)->text);
        log->first = (log->first + 1) % MAX_ENTRIES;
        log->count--;
    }

    entry = entry_at(log, log->count++);
    entry->speaker_obj = speaker_obj;
    SDL_strlcpy(entry->who, who, sizeof(entry->who));
    entry->text = copy;
}

static void clear(Log* log)
{
    while (log->count > 0) {
        SDL_free(entry_at(log, --log->count)->text);
    }
    log->first = 0;
}

static void name_speaker(const Entry* entry, char* name, size_t size)
{
    if (entry->speaker_obj != OBJ_HANDLE_NULL && obj_handle_is_valid(entry->speaker_obj)) {
        flip_conversation_name(entry->speaker_obj, name, size);
    } else {
        SDL_strlcpy(name, entry->who, size);
    }
}

static void open(Log* log, const char* title, const char* nothing)
{
    int index;

    flip_reader_clear(&flip_reader_page, title);

    for (index = 0; index < log->count; index++) {
        const Entry* entry = entry_at(log, index);
        char name[64];

        name_speaker(entry, name, sizeof(name));
        if (name[0] != '\0') {
            flip_reader_add(&flip_reader_page, FLIP_READER_LABEL, name);
        }
        flip_reader_add(&flip_reader_page, FLIP_READER_PLAIN, entry->text);
    }

    if (log->count == 0) {
        flip_reader_add(&flip_reader_page, FLIP_READER_MUTED, nothing);
    }

    flip_reader_to_end(&flip_reader_page);
    flip_reader_open_page();
}

void flip_log_speech(int64_t speaker_obj, const char* who, const char* text)
{
    add(&speeches, speaker_obj, who, text);
}

// What's only true for a moment would bury what one wants to look up.
static bool is_passing(const char* text)
{
    static const char* const beginnings[] = {
        "Saving",
        "Loading",
        "Game Saved",
        "Game Loaded",
        "There is nothing to loot",
    };
    int index;

    for (index = 0; index < (int)SDL_arraysize(beginnings); index++) {
        if (SDL_strncasecmp(text, beginnings[index], strlen(beginnings[index])) == 0) {
            return true;
        }
    }

    return false;
}

void flip_log_message(const char* text)
{
    if (!is_passing(text)) {
        add(&messages, OBJ_HANDLE_NULL, "", text);
    }
}

void flip_log_clear(void)
{
    clear(&speeches);
    clear(&messages);
}

bool flip_log_has_earlier(void)
{
    return speeches.count > 1;
}

void flip_log_open_speech(void)
{
    open(&speeches, "What was said", "Nobody has said anything yet.");
}

void flip_log_open_messages(void)
{
    open(&messages, "Messages", "No messages yet.");
}
