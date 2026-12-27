#include "flip/parts.h"

#include <stdio.h>

#include "flip/fight.h"
#include "flip/layer.h"
#include "flip/paint.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/view.h"
#include "game/combat.h"

#define WIDTH 152
#define PADDING 6

// Next to the target, and not on it.
#define BESIDE 46

static const int parts[] = { HIT_LOC_HEAD, HIT_LOC_TORSO, HIT_LOC_ARM, HIT_LOC_LEG };

static float seconds_left;

void flip_parts_show(float seconds)
{
    seconds_left = SDL_max(seconds_left, seconds);
    flip_redraw();
}

void flip_parts_hide(void)
{
    if (seconds_left > 0.0f) {
        seconds_left = 0.0f;
        flip_redraw();
    }
}

void flip_parts_tick(float seconds)
{
    if (seconds_left > 0.0f) {
        seconds_left -= seconds;
        if (seconds_left <= 0.0f) {
            flip_redraw();
        }
    }
}

static SDL_Rect place_beside(int64_t obj, int height)
{
    SDL_FPoint feet = flip_feet_of(obj);
    SDL_FPoint point = flip_view_to_screen(feet.x, feet.y);
    // Zoomed in, people are wider.
    int beside = (int)(BESIDE * SDL_max(flip_view_scale(), 1.0f));
    SDL_Rect panel = { (int)point.x + beside, (int)point.y - height, WIDTH, height };
    bool on_the_left = feet.x < flip_feet_of(flip_hero()).x;

    // On the far side, where it doesn't cover the hero.
    if (on_the_left && (int)point.x - beside - WIDTH >= 8) {
        panel.x = (int)point.x - beside - WIDTH;
    }

    panel.x = SDL_clamp(panel.x, 8, FLIP_SCREEN_WIDTH - 8 - WIDTH);
    panel.y = SDL_clamp(panel.y, 8, 410 - height);
    return panel;
}

static void draw_row(const SDL_Rect* row, int64_t obj, int part)
{
    const char* trouble;
    char chance[16];
    int y = row->y + (row->h - flip_text_line_height(FLIP_TEXT_LABEL)) / 2;
    bool chosen = part == flip_fight_part();
    SDL_Color color = chosen ? flip_color_gold : flip_color_text;

    if (chosen) {
        flip_focus(row);
    }

    snprintf(chance, sizeof(chance), "%d%%", flip_fight_chance(obj, part, &trouble));
    flip_text(row->x + 8, y, FLIP_TEXT_LABEL, color, flip_fight_part_name(part));
    flip_text(row->x + row->w - 8 - flip_text_width(FLIP_TEXT_LABEL, chance), y, FLIP_TEXT_LABEL, color, chance);
}

void flip_parts_draw(void)
{
    const FlipTarget* target = flip_target();
    int row_height = flip_text_line_height(FLIP_TEXT_LABEL) + 6;
    SDL_Rect panel;
    SDL_Rect row;
    int index;

    if (seconds_left <= 0.0f || target == NULL || target->verb != FLIP_VERB_ATTACK
        || !flip_fight_has_parts()) {
        return;
    }

    panel = place_beside(target->obj, SDL_arraysize(parts) * row_height + 2 * PADDING);
    flip_backdrop(&panel);

    row = (SDL_Rect) { panel.x + PADDING, panel.y + PADDING, WIDTH - 2 * PADDING, row_height };
    for (index = 0; index < (int)SDL_arraysize(parts); index++) {
        draw_row(&row, target->obj, parts[index]);
        row.y += row_height;
    }
}
