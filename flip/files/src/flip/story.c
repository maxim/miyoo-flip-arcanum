#include "flip/story.h"

#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL.h>
#include <tig/tig.h>

#include "flip/describe.h"
#include "flip/items.h"
#include "flip/page.h"
#include "flip/party.h"
#include "game/dialog.h"
#include "game/gamelib.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/script.h"

// The game's own data gives every thing with a part in the story a number of its
// own, in OBJ_F_NAME. Dialogs ask for it with "in 2804", and scripts have
// conditions and actions for it.
#define NUMBER_MAX 10000

#define VERSION 2

static bool needed[NUMBER_MAX];

// Which module that's for, as each has a story of its own.
static char known_module[256];

// ----- Finding them -----

static void add(int number)
{
    if (number > 0 && number < NUMBER_MAX) {
        needed[number] = true;
    }
}

// What a dialog gives to the hero comes with a number below zero. That alone is
// no reason to keep it: most rewards are never asked for.
static void see_dialog(int number, bool action)
{
    (void)action;
    add(number);
}

static void see_script(int number, ScriptItemUse use)
{
    (void)use;
    add(number);
}

static void read_dialogs(void)
{
    TigFileList files;
    char path[TIG_MAX_PATH];
    unsigned int index;

    tig_file_list_create(&files, "dlg\\*.dlg");
    for (index = 0; index < files.count; index++) {
        snprintf(path, sizeof(path), "dlg\\%s", files.entries[index].path);
        dialog_visit_items(path, see_dialog);
    }
    tig_file_list_destroy(&files);
}

static void read_scripts(void)
{
    TigFileList files;
    char path[TIG_MAX_PATH];
    unsigned int index;

    tig_file_list_create(&files, "scr\\*.scr");
    for (index = 0; index < files.count; index++) {
        snprintf(path, sizeof(path), "scr\\%s", files.entries[index].path);
        script_visit_items(path, see_script);
    }
    tig_file_list_destroy(&files);
}

// ----- Keeping them -----

typedef struct Total {
    int count;
    int bytes;
} Total;

static Total total_of(const char* pattern)
{
    TigFileList files;
    Total total = { 0 };
    unsigned int index;

    tig_file_list_create(&files, pattern);
    total.count = (int)files.count;
    for (index = 0; index < files.count; index++) {
        total.bytes += (int)files.entries[index].size;
    }
    tig_file_list_destroy(&files);

    return total;
}

// The first line. Other numbers mean that the game has changed.
static void write_heading(char* line, size_t size)
{
    Total dialogs = total_of("dlg\\*.dlg");
    Total scripts = total_of("scr\\*.scr");

    snprintf(line, size, "version %d, %d dialogs, %d bytes, %d scripts, %d bytes\n",
        VERSION, dialogs.count, dialogs.bytes, scripts.count, scripts.bytes);
}

// Through the engine, which looks into its archives. Free it with SDL_free.
static char* read_packed(const char* path)
{
    TigFile* file = tig_file_exists(path, NULL) ? tig_file_fopen(path, "rb") : NULL;
    char* text;
    int size;

    if (file == NULL) {
        return NULL;
    }

    size = tig_file_filelength(file);
    text = SDL_calloc(1, (size_t)size + 1);
    if (text != NULL && tig_file_fread(text, 1, (size_t)size, file) != (size_t)size) {
        SDL_free(text);
        text = NULL;
    }
    tig_file_fclose(file);

    return text;
}

// Takes the text. Returns false if it's for other files than ours, or isn't there.
static bool take_list(char* text, const char* heading)
{
    bool fits = text != NULL && SDL_strncmp(text, heading, SDL_strlen(heading)) == 0;
    const char* line = fits ? text + SDL_strlen(heading) : NULL;

    while (line != NULL && *line != '\0') {
        add(atoi(line));
        line = SDL_strchr(line, '\n');
        line = line != NULL ? line + 1 : NULL;
    }
    SDL_free(text);

    return fits;
}

