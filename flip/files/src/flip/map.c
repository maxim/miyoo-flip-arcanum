#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flip/flip.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/journey.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/things.h"
#include "flip/view.h"
#include "flip/ways.h"
#include "flip/windows.h"
#include "game/map.h"
#include "game/sector.h"
#include "game/timeevent.h"
#include "ui/wmap_ui.h"

// The maps of the world and of towns. They keep the game's picture, sharp at
// 1:1. A marker goes over it with the D-pad and stays on places close by, or
// anywhere with the left stick.

// How far one press moves the marker, and how close a place has to be then.
#define STEP 30
#define REACH 27

// The left stick at its limit, in pixels a second.
#define STICK_SPEED 260.0f

#define NAME_Y (FLIP_PAGE_BOTTOM - 25)

// Where the marker is on the map. The parts of a pixel are for the stick.
static float marker_x;
static float marker_y;

// What the marker was put on last.
static WmapUiView shown_view;
static bool travelling;
static bool is_open;

// Whether Y made the stops there are. Otherwise there's only the end of the last
// journey, if something came up on the way.
static bool has_chosen_stops;

// Where the hero wants to travel to, while they walk out of the town.
static int wish_x;
static int wish_y;

// How many ways to other maps are marked on the map of the town.
static int way_count;

static int spot_x(void)
{
    return (int)marker_x;
}

static int spot_y(void)
{
    return (int)marker_y;
}

static void put_marker(int x, int y)
{
    wmap_ui_spot_clamp(&x, &y);
    marker_x = (float)x;
    marker_y = (float)y;
    wmap_ui_spot_show(x, y);
    flip_redraw();
}

static void put_marker_on_hero(void)
{
    int x;
    int y;

    wmap_ui_hero_spot(&x, &y);
    put_marker(x, y);
}

// To go on with one press after a stop or a fight on the way.
static void put_marker_where_it_goes_on(void)
{
    int x;
    int y;

    put_marker_on_hero();

    if (wmap_ui_stop_count() > 0) {
        wmap_ui_stop_get(wmap_ui_stop_count() - 1, &x, &y);
        put_marker(x, y);
    }
}

static bool is_town_view(WmapUiView view)
{
    return view == WMAP_UI_VIEW_TOWN || view == WMAP_UI_VIEW_WHOLE_TOWN;
}

// ----- Places -----

// The game's own first, then the ways to other maps.
static int place_count(void)
{
    return wmap_ui_place_count() + (is_town_view(wmap_ui_view_get()) ? way_count : 0);
}

static WmapUiPlace place_get(int index)
{
    return index < wmap_ui_place_count() ? wmap_ui_place_get(index) : flip_way_get(index - wmap_ui_place_count());
}

// Signs say "- 3 Lungsten Road * The Pettibone Residence -".
static const char* name_of(int index)
{
    static char name[120];
    const char* start = place_get(index).name;
    size_t length;

    SDL_strlcpy(name, start + strspn(start, "- "), sizeof(name));
    for (length = strlen(name); length > 0 && strchr("- ", name[length - 1]) != NULL; length--) {
        name[length - 1] = '\0';
    }

    return name;
}

// Without the address.
static const char* short_name_of(int index)
{
    const char* name = name_of(index);
    const char* house = strstr(name, "* ");

    return house != NULL ? house + 2 : name;
}

// Pixels in the picture, as they look.
static int distance(int x1, int y1, int x2, int y2)
{
    return SDL_max(SDL_abs(x1 - x2), SDL_abs(y1 - y2));
}

// The nearest place within reach of a position in the picture, or -1. `except`
// is the one to leave.
static int place_near(int x, int y, int reach, int except)
{
    int nearest = -1;
    int index;

    for (index = 0; index < place_count(); index++) {
        WmapUiPlace place = place_get(index);
        int away;

        wmap_ui_spot_to_picture(&(place.x), &(place.y));
        away = distance(place.x, place.y, x, y);
        if (index != except && away <= reach) {
            nearest = index;
            reach = away - 1;
        }
    }

    return nearest;
}

