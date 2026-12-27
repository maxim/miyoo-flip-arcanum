#include "flip/names.h"

#include "flip/layer.h"
#include "flip/paint.h"
#include "flip/target.h"
#include "flip/things.h"
#include "flip/view.h"
#include "game/obj.h"
#include "game/object.h"

#define MAX_NAMES 28
#define PADDING 4

// The lowest place for a name, so none covers the prompt.
#define BOTTOM 416

static bool shown;

// Where the names are so far, so the next one can keep clear of them.
static SDL_Rect places[MAX_NAMES];
static int count;

void flip_names_show(bool show)
{
    if (show != shown) {
        shown = show;
        flip_redraw();
    }
}

bool flip_names_are_shown(void)
{
    return shown;
}

static SDL_Color color_of(const FlipTarget* target)
{
    if (target->enemy) {
        return flip_color_poor;
    }

    if (target->obj == OBJ_HANDLE_NULL) {
        return flip_color_gold;
    }

    if (flip_is_ours(target->obj)) {
        return flip_color_good;
    }

    return flip_is_critter(target->obj) ? flip_color_text : flip_color_gold;
}

// Above their heads.
static SDL_FPoint anchor_of(const FlipTarget* target)
{
    SDL_FPoint point;
    TigRect rect;

    if (target->obj == OBJ_HANDLE_NULL) {
        point = flip_tile_middle(target->loc);
    } else {
        object_get_rect(target->obj, 0, &rect);
        point.x = (float)(rect.x + rect.width / 2);
        point.y = (float)rect.y;
    }

    return flip_view_to_screen(point.x, point.y);
}

static bool is_free(const SDL_Rect* place)
{
    int index;

    for (index = 0; index < count; index++) {
        if (SDL_HasRectIntersection(place, &(places[index]))) {
            return false;
        }
    }

    return true;
}

// Tries a few places above and below. In a crowd some names are left out,
// rather than all of them unreadable.
static bool find_place(SDL_Rect* place)
{
    static const int moves[] = { 0, -1, 1, -2, 2 };
    int top = place->y;
    int index;

    for (index = 0; index < (int)SDL_arraysize(moves); index++) {
        place->y = SDL_clamp(top + moves[index] * place->h, 4, BOTTOM - place->h);
        if (is_free(place)) {
            return true;
        }
    }

    return false;
}

static void draw_name(const FlipTarget* target)
{
    const char* name = target->name[0] != '\0' ? target->name : flip_verb_name(target->verb);
    SDL_FPoint anchor = anchor_of(target);
    SDL_Rect place;

    place.w = flip_text_width(FLIP_TEXT_LABEL, name) + 2 * PADDING;
    place.h = flip_text_line_height(FLIP_TEXT_LABEL) + 1;
    place.x = SDL_clamp((int)anchor.x - place.w / 2, 4, FLIP_SCREEN_WIDTH - 4 - place.w);
    place.y = (int)anchor.y - place.h - 2;

    if (count == MAX_NAMES || !find_place(&place)) {
        return;
    }

    places[count++] = place;
    flip_backdrop(&place);
    flip_text(place.x + PADDING, place.y, FLIP_TEXT_LABEL, color_of(target), name);
}

void flip_names_draw(void)
{
    const FlipTarget* target;
    int index;

    if (!shown) {
        return;
    }

    count = 0;
    for (index = 0; (target = flip_target_at(index)) != NULL; index++) {
        SDL_FPoint point = target->obj != OBJ_HANDLE_NULL ? flip_feet_of(target->obj) : flip_tile_middle(target->loc);

        // What can be bashed is there a second time, to be picked or opened.
        if (target->verb != FLIP_VERB_BASH && flip_is_on_screen(point)) {
            draw_name(target);
        }
    }
}
