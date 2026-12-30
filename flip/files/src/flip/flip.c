#include "flip/flip.h"

#include <stdio.h>
#include <time.h>
#include <unistd.h>

#include "flip/aim.h"
#include "flip/autosave.h"
#include "flip/battery.h"
#include "flip/camera.h"
#include "flip/cross.h"
#include "flip/enlarge.h"
#include "flip/fight.h"
#include "flip/fightlog.h"
#include "flip/grounds.h"
#include "flip/hidden.h"
#include "flip/journey.h"
#include "flip/layer.h"
#include "flip/log.h"
#include "flip/news.h"
#include "flip/notice.h"
#include "flip/opening.h"
#include "flip/pad.h"
#include "flip/paint.h"
#include "flip/panels.h"
#include "flip/pointer.h"
#include "flip/probe.h"
#include "flip/probe_clock.h"
#include "flip/seeing.h"
#include "flip/since.h"
#include "flip/speech.h"
#include "flip/stall.h"
#include "flip/still.h"
#include "flip/story.h"
#include "flip/subtitles.h"
#include "flip/target.h"
#include "flip/view.h"
#include "flip/walk.h"
#include "flip/ways.h"
#include "flip/weapons.h"
#include "game/scroll.h"
#include "game/timeevent.h"

// Ties the layer to the engine: tig tells us about every event, before every
// flip, and once per frame in whichever loop the engine is in.

// The engine's loops run as fast as they can, and leave it to the screen to
// slow them down. Nothing does that while nothing changes, so we wait.
#define FRAME_NS SDL_MS_TO_NS(16)

// A longer pause than this wasn't a frame. The game was loading, or the Flip
// was asleep.
#define PAUSE_NS SDL_SECONDS_TO_NS(1)

#define MAX_TICK_SECONDS 0.1f

// The clock of the animations counts eight for each millisecond.
#define ANIM_CLOCK 8

// What steps and blows would do with 60 frames a second, and from when one counts as
// late. Something later than the longest delay waited for something else than a slow
// frame, so it doesn't rush after it.
#define FAST_FRAME_MS 17
#define LATE_MS 20
#define LONGEST_DELAY_MS 300

// So a slow frame at its start doesn't swallow most of a zoom.
#define MAX_VIEW_SECONDS 0.034f

static bool enabled;
static tig_window_handle_t world_window = TIG_WINDOW_HANDLE_INVALID;

// The scene the picture was last put together for.
static const FlipLayer* shown_scene;

static bool flipped_since_ping;

// Unlike SDL's clock, this one goes on while the Flip sleeps.
static Uint64 real_time_ns(void)
{
    Uint64 virtual_ns;
    struct timespec now;

    if (flip_probe_clock_ns(&virtual_ns)) {
        return virtual_ns;
    }

#ifdef CLOCK_BOOTTIME
    clock_gettime(CLOCK_BOOTTIME, &now);
#else
    clock_gettime(CLOCK_MONOTONIC, &now);
#endif
    return (Uint64)now.tv_sec * SDL_NS_PER_SECOND + (Uint64)now.tv_nsec;
}

static float seconds_between(Uint64 from, Uint64 to, float most)
{
    return SDL_min((float)(to - from) / (float)SDL_NS_PER_SECOND, most);
}

// ----- What the screen shows -----

// Our own question panel replaces the game's box, and in the world its bars and
// other windows are gone. They still work: only the picture and the pointer
// miss them.
static bool is_left_out(tig_window_handle_t window_handle)
{
    TigWindowModalDialogInfo info;
    tig_window_handle_t box;

    if (tig_window_modal_dialog_get(&info, &box) && box == window_handle) {
        return true;
    }

    return !flip_layer_scene()->bars && window_handle != world_window;
}

// Puts the picture together anew when windows appear or go.
static void follow_scene(void)
{
    const FlipLayer* scene = flip_layer_scene();

    if (scene != shown_scene) {
        shown_scene = scene;
        flip_view_look_at(NULL);
        flip_redraw();
        tig_window_invalidate_rect(NULL);
    }
}

static bool in_world(void)
{
    return flip_layer_scene()->view == FLIP_VIEW_WORLD;
}

static void aim_view(void)
{
    static bool was_with_camera;
    bool with_camera = in_world() && !flip_view_looks_at_part();
    SDL_FRect wanted = flip_view_wanted(in_world());
    const SDL_FRect* before = flip_view_target();

    // The camera moves smoothly by itself. Everything else is a trip.
    if (was_with_camera && with_camera && wanted.w == before->w) {
        flip_view_follow(&wanted);
    } else {
        flip_view_go(&wanted);
    }
    was_with_camera = with_camera;
}

static bool prepare(SDL_FRect* view)
{
    static Uint64 last;
    Uint64 now = SDL_GetTicksNS();

    flipped_since_ping = true;

    follow_scene();
    aim_view();
    if (flip_view_update(seconds_between(last, now, MAX_VIEW_SECONDS))) {
        // What we draw may follow something in the world.
        flip_redraw();
    }
    last = now;

    *view = flip_view;
    return flip_layer_take_redraw();
}