static int place_at_marker(void)
{
    int x = spot_x();
    int y = spot_y();

    wmap_ui_spot_to_picture(&x, &y);
    return place_near(x, y, 5, -1);
}

static bool is_on_hero(void)
{
    int x = spot_x();
    int y = spot_y();
    int hero_x;
    int hero_y;

    wmap_ui_hero_spot(&hero_x, &hero_y);
    wmap_ui_spot_to_picture(&x, &y);
    wmap_ui_spot_to_picture(&hero_x, &hero_y);

    return distance(x, y, hero_x, hero_y) <= 5;
}

static void go_to_place(int index)
{
    WmapUiPlace place = place_get(index);

    put_marker(place.x, place.y);
}

// ----- Changing the map -----

// From far away to near.
static const WmapUiView zoom_steps[] = {
    WMAP_UI_VIEW_CONTINENT,
    WMAP_UI_VIEW_WORLD,
    WMAP_UI_VIEW_WHOLE_TOWN,
    WMAP_UI_VIEW_TOWN,
};

static int zoom_step(void)
{
    int step = 0;

    while (zoom_steps[step] != wmap_ui_view_get()) {
        step++;
    }

    return step;
}

static bool can_zoom(int by)
{
    int nearest = wmap_ui_is_in_town() && !wmap_ui_is_selecting() ? 3 : 1;
    int furthest = wmap_ui_is_land_blocked() && !wmap_ui_is_selecting() ? 2 : 0;
    int step = zoom_step() + by;

    return step >= furthest && step <= nearest;
}

// The marker stays where it was. Only a town map has spots of its own.
static void change_view(WmapUiView view)
{
    WmapUiView before = wmap_ui_view_get();

    if (view == before) {
        return;
    }

    wmap_ui_view_set(view);
    shown_view = wmap_ui_view_get();
    if (is_town_view(shown_view)) {
        way_count = flip_ways_find();
    }
    if (is_town_view(shown_view) != is_town_view(before)) {
        put_marker_on_hero();
    } else {
        put_marker(spot_x(), spot_y());
    }
}

static void zoom(int by)
{
    static char blocked[] = "The map of the land can't be opened right here, by the water or the rocks.";

    if (can_zoom(by)) {
        change_view(zoom_steps[zoom_step() + by]);
    } else if (by < 0 && wmap_ui_is_land_blocked()) {
        flip_message_str(blocked);
    }
}

static void look_at_map(void)
{
    TigRect map = wmap_ui_map_rect();
    SDL_FRect part = { (float)map.x, (float)map.y, (float)map.width, (float)map.height };

    flip_view_look_at(&part);
}

static void enter(void)
{
    // Back from the list of places, for instance.
    if (is_open) {
        return;
    }

    is_open = true;
    wmap_ui_uncover();
    shown_view = wmap_ui_view_get();
    way_count = is_town_view(shown_view) ? flip_ways_find() : 0;
    put_marker_where_it_goes_on();
}

static void leave(void)
{
    // Behind the list of places it stays as it was.
    if (!wmap_ui_is_created()) {
        flip_view_look_at(NULL);
    }
}

// ----- Buttons -----

static void clear_stops(void)
{
    while (wmap_ui_stop_count() > 0) {
        wmap_ui_stop_remove(wmap_ui_stop_count() - 1);
    }
    has_chosen_stops = false;
    flip_redraw();
}

static bool is_on_last_stop(void)
{
    return wmap_ui_stop_count() > 0 && wmap_ui_stop_at(spot_x(), spot_y()) == wmap_ui_stop_count() - 1;
}

static void travel(void)
{
    if (wmap_ui_is_selecting()) {
        wmap_ui_spot_choose(spot_x(), spot_y());
        return;
    }

    if (!is_on_last_stop()) {
        // Where the last journey was going to isn't on the way any more.
        if (!has_chosen_stops) {
            clear_stops();
        }
        if (!wmap_ui_stop_add(spot_x(), spot_y())) {
            return;
        }
    }
    wmap_ui_travel();
}