// There are two: the one we've made ourselves, and the one that comes with the
// package, so that the Flip needn't make it from a slow card.
static bool read_list(const char* module, const char* path, const char* heading)
{
    char packed[TIG_MAX_PATH];

    if (take_list(SDL_LoadFile(path, NULL), heading)) {
        return true;
    }

    snprintf(packed, sizeof(packed), "flip\\%s-story.txt", module);
    if (take_list(read_packed(packed), heading)) {
        tig_debug_printf("Flip: what the story needs, from the package\n");
        return true;
    }

    return false;
}

// Without it, it's worked out again the next time.
static void write_list(const char* path, const char* heading)
{
    FILE* file = fopen(path, "w");
    int number;

    if (file == NULL) {
        return;
    }

    fputs(heading, file);
    for (number = 1; number < NUMBER_MAX; number++) {
        if (needed[number]) {
            fprintf(file, "%d\n", number);
        }
    }
    fclose(file);
}

void flip_story_load(void)
{
    const char* module = gamelib_current_module_name_get();
    char path[TIG_MAX_PATH];
    char heading[120];
    Uint64 start;

    if (module == NULL || SDL_strcmp(module, known_module) == 0) {
        return;
    }

    SDL_strlcpy(known_module, module, sizeof(known_module));
    SDL_memset(needed, 0, sizeof(needed));
    snprintf(path, sizeof(path), "modules/%s/flip-story.txt", module);
    write_heading(heading, sizeof(heading));

    if (!read_list(module, path, heading)) {
        start = SDL_GetTicks();
        read_dialogs();
        read_scripts();
        write_list(path, heading);
        tig_debug_printf("Flip: what the story needs, worked out in %d ms\n", (int)(SDL_GetTicks() - start));
    }
}

// ----- One thing -----

static int number_of(int64_t item_obj)
{
    return obj_field_int32_get(item_obj, OBJ_F_NAME);
}

static int count_carried(int64_t owner_obj, int number)
{
    int64_t* items;
    int count = item_list_get(owner_obj, &items);
    int same = 0;
    int index;

    for (index = 0; index < count; index++) {
        same += number_of(items[index]) == number;
    }
    item_list_free(items);

    return same;
}

// Whether the party has none left when this many are gone.
static bool needs(int64_t item_obj, int gone)
{
    int64_t party[FLIP_PARTY_MAX];
    int number = number_of(item_obj);
    int have = 0;
    int count;
    int index;

    if (number <= 0 || number >= NUMBER_MAX || !needed[number]) {
        return false;
    }

    // The dialogs look at what the followers have, too.
    count = flip_party(party);
    for (index = 0; index < count; index++) {
        have += count_carried(party[index], number);
    }

    return have <= gone;
}

bool flip_story_needs(int64_t item_obj)
{
    return needs(item_obj, 1);
}

bool flip_story_is_eaten(int64_t item_obj)
{
    switch (obj_field_int32_get(item_obj, OBJ_F_TYPE)) {
    case OBJ_TYPE_FOOD:
    case OBJ_TYPE_SCROLL:
        return true;
    case OBJ_TYPE_GENERIC:
        return obj_field_int32_get(item_obj, OBJ_F_GENERIC_USAGE_COUNT_REMAINING) == 1;
    default:
        return false;
    }
}

static bool asks(int64_t item_obj, int gone, const char* doing, void (*go_on)(void))
{
    char name[FLIP_ITEM_NAME_LENGTH];
    char label[FLIP_CHOICE_LENGTH];

    if (!needs(item_obj, gone)) {
        return false;
    }

    flip_describe_name(item_obj, name, sizeof(name));
    snprintf(label, sizeof(label), "%s anyway", doing);
    flip_ask(name, "Somebody will ask for this, and it's the only one you have. You may need it to go on.", "Keep it", label, go_on);
    return true;
}

bool flip_story_asks(int64_t item_obj, const char* doing, void (*go_on)(void))
{
    return asks(item_obj, 1, doing, go_on);
}

bool flip_story_asks_after(int64_t item_obj, int64_t gone_obj, const char* doing, void (*go_on)(void))
{
    bool is_same = gone_obj != OBJ_HANDLE_NULL && number_of(gone_obj) == number_of(item_obj);

    return asks(item_obj, is_same ? 2 : 1, doing, go_on);
}