static bool shows_notices(void)
{
    return !flip_layer_scene()->bars || flip_layer_scene()->notices;
}

static void draw(SDL_Renderer* renderer)
{
    flip_paint_begin(renderer);
    if (!flip_layer_scene()->bars) {
        flip_speech_draw();
    }
    flip_layer_draw();
    if (shows_notices()) {
        flip_notice_draw();
    }
    flip_paint_end();
}

// ----- Input -----

static void wait_for_frame(void)
{
    // When the next frame should start. Kept as a schedule, because each wait
    // takes a little longer than asked for.
    static Uint64 due;
    Uint64 now = SDL_GetTicksNS();

    if (flip_probe_clock_wait_frame(flip_probe_fd(), flipped_since_ping)) {
        flipped_since_ping = false;
        return;
    }

    // Some loops check for input without showing anything. They're not frames.
    if (!flipped_since_ping) {
        return;
    }
    flipped_since_ping = false;

    if (now < due) {
        SDL_DelayNS(due - now);
        due += FRAME_NS;
    } else {
        // Late, so there's nothing to catch up on.
        due = SDL_max(due + FRAME_NS, now);
    }
}

// A real mouse, or the play-tests' one, is somewhere on the screen. The game
// wants to know where in its picture.
static void move_mouse(float x, float y)
{
    SDL_FPoint point = flip_view_to_game(x, y);

    flip_pointer_move(point.x, point.y);
}

// The volume and power buttons arrive as keys. spruce does what they're for, and the
// game would only take them for "any key", which ends a slide.
static bool is_for_spruce(SDL_Scancode key)
{
    return key == SDL_SCANCODE_VOLUMEUP || key == SDL_SCANCODE_VOLUMEDOWN || key == SDL_SCANCODE_MUTE
        || key == SDL_SCANCODE_POWER;
}

static bool take_event(const SDL_Event* event)
{
    if (flip_pad_event(event)) {
        return true;
    }

    switch (event->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        return is_for_spruce(event->key.scancode);
    case SDL_EVENT_MOUSE_MOTION:
        move_mouse(event->motion.x, event->motion.y);
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        move_mouse(event->button.x, event->button.y);
        return false;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        // The engine stops scrolling and hides its pointer when the mouse
        // leaves. The Flip has no mouse that could.
        return true;
    case SDL_EVENT_RENDER_DEVICE_RESET:
        flip_paint_forget_textures();
        flip_enlarge_forget();
        flip_redraw();
        return false;
    default:
        return false;
    }
}

static void hand_out_input(void)
{
    static Uint64 last;
    Uint64 now = real_time_ns();
    bool paused = now - last > PAUSE_NS;
    float seconds = seconds_between(last, now, MAX_TICK_SECONDS);
    FlipPress press;

    last = now;
    if (!tig_get_active()) {
        tig_set_active(true);
    }

    // What was pressed during a pause was meant for what the screen showed
    // before it. And a button may have been let go without us hearing of it.
    if (paused) {
        flip_pad_forget();
    }

    // As soon as there's a game, before anything can be sold.
    if (in_world()) {
        flip_story_load();
    }

    flip_place_modal();
    flip_opening_tick(seconds);
    flip_trade_follow_party();
    flip_layer_pass_time(seconds);
    flip_pad_update();
    while (flip_pad_next(&press)) {
        if (press.down) {
            flip_journey_pressed();
        }
        flip_layer_press(press);
    }

    flip_fight_find_actor();
    flip_layer_tick(seconds);
    flip_journey_tick();
    flip_still_tick();
    if (in_world()) {
        flip_camera_tick(seconds);
        flip_ways_tick(seconds);
        flip_hidden_tick(seconds);
        flip_seeing_tick(seconds);
    }
    flip_speech_tick();
    flip_news_tick(seconds);
    if (shows_notices()) {
        flip_notice_tick(seconds);
    }
    flip_fightlog_tick(seconds);
    flip_stall_tick(seconds);
    flip_battery_tick(seconds);
    flip_probe_answer();

    follow_scene();
    aim_view();
    if (flip_layer_top()->pointer) {
        flip_pointer_keep_in_view();
    }
}

// ----- What the engine calls -----

bool flip_enabled(void)
{
    return enabled;
}

void flip_init(void)
{
    static const TigVideoPresenter presenter = {
        .width = FLIP_SCREEN_WIDTH,
        .height = FLIP_SCREEN_HEIGHT,
        .prepare = prepare,
        .enlarge = flip_enlarge,
        .draw = draw,
        .lift = flip_lift,
    };
    static const TigMessageListener listener = {
        .before = wait_for_frame,
        .event = take_event,
        .after = hand_out_input,
    };

    if (SDL_getenv("ARC_FLIP_PAD") == NULL) {
        return;
    }

    enabled = true;
    flip_probe_clock_init();
#ifdef BINK_FFMPEG
    tig_movie_cancel = flip_powering_off;
#endif
    flip_subtitles_init();
    flip_pad_init();
    tig_video_set_presenter(&presenter);
    tig_message_set_listener(&listener);
    tig_window_set_left_out_func(is_left_out);
}