static void walk_there(void)
{
    int64_t loc = wmap_ui_spot_loc(spot_x(), spot_y());

    wmap_ui_close();
    flip_journey_start(loc);
}

static bool leads_to_wish(int64_t sector)
{
    return wmap_ui_is_way(sector, wish_x, wish_y);
}

// The marker goes there at once: a map that's opened later has nothing to do
// with this walk.
static void open_at_wish(void)
{
    wmap_ui_open();
    if (wmap_ui_is_created() && wmap_ui_is_travel_possible()) {
        enter();
        put_marker(wish_x, wish_y);
    }
}

// Out of the town first. The map opens again there, with the marker where it is
// now, so it takes one more press to go on.
static void leave_town(void)
{
    bool goes_somewhere = !is_on_hero();

    wish_x = spot_x();
    wish_y = spot_y();

    wmap_ui_close();
    if (goes_somewhere) {
        flip_journey_leave_town(leads_to_wish, open_at_wish);
    } else {
        flip_journey_leave_town(NULL, wmap_ui_open);
    }
}

// What A does where the marker is now.
typedef enum Going {
    GOING_NOWHERE,
    GOING_ON_FOOT,
    GOING_OUT_OF_TOWN,
    GOING_FAR,
    GOING_CLOSER,
} Going;

static Going going(void)
{
    WmapUiView view = wmap_ui_view_get();

    if (wmap_ui_is_selecting()) {
        return GOING_FAR;
    }
    if (is_town_view(view)) {
        return is_on_hero() ? GOING_NOWHERE : GOING_ON_FOOT;
    }
    if (!wmap_ui_is_travel_possible()) {
        return wmap_ui_map_is_outside(map_current_map()) ? GOING_OUT_OF_TOWN : GOING_NOWHERE;
    }
    if (is_on_hero()) {
        return view == WMAP_UI_VIEW_CONTINENT ? GOING_CLOSER : GOING_NOWHERE;
    }

    // On the map of the whole land, a finger's width is a day's journey.
    return view == WMAP_UI_VIEW_CONTINENT && place_at_marker() == -1 ? GOING_CLOSER : GOING_FAR;
}

// At the wrong end of a town, water or mountains may be between here and there. The
// engine only says so, but the hero can walk around to the right one.
static bool starts_elsewhere(void)
{
    int64_t sector = sector_id_from_loc(flip_place_of(flip_hero()));
    bool begins_here = wmap_ui_stop_count() == 0 || (!has_chosen_stops && !is_on_last_stop());

    return begins_here
        && !wmap_ui_is_selecting()
        && !wmap_ui_is_way(sector, spot_x(), spot_y());
}

static void go(void)
{
    switch (going()) {
    case GOING_ON_FOOT:
        walk_there();
        break;
    case GOING_OUT_OF_TOWN:
        leave_town();
        break;
    case GOING_FAR:
        if (starts_elsewhere()) {
            leave_town();
            break;
        }
        if (!wmap_ui_is_selecting()) {
            change_view(WMAP_UI_VIEW_WORLD);
        }
        travel();
        break;
    case GOING_CLOSER:
        zoom(1);
        break;
    default:
        break;
    }
}

static void change_stop(void)
{
    int index = wmap_ui_stop_at(spot_x(), spot_y());

    if (index != -1) {
        wmap_ui_stop_remove(index);
    } else if (wmap_ui_stop_add(spot_x(), spot_y())) {
        has_chosen_stops = true;
    }

    if (wmap_ui_stop_count() == 0) {
        has_chosen_stops = false;
    }
}

static int by_name(const void* a, const void* b)
{
    return strcmp(place_get(*(const int*)a).name, place_get(*(const int*)b).name);
}

