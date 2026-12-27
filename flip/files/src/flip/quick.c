#include "flip/panels.h"

#include "flip/action.h"
#include "flip/describe.h"
#include "flip/guide.h"
#include "flip/log.h"
#include "flip/news.h"
#include "flip/page.h"
#include "flip/party.h"
#include "flip/picker.h"
#include "flip/windows.h"
#include "game/obj.h"
#include "game/player.h"
#include "game/stat.h"
#include "game/timeevent.h"
#include "ui/charedit_ui.h"
#include "ui/fate_ui.h"
#include "ui/inven_ui.h"
#include "ui/logbook_ui.h"
#include "ui/schematic_ui.h"
#include "ui/sleep_ui.h"
#include "ui/wmap_ui.h"

// A list of everything that opens a window of the game, for the character and
// for each follower, and what the game has written so far. It opens where it
// was left, so what's used most is Select and A.

#define REFILL_SECONDS 0.4f

typedef enum Panel {
    PANEL_INVENTORY,
    PANEL_CHARACTER,
    PANEL_LOGBOOK,
    PANEL_MAP,
    PANEL_SCHEMATICS,
    PANEL_SLEEP,
    PANEL_FATE,
    PANEL_MESSAGES,
    PANEL_SAID,
    PANEL_COUNT,
} Panel;

static const char* const panel_names[PANEL_COUNT] = {
    "Inventory",
    "Character",
    "Logbook",
    "Map",
    "Schematics",
    "Wait or sleep",
    "Fate",
    "Messages",
    "What was said",
};

static FlipPicker picker;
static float refill_seconds;

// ----- What's in it -----

static void write_points(char* note, size_t size, int stat, const char* one, const char* many)
{
    int points = stat_level_get(player_get_local_pc_obj(), stat);

    if (points > 0) {
        SDL_snprintf(note, size, "%d %s", points, points == 1 ? one : many);
    }
}

static void write_note(Panel panel, char* note, size_t size)
{
    DateTime now;

    switch (panel) {
    case PANEL_CHARACTER:
        write_points(note, size, STAT_UNSPENT_POINTS, "point to spend", "points to spend");
        break;
    case PANEL_FATE:
        write_points(note, size, STAT_FATE_POINTS, "fate point", "fate points");
        break;
    case PANEL_SLEEP:
        now = timeevent_current_datetime();
        flip_time_text(&now, note, size);
        break;
    default:
        break;
    }
}

// Since it was last open. A point can wait for a long time and isn't news then.
static bool has_news(Panel panel)
{
    switch (panel) {
    case PANEL_CHARACTER:
        return flip_news_has(FLIP_NEWS_CHARACTER);
    case PANEL_LOGBOOK:
        return flip_news_has(FLIP_NEWS_LOGBOOK);
    case PANEL_MAP:
        return flip_news_has(FLIP_NEWS_MAP);
    default:
        return false;
    }
}

static bool is_text(Panel panel)
{
    return panel == PANEL_MESSAGES || panel == PANEL_SAID;
}

static void add(Panel panel, int64_t follower)
{
    FlipPickerEntry* entry = flip_picker_add(&picker, panel, 0, follower);
    const char* blocker = is_text(panel) ? NULL : flip_hero_blocker();
    char name[40];

    if (entry == NULL) {
        return;
    }

    SDL_strlcpy(entry->name, panel_names[panel], sizeof(entry->name));
    if (follower != OBJ_HANDLE_NULL) {
        // Two rows that both say "Character" are easily confused.
        flip_describe_name(follower, name, sizeof(name));
        SDL_snprintf(entry->name, sizeof(entry->name), "%s: %s", name, panel_names[panel]);
    }

    if (follower == OBJ_HANDLE_NULL) {
        write_note(panel, entry->note, sizeof(entry->note));
        entry->news = has_news(panel);
    } else if (panel == PANEL_INVENTORY && !inven_ui_can_open_inven(player_get_local_pc_obj(), follower)) {
        blocker = "Not possible";
    }

    if (panel == PANEL_SLEEP && blocker == NULL) {
        blocker = sleep_ui_refusal();
    }
    if (blocker != NULL) {
        SDL_strlcpy(entry->reason, blocker, sizeof(entry->reason));
    }
}

static void add_follower(int64_t follower)
{
    char name[40];

    flip_describe_name(follower, name, sizeof(name));
    flip_picker_section(&picker, name);
    add(PANEL_INVENTORY, follower);
    add(PANEL_CHARACTER, follower);
    add(PANEL_SCHEMATICS, follower);
}

