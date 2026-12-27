#include "flip/battery.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flip/layer.h"
#include "flip/paint.h"

#define LOW_PERCENT 15
#define VERY_LOW_PERCENT 5
#define CHECK_SECONDS 5.0f

static int low = -1;
static float until_check;

static bool read_word(const char* folder, const char* supply, const char* file, char* word, size_t size)
{
    char path[512];
    FILE* stream;
    bool found;

    word[0] = '\0';
    snprintf(path, sizeof(path), "%s/%s/%s", folder, supply, file);
    stream = fopen(path, "r");
    if (stream == NULL) {
        return false;
    }

    found = fgets(word, (int)size, stream) != NULL;
    fclose(stream);
    word[strcspn(word, "\n")] = '\0';
    return found;
}

// How much is left in this one, or -1 if it's no battery or it's charging.
static int percent_of(const char* folder, const char* supply)
{
    char word[32];

    if (!read_word(folder, supply, "type", word, sizeof(word)) || strcmp(word, "Battery") != 0) {
        return -1;
    }

    read_word(folder, supply, "status", word, sizeof(word));
    if (strcmp(word, "Charging") == 0 || strcmp(word, "Full") == 0) {
        return -1;
    }

    return read_word(folder, supply, "capacity", word, sizeof(word)) ? atoi(word) : -1;
}

static int check(void)
{
    // Play-tests have a battery of their own.
    const char* folder = SDL_getenv("ARC_FLIP_POWER_SUPPLY");
    const struct dirent* entry;
    int least = -1;
    DIR* supplies;

    if (folder == NULL) {
        folder = "/sys/class/power_supply";
    }

    supplies = opendir(folder);
    if (supplies == NULL) {
        return -1;
    }

    while ((entry = readdir(supplies)) != NULL) {
        int percent = percent_of(folder, entry->d_name);

        if (percent >= 0 && percent <= LOW_PERCENT && (least < 0 || percent < least)) {
            least = percent;
        }
    }
    closedir(supplies);

    return least;
}

int flip_battery_low(void)
{
    return low;
}

void flip_battery_tick(float seconds)
{
    int before = low;

    until_check -= seconds;
    if (until_check > 0.0f) {
        return;
    }

    until_check = CHECK_SECONDS;
    low = check();
    if (low != before) {
        flip_redraw();
    }
}

void flip_battery_draw(void)
{
    SDL_Rect backdrop = { 8, 8, 86, 28 };
    SDL_Rect body = { 17, 15, 26, 14 };
    SDL_Rect inside = { 19, 17, 22, 10 };
    SDL_Rect tip = { 43, 19, 3, 6 };
    SDL_Rect charge = { 20, 18, 4, 8 };
    SDL_Color color;
    char text[16];

    if (low < 0) {
        return;
    }

    color = low <= VERY_LOW_PERCENT ? flip_color_poor : flip_color_fair;
    flip_backdrop(&backdrop);
    flip_fill(&body, color);
    flip_fill(&inside, flip_color_ink);
    flip_fill(&tip, color);
    flip_fill(&charge, color);

    snprintf(text, sizeof(text), "%d%%", low);
    flip_text(52, 8 + (28 - flip_text_line_height(FLIP_TEXT_LABEL)) / 2, FLIP_TEXT_LABEL, color, text);
}