void flip_set_world_window(tig_window_handle_t window_handle)
{
    world_window = window_handle;
}

void flip_reset(void)
{
    if (enabled) {
        flip_place_forget();
        flip_layer_close_all();
        flip_still_tick();
        flip_notice_clear();
        flip_news_reset();
        flip_since_reset();
        flip_autosave_reset();
        flip_journey_forget();
        flip_target_reset();
        flip_opening_reset();
        flip_hidden_reset();
        flip_seeing_reset();
        flip_aim_reset();
        flip_fight_reset();
        flip_weapons_reset();
        flip_fightlog_clear();
        flip_stall_reset();
        flip_camera_reset();
        flip_walk_reset();
        flip_cross_reset();
        flip_log_clear();
        flip_actions_reset();
    }
}

// A normal exit crashed on the Flip. A host trace showed two GL context
// deletions in the SDL2 backend. We haven't confirmed the crash site on
// the Flip. The engine has already closed its window, sound and files, so
// let the system do the rest. The main menu's Exit Game never returns to
// main() and needs to come through here too.
void flip_leave(int exit_code)
{
    if (enabled) {
        fflush(NULL);
        _exit(exit_code);
    }
}

bool flip_scroll_at_edges(void)
{
    // By how far left or right, and up or down, the pointer is pushed.
    static const int directions[3][3] = {
        { SCROLL_DIRECTION_UP_LEFT, SCROLL_DIRECTION_UP, SCROLL_DIRECTION_UP_RIGHT },
        { SCROLL_DIRECTION_LEFT, -1, SCROLL_DIRECTION_RIGHT },
        { SCROLL_DIRECTION_DOWN_LEFT, SCROLL_DIRECTION_DOWN, SCROLL_DIRECTION_DOWN_RIGHT },
    };
    int dx;
    int dy;

    if (!enabled) {
        return false;
    }

    // In the world we have a camera of our own.
    if (in_world()) {
        return true;
    }

    if (flip_layer_top()->pointer && flip_pointer_at_edge(&dx, &dy)) {
        scroll_start(directions[dy + 1][dx + 1]);
    } else {
        scroll_stop();
    }

    return true;
}

static SDL_Color message_color(int type)
{
    switch (type) {
    case UI_MSG_TYPE_LEVEL:
    case UI_MSG_TYPE_BLESS:
        return flip_color_good;
    case UI_MSG_TYPE_POISON:
    case UI_MSG_TYPE_CURSE:
    case UI_MSG_TYPE_EXCLAMATION:
        return flip_color_gold;
    default:
        return flip_color_text;
    }
}

// The engine leaves this one empty for its bar to fill in.
static void tell_level(const UiMessage* message)
{
    char text[300];
    int points = message->field_C;

    if (points > 0) {
        SDL_snprintf(text, sizeof(text), "Level %d! %d %s to spend: Select, Character", message->field_8, points,
            points == 1 ? "point" : "points");
    } else {
        SDL_snprintf(text, sizeof(text), "Level %d! %s", message->field_8, message->str != NULL ? message->str : "");
    }

    flip_log_message(text);
    flip_notice_add_important(flip_color_good, text);
}

// With fast frames, the next step waits for the first frame after its time, and never
// comes in the same one.
static int with_fast_frames(int delay)
{
    return SDL_max((delay + FAST_FRAME_MS - 1) / FAST_FRAME_MS, 1) * FAST_FRAME_MS;
}

float flip_real_delay(int milliseconds, float frame_ms)
{
    float waits = frame_ms > 0.0f ? SDL_ceilf((float)milliseconds / frame_ms) * frame_ms : 0.0f;
    bool is_late = waits > (float)(milliseconds + LATE_MS);

    return waits > 0.0f && !is_late ? waits : (float)with_fast_frames(milliseconds);
}

bool flip_catches_up(const DateTime* due, int* delay)
{
    DateTime late = *due;
    DateTime longest = *due;
    DateTime now = timeevent_current_anim_datetime();

    if (!enabled) {
        return false;
    }

    datetime_add_milliseconds(&late, ANIM_CLOCK * LATE_MS);
    datetime_add_milliseconds(&longest, ANIM_CLOCK * LONGEST_DELAY_MS);
    if (datetime_compare(&late, &now) >= 0 || datetime_compare(&longest, &now) < 0) {
        return false;
    }

    *delay = with_fast_frames(*delay);
    return true;
}

void flip_message(const UiMessage* message)
{
    if (enabled && message != NULL && message->type == UI_MSG_TYPE_LEVEL) {
        tell_level(message);
        return;
    }

    // The other types are descriptions for the original's bar.
    if (!enabled
        || message == NULL
        || message->type > UI_MSG_TYPE_FEEDBACK
        || message->str == NULL
        || message->str[0] == '\0') {
        return;
    }

    flip_log_message(message->str);
    if (!shows_notices()) {
        return;
    }

    flip_notice_add(message_color(message->type), message->str);
}

void flip_message_str(char* str)
{
    UiMessage message = { 0 };

    message.type = UI_MSG_TYPE_FEEDBACK;
    message.str = str;
    flip_message(&message);
}