static void fill(void)
{
    int64_t followers[FLIP_MAX_FOLLOWERS];
    int follower_count = flip_followers(followers);
    int index;

    SDL_strlcpy(picker.title, "Quick panels", sizeof(picker.title));

    flip_picker_begin(&picker);
    for (index = 0; index < PANEL_COUNT; index++) {
        add((Panel)index, OBJ_HANDLE_NULL);
    }

    for (index = 0; index < follower_count; index++) {
        add_follower(followers[index]);
    }
    flip_picker_end(&picker);
    refill_seconds = 0.0f;
}

// ----- Opening something -----

static void open_for_hero(Panel panel)
{
    int64_t hero = player_get_local_pc_obj();

    switch (panel) {
    case PANEL_INVENTORY:
        inven_ui_open(hero, OBJ_HANDLE_NULL, INVEN_UI_MODE_INVENTORY);
        break;
    case PANEL_CHARACTER:
        charedit_open(hero, CHAREDIT_MODE_ACTIVE);
        break;
    case PANEL_LOGBOOK:
        logbook_ui_open(hero);
        break;
    case PANEL_MAP:
        wmap_ui_open();
        break;
    case PANEL_SCHEMATICS:
        schematic_ui_toggle(hero, hero);
        break;
    case PANEL_SLEEP:
        sleep_ui_toggle(OBJ_HANDLE_NULL);
        break;
    case PANEL_FATE:
        fate_ui_toggle(hero);
        break;
    case PANEL_MESSAGES:
        flip_log_open_messages();
        break;
    case PANEL_SAID:
        flip_log_open_speech();
        break;
    default:
        break;
    }
}

// The same as in the menu on a follower's portrait.
static void open_for_follower(Panel panel, int64_t follower)
{
    int64_t hero = player_get_local_pc_obj();

    switch (panel) {
    case PANEL_INVENTORY:
        inven_ui_open(hero, follower, INVEN_UI_MODE_BARTER);
        break;
    case PANEL_CHARACTER:
        flip_window_open_sheet(follower);
        break;
    case PANEL_SCHEMATICS:
        schematic_ui_toggle(follower, hero);
        break;
    default:
        break;
    }
}

static void open_focused(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    Panel panel;
    int64_t follower;

    if (entry == NULL || entry->reason[0] != '\0') {
        return;
    }

    panel = (Panel)entry->kind;
    follower = entry->obj;

    // First, so the window doesn't open beneath it.
    flip_layer_close(&flip_quick_panels_layer);
    if (follower != OBJ_HANDLE_NULL) {
        open_for_follower(panel, follower);
    } else {
        open_for_hero(panel);
    }
}

// ----- The panel -----

static bool press(FlipButton button)
{
    switch (button) {
    case FLIP_A:
        fill();
        if (flip_picker_is_steady(&picker)) {
            open_focused();
        }
        break;
    case FLIP_B:
        flip_layer_close(&flip_quick_panels_layer);
        break;
    default:
        break;
    }

    return true;
}

// Held, it shows the guide.
static void tap(FlipButton button)
{
    if (button == FLIP_SELECT) {
        flip_layer_close(&flip_quick_panels_layer);
    }
}

static void step(int dx, int dy)
{
    flip_picker_step(&picker, dx, dy);
}

static void tick(float seconds)
{
    refill_seconds += seconds;
    if (refill_seconds >= REFILL_SECONDS) {
        fill();
    }
}

static void draw(void)
{
    const FlipPickerEntry* entry = flip_picker_focused(&picker);
    const FlipHint hints[] = {
        { FLIP_A, entry != NULL && entry->reason[0] == '\0' ? "Open" : NULL },
        { FLIP_B, "Close" },
    };

    flip_picker_draw(&picker, hints, SDL_arraysize(hints));
}

static void guide(void)
{
    flip_guide_dpad("Move");
    flip_guide_button(FLIP_A, "Open it", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    flip_picker_describe(&picker, text, size);
}

const FlipLayer flip_quick_panels_layer = {
    .name = "quick-panels",
    .still = FLIP_STILL_IN_FIGHT,
    .stick_steps = true,
    .press = press,
    .tap = tap,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};

void flip_quick_panels_open(void)
{
    if (player_get_local_pc_obj() == OBJ_HANDLE_NULL) {
        return;
    }

    fill();
    flip_layer_open(&flip_quick_panels_layer);
}