static int place_near_hero(void)
{
    int x;
    int y;

    wmap_ui_hero_spot(&x, &y);
    wmap_ui_spot_to_picture(&x, &y);
    return place_near(x, y, 100000, -1);
}

static void list_places(void)
{
    int places[FLIP_CHOICE_MAX];
    int count = SDL_min(place_count(), FLIP_CHOICE_MAX);
    int index;

    for (index = 0; index < count; index++) {
        places[index] = index;
    }
    qsort(places, count, sizeof(places[0]), by_name);

    flip_choice_begin("Places you know");
    for (index = 0; index < count; index++) {
        flip_choice_add(places[index], name_of(places[index]));
    }
    flip_choice_focus(place_near_hero());
    flip_choice_open(go_to_place);
}

// Places in towns and the player's own notes have nothing but a name.
static bool is_explained(int place)
{
    const char* description = place != -1 ? place_get(place).description : NULL;

    return description != NULL && description[0] != '\0';
}

static void explain(void)
{
    int place = place_at_marker();

    if (is_explained(place)) {
        WmapUiPlace info = place_get(place);

        flip_reader_open(name_of(place), info.description);
    } else if (place_count() > 0) {
        list_places();
    }
}

static bool press(FlipButton button)
{
    flip_redraw();

    if (wmap_ui_is_travelling()) {
        if (button == FLIP_A || button == FLIP_B || button == FLIP_START) {
            wmap_ui_travel();
        }
        return true;
    }

    switch (button) {
    case FLIP_A:
        go();
        break;
    case FLIP_L2:
    case FLIP_L3:
        zoom(-1);
        break;
    case FLIP_R2:
    case FLIP_R3:
        zoom(1);
        break;
    case FLIP_L1:
    case FLIP_R1:
        if (!wmap_ui_is_selecting()) {
            flip_window_switch(FLIP_WINDOW_MAP, button == FLIP_L1 ? -1 : 1);
        }
        break;
    case FLIP_B:
    case FLIP_START:
        wmap_ui_close();
        break;
    default:
        break;
    }

    return true;
}

static bool can_have_stops(void)
{
    return wmap_ui_view_get() == WMAP_UI_VIEW_WORLD && !wmap_ui_is_travelling() && wmap_ui_is_travel_possible();
}

static void tap(FlipButton button)
{
    if (button == FLIP_X && !wmap_ui_is_travelling() && place_count() > 0) {
        list_places();
    }

    if (button == FLIP_Y && can_have_stops()) {
        change_stop();
        flip_redraw();
    }
}

static void hold(FlipButton button)
{
    if (button == FLIP_X && !wmap_ui_is_travelling()) {
        explain();
    }

    if (button == FLIP_Y && can_have_stops()) {
        clear_stops();
    }
}

static void step(int dx, int dy)
{
    int x = spot_x();
    int y = spot_y();
    int place;

    if (wmap_ui_is_travelling()) {
        return;
    }

    wmap_ui_spot_to_picture(&x, &y);
    place = place_near(x + dx * STEP, y + dy * STEP, REACH, place_at_marker());
    if (place != -1) {
        go_to_place(place);
        return;
    }

    x += dx * STEP;
    y += dy * STEP;
    wmap_ui_picture_to_spot(&x, &y);
    put_marker(x, y);
}

static void push_marker(float seconds)
{
    float scale = 1.0f;
    float x = marker_x;
    float y = marker_y;
    int spot_x0 = 0;
    int spot_x1 = 100;
    int unused = 0;

    // How much of the map one pixel stands for.
    wmap_ui_picture_to_spot(&spot_x0, &unused);
    unused = 0;
    wmap_ui_picture_to_spot(&spot_x1, &unused);
    scale = (float)(spot_x1 - spot_x0) / 100.0f;

    x += flip_pad.left.x * STICK_SPEED * scale * seconds;
    y += flip_pad.left.y * STICK_SPEED * scale * seconds;
    put_marker((int)x, (int)y);

    // Unless it's against the edge, it keeps the part of a pixel.
    if (SDL_fabsf(marker_x - x) < 1.0f) {
        marker_x = x;
    }
    if (SDL_fabsf(marker_y - y) < 1.0f) {
        marker_y = y;
    }
}

