#include "flip/grounds.h"

#include <tig/tig.h>

#include "flip/aim.h"
#include "flip/guide.h"
#include "flip/layer.h"
#include "flip/pointer.h"
#include "flip/subtitles.h"
#include "flip/view.h"
#include "ui/charedit_ui.h"
#include "ui/fate_ui.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/logbook_ui.h"
#include "ui/mainmenu_ui.h"
#include "ui/sleep_ui.h"
#include "ui/slide_ui.h"
#include "ui/wmap_ui.h"

// What the game shows by itself. To replace the handling of one of them, write
// a FlipLayer in a file of its own and put it in the list at the end.

// ----- Movies and slides -----

static bool skip(FlipButton button)
{
    if (button == FLIP_A || button == FLIP_B || button == FLIP_START) {
        flip_key(SDL_SCANCODE_ESCAPE);
        return true;
    }

    return false;
}

static bool skip_one_slide(FlipButton button)
{
    if (button == FLIP_A) {
        flip_pointer_click(TIG_MOUSE_BUTTON_LEFT);
        flip_pointer_hide();
        return true;
    }

    return skip(button);
}

static void guide_to_movie(void)
{
    flip_guide_button(FLIP_A, "Skip it", NULL);
}

static void guide_to_slides(void)
{
    flip_guide_button(FLIP_A, "Next", NULL);
    flip_guide_button(FLIP_B, "Skip them all", NULL);
}

// A slide fills the screen.
static void draw_words(void)
{
    flip_subtitles_draw(FLIP_SCREEN_HEIGHT);
}

static const FlipLayer movie_layer = {
    .name = "movie",
    .active = tig_movie_is_playing,
    .view = FLIP_VIEW_WHOLE,
    .bars = true,
    .press = skip,
    .guide = guide_to_movie,
};

static const FlipLayer slides_layer = {
    .name = "slides",
    .active = slide_ui_is_active,
    .view = FLIP_VIEW_WHOLE,
    .bars = true,
    .press = skip_one_slide,
    .draw = draw_words,
    .describe = flip_subtitles_describe,
    .guide = guide_to_slides,
};

// ----- The game's windows, worked with the pointer -----

// As in `flip_usual_press`.
static void guide_to_pointer(void)
{
    flip_guide_right_stick("Move the pointer");
    flip_guide_button(FLIP_A, "Click", NULL);
    flip_guide_button(FLIP_B, "Right-click", NULL);
    flip_guide_button(FLIP_START, "Back", NULL);
}

// Books and schematics only show in the mode.
static bool mode_has_window(void)
{
    switch (intgame_mode_get()) {
    case INTGAME_MODE_BARTER:
    case INTGAME_MODE_WMAP:
    case INTGAME_MODE_SLEEP:
    case INTGAME_MODE_LOGBOOK:
    case INTGAME_MODE_INVEN:
    case INTGAME_MODE_CHAREDIT:
    case INTGAME_MODE_LOOT:
    case INTGAME_MODE_STEAL:
    case INTGAME_MODE_QUANTITY:
    case INTGAME_MODE_SCHEMATIC:
    case INTGAME_MODE_WRITTEN:
    case INTGAME_MODE_NPC_IDENTIFY:
    case INTGAME_MODE_NPC_REPAIR:
        return true;
    default:
        return false;
    }
}

// A window can also be open in another mode: using an item from the inventory
// changes the mode, but the inventory stays.
static bool window_is_open(void)
{
    return mode_has_window()
        || inven_ui_is_created()
        || charedit_is_created()
        || logbook_ui_is_created()
        || wmap_ui_is_created()
        || sleep_ui_is_active()
        || fate_ui_is_open();
}

static const FlipLayer window_layer = {
    .name = "window",
    .still = FLIP_STILL_IN_FIGHT,
    .active = window_is_open,
    .view = FLIP_VIEW_WHOLE,
    .bars = true,
    .pointer = true,
    .guide = guide_to_pointer,
};

// ----- Before there's a game -----

static bool always(void)
{
    return true;
}

static const FlipLayer nothing_layer = {
    .name = "nothing",
    .active = always,
    .view = FLIP_VIEW_WHOLE,
    .bars = true,
};

const FlipLayer* const flip_grounds[] = {
    &movie_layer,
    &slides_layer,
    &flip_question_layer,
    &flip_saves_layer,
    &flip_ready_hero_layer,
    &flip_own_hero_layer,
    &flip_character_layer,
    &flip_quantity_layer,
    &flip_loot_layer,
    &flip_reading_layer,
    &flip_inventory_layer,
    &flip_trade_layer,
    &flip_logbook_layer,
    &flip_schematics_layer,
    &flip_map_layer,
    &flip_options_layer,
    &flip_menu_layer,
    &flip_sleep_layer,
    &flip_fate_layer,
    &window_layer,
    &flip_conversation_layer,
    &flip_aim_layer,
    &flip_world_layer,
    &nothing_layer,
    NULL,
};