// When the stick comes to rest near a place, the marker goes onto it.
static void settle(void)
{
    int x = spot_x();
    int y = spot_y();
    int place;

    wmap_ui_spot_to_picture(&x, &y);
    place = place_near(x, y, 14, -1);
    if (place != -1) {
        go_to_place(place);
    }
}

static void tick(float seconds)
{
    static bool pushed;
    bool pushing = flip_pad.left.x != 0.0f || flip_pad.left.y != 0.0f;

    // Not in `enter`, because a new window starts out whole after that.
    look_at_map();
    if (wmap_ui_whole_town_go_on()) {
        flip_redraw();
    }

    // The window can change maps by itself.
    if (wmap_ui_view_get() != shown_view) {
        shown_view = wmap_ui_view_get();
        put_marker_on_hero();
    }

    if (wmap_ui_is_travelling()) {
        travelling = true;
        flip_redraw();
        return;
    }

    if (travelling) {
        travelling = false;
        put_marker_where_it_goes_on();
    }

    if (pushing) {
        push_marker(seconds);
    } else if (pushed) {
        settle();
    }
    pushed = pushing;
}

// ----- Drawing -----

static SDL_Rect map_on_screen(void)
{
    TigRect map = wmap_ui_map_rect();
    SDL_FPoint start = flip_view_to_screen((float)map.x, (float)map.y);
    SDL_FPoint end = flip_view_to_screen((float)(map.x + map.width), (float)(map.y + map.height));

    return (SDL_Rect) { (int)start.x, (int)start.y, (int)(end.x - start.x), (int)(end.y - start.y) };
}

static SDL_FPoint on_screen(int x, int y)
{
    wmap_ui_spot_to_picture(&x, &y);
    return flip_view_to_screen((float)x, (float)y);
}

static void draw_dot(int x, int y, int size, SDL_Color color)
{
    SDL_FPoint point = on_screen(x, y);
    SDL_Rect edge = { (int)point.x - size / 2 - 1, (int)point.y - size / 2 - 1, size + 2, size + 2 };
    SDL_Rect dot = { edge.x + 1, edge.y + 1, size, size };

    flip_fill_round(&edge, 3, (SDL_Color) { 0, 0, 0, 255 });
    flip_fill_round(&dot, 2, color);
}

// The game marks them with two pixels here.
static void draw_dots(void)
{
    int index;
    int x;
    int y;

    for (index = 0; index < place_count(); index++) {
        WmapUiPlace place = place_get(index);

        draw_dot(place.x, place.y, 5, flip_color_text);
    }

    wmap_ui_hero_spot(&x, &y);
    draw_dot(x, y, 7, flip_color_good);
}

// The game marks only its own places on the large map of the town.
static void draw_ways(void)
{
    int index;

    for (index = 0; index < way_count; index++) {
        WmapUiPlace way = flip_way_get(index);

        draw_dot(way.x, way.y, 9, flip_color_gold);
    }
}

static bool overlaps(const SDL_Rect* rect, const SDL_Rect* others, int count)
{
    int index;

    for (index = 0; index < count; index++) {
        if (SDL_HasRectIntersection(rect, &(others[index]))) {
            return true;
        }
    }

    return false;
}

// The places' names beside them, as many as there's room for. The marker says
// the others.
static void draw_names(void)
{
    SDL_Rect map = map_on_screen();
    SDL_Rect drawn[60];
    int count = 0;
    int index;

    for (index = 0; index < place_count() && count < (int)SDL_arraysize(drawn); index++) {
        WmapUiPlace place = place_get(index);
        SDL_FPoint point = on_screen(place.x, place.y);
        const char* name = short_name_of(index);
        SDL_Rect label = { (int)point.x + 12, (int)point.y - 11, flip_text_width(FLIP_TEXT_LABEL, name) + 8, 22 };

        if (label.x + label.w > map.x + map.w) {
            label.x = (int)point.x - 12 - label.w;
        }
        if (!SDL_GetRectIntersection(&label, &map, &(drawn[count]))
            || drawn[count].w < label.w
            || drawn[count].h < label.h
            || overlaps(&label, drawn, count)) {
            continue;
        }

        count++;
        flip_backdrop(&label);
        flip_text(label.x + 4, label.y + 2, FLIP_TEXT_LABEL, flip_color_text, name);
    }
}

// Why the hero can't travel from here, for as long as that's so.
static void draw_trouble(void)
{
    SDL_Rect map = map_on_screen();
    SDL_Rect box = { map.x + 10, map.y + 8, map.w - 20, 0 };
    const char* text = "You can't travel from in here. Find the way out first.";

    if (is_town_view(wmap_ui_view_get()) || wmap_ui_is_selecting() || wmap_ui_is_travel_possible()) {
        return;
    }

    if (going() == GOING_OUT_OF_TOWN) {
        text = "You can't travel from inside the town. A walks you to its edge, where this map opens again.";
    }
    box.h = flip_text_block_height(box.w - 20, FLIP_TEXT_READ, text) + 12;
    flip_backdrop(&box);
    flip_text_block(box.x + 10, box.y + 5, box.w - 20, FLIP_TEXT_READ, flip_color_gold, text);
}

// Four strokes around the spot, so what's there can be seen.
static void draw_marker(void)
{
    SDL_FPoint point = on_screen(spot_x(), spot_y());
    int x = (int)point.x;
    int y = (int)point.y;
    SDL_Rect strokes[] = {
        { x - 20, y - 2, 11, 4 },
        { x + 9, y - 2, 11, 4 },
        { x - 2, y - 20, 4, 11 },
        { x - 2, y + 9, 4, 11 },
    };
    int index;

    for (index = 0; index < (int)SDL_arraysize(strokes); index++) {
        SDL_Rect edge = { strokes[index].x - 2, strokes[index].y - 2, strokes[index].w + 4, strokes[index].h + 4 };

        flip_fill(&edge, (SDL_Color) { 0, 0, 0, 255 });
    }
    for (index = 0; index < (int)SDL_arraysize(strokes); index++) {
        flip_fill(&(strokes[index]), flip_color_gold);
    }
}

// Under the map: what the marker is on, and when it is.
static void draw_line(void)
{
    DateTime now = timeevent_current_datetime();
    int place = place_at_marker();
    char date[60];
    char name[120] = "";
    int date_x;

    flip_date_text(&now, date, sizeof(date));
    date_x = FLIP_SCREEN_WIDTH - FLIP_PAGE_MARGIN - flip_text_width(FLIP_TEXT_LABEL, date);
    flip_text(date_x, NAME_Y + 4, FLIP_TEXT_LABEL, flip_color_muted, date);

    if (wmap_ui_is_travelling()) {
        SDL_strlcpy(name, "On the way", sizeof(name));
    } else if (place != -1) {
        SDL_strlcpy(name, name_of(place), sizeof(name));
    }
    if (!wmap_ui_is_travelling() && is_on_hero()) {
        SDL_strlcat(name, name[0] != '\0' ? ": you are here" : "You are here", sizeof(name));
    }
    flip_text_fitted(FLIP_PAGE_MARGIN, NAME_Y, date_x - FLIP_PAGE_MARGIN - 12, FLIP_TEXT_READ, flip_color_gold, name);
}

static const char* go_name(void)
{
    if (wmap_ui_is_selecting()) {
        return place_at_marker() != -1 ? "Teleport" : "";
    }

    switch (going()) {
    case GOING_ON_FOOT:
        return "Walk there";
    case GOING_OUT_OF_TOWN:
        return "Leave the town";
    case GOING_FAR:
        return "Travel";
    case GOING_CLOSER:
        return "Look closer";
    default:
        return "";
    }
}

static void draw(void)
{
    SDL_Rect map = map_on_screen();

    flip_page_leave_open(&map);
    if (wmap_ui_is_selecting()) {
        flip_page_begin("Teleport to where?", NULL);
    } else {
        flip_page_begin_window(FLIP_WINDOW_MAP);
    }
    flip_notice_place_above(NAME_Y - 4);

    if (wmap_ui_view_get() == WMAP_UI_VIEW_CONTINENT || wmap_ui_view_get() == WMAP_UI_VIEW_WHOLE_TOWN) {
        draw_dots();
    } else if (wmap_ui_view_get() == WMAP_UI_VIEW_TOWN) {
        draw_ways();
        draw_names();
    }
    draw_trouble();
    if (!wmap_ui_is_travelling()) {
        draw_marker();
    }
    draw_line();

    if (wmap_ui_is_travelling()) {
        flip_page_hints((FlipHint[]) { { FLIP_B, "Stop here" }, { 0, NULL } });
        return;
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_A, go_name() },
        { FLIP_Y, !can_have_stops() ? "" : (wmap_ui_stop_at(spot_x(), spot_y()) != -1 ? "Remove stop" : "Add stop") },
        { FLIP_X, place_count() > 0 ? "Places" : "" },
        { FLIP_L2, can_zoom(-1) ? "Further" : "" },
        { FLIP_R2, can_zoom(1) ? "Closer" : "" },
        { FLIP_B, "Close" },
        { 0, NULL },
    });
}

static void guide(void)
{
    bool in_town = wmap_ui_view_get() == WMAP_UI_VIEW_TOWN || wmap_ui_view_get() == WMAP_UI_VIEW_WHOLE_TOWN;
    const char* usual = in_town ? "Walk there" : "Travel";

    if (wmap_ui_is_travelling()) {
        flip_guide_button(FLIP_B, "Stop here", NULL);
        return;
    }

    flip_guide_dpad("To the next place, or a bit further");
    flip_guide_left_stick("Move the marker freely");
    flip_guide_button(FLIP_A, go_name()[0] != '\0' ? go_name() : usual, NULL);
    if (can_have_stops()) {
        flip_guide_button(FLIP_Y, "Add or take a stop", "Take them all");
    }
    flip_guide_button(FLIP_X, "List the places", "Explain this one");
    if (!wmap_ui_is_selecting()) {
        flip_guide_pair(FLIP_L1, FLIP_R1, "Schematics, inventory...", NULL);
    }
    if (in_town) {
        flip_guide_button(FLIP_L2, "Further. From the country, A leaves the town", NULL);
        flip_guide_button(FLIP_R2, "Closer", NULL);
    } else {
        flip_guide_pair(FLIP_L2, FLIP_R2, "Look from further away, or closer", NULL);
    }
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    static const char* const names[] = { "world", "land", "town", "whole-town" };
    int place = place_at_marker();

    SDL_snprintf(text,
        size,
        "map=%s go=%s travelling=%d stops=%d places=%d x=%d y=%d done=%d focus=%s",
        names[wmap_ui_view_get()],
        go_name(),
        wmap_ui_is_travelling(),
        wmap_ui_stop_count(),
        place_count(),
        spot_x(),
        spot_y(),
        wmap_ui_view_get() != WMAP_UI_VIEW_WHOLE_TOWN || wmap_ui_whole_town_is_done(),
        place != -1 ? name_of(place) : "");
}

static bool is_active(void)
{
    bool active = wmap_ui_is_created();

    // The next time, the marker starts on the hero again.
    if (!active) {
        if (is_open) {
            flip_view_look_at(NULL);
        }
        is_open = false;
        travelling = false;
    }

    return active;
}

const FlipLayer flip_map_layer = {
    .name = "map",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_active,
    .view = FLIP_VIEW_WHOLE,
    .bars = true,
    .notices = true,
    .enter = enter,
    .leave = leave,
    .press = press,
    .tap = tap,
    .hold = hold,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
