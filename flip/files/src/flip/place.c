#include "flip/place.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "flip/autosave.h"
#include "flip/flip.h"
#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/opening.h"
#include "flip/paint.h"
#include "flip/pointer.h"
#include "flip/since.h"
#include "flip/view.h"
#include "game/ai.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/gamelib.h"
#include "game/map.h"
#include "game/object.h"
#include "game/obj_pool.h"
#include "game/player.h"
#include "game/reaction.h"
#include "game/save_transaction.h"
#include "game/teleport.h"
#include "game/timeevent.h"
#include "ui/dialog_ui.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/mainmenu_ui.h"
#include "ui/slide_ui.h"
#include "ui/sleep_ui.h"
#include "ui/wmap_rnd.h"
#include "ui/wmap_ui.h"

// Not Slot*: neither save list, Continue nor quick-load sees it. The label
// itself is the ticket, so the same transaction replaces both or neither.
#define SLOT "FlipHere"
#define READY "save\\" SLOT "Resume.gsi"
#define LOADING "save\\" SLOT "Loading.gsi"
#define USED "save\\" SLOT "Used.gsi"
#define ROUND "save\\Current\\flip-turn.bin"
#define EXCHANGE "save\\Current\\flip-talk.bin"
#define UNSAVED "save\\Current\\flip-unsaved.bin"
#define POWER "/tmp/save_poweroff.lock/pid"
// Leave the rest of spruce's 2 s for the card. Bound simulation time too:
// an unconscious player could otherwise miss minutes of a fight on a fast CPU.
#define WAIT_MS 1200
#define MAX_TURN_FRAMES 600
#define CHECKPOINT_MS (10 * 60 * 1000)

static bool pending;
static bool arriving;
static bool loaded_by_player;
static bool loading;
static bool saving;
static bool finishing_turn;
static bool in_game;
static bool lost;
static enum { NO_TICKET, TICKET_READY, TICKET_RENAMED } ticket;
static Uint64 next_checkpoint;

// The shutdown script creates the lock even when waking to power down
// after a lid timeout. Arcanum isn't on its SIGTERM list. A dead owner's
// lock doesn't count, nor does merely closing the lid.
bool flip_powering_off(void)
{
    if (!flip_enabled()) return false;
    int pid = 0;
    FILE* file = fopen(POWER, "r");
    if (!file) return false;
    if (fscanf(file, "%d", &pid) != 1) pid = 0;
    fclose(file);
    return pid > 0 && (kill(pid, 0) == 0 || errno == EPERM);
}

// Retry a failed rename, or just its flush if the name already changed.
static bool retire(const char* to)
{
    if (ticket == TICKET_READY) {
        if (tig_file_rename(READY, to) != 0) {
            tig_debug_printf("Flip: couldn't retire %s as %s\n", READY, to);
            return false;
        }
        ticket = TICKET_RENAMED;
    }
    if (ticket == TICKET_RENAMED && !save_transaction_sync_directory()) return false;
    ticket = NO_TICKET;
    return true;
}

// Keep the fallback until everything that can fail is on the card, but never
// publish a newer player save until startup can no longer pick the old
// checkpoint instead.
bool flip_place_before_commit(void)
{
    return saving || retire(USED);
}

void flip_place_lost(bool now)
{
    lost = now && flip_powering_off();
}

void flip_place_forget(void)
{
    if (!lost) retire(USED);
    loaded_by_player = false;
    in_game = false;
    next_checkpoint = 0;
}

bool flip_place_is_name(const char* name)
{
    return SDL_strcmp(name, SLOT) == 0;
}

bool flip_place_pending(bool other_game)
{
    if (!flip_enabled() || gamelib_slot_recovery_blocked_get() || !tig_file_exists(READY, NULL)) return false;
    // A torn FAT rename can leave both names. Never retry an attempted load.
    if (other_game || tig_file_exists(LOADING, NULL) || tig_file_exists(USED, NULL)) {
        ticket = TICKET_READY;
        retire(USED);
        return false;
    }
    pending = true;
    return true;
}

void flip_place_load(GameSaveInfo* info, bool (*load)(const char*))
{
    if (!pending) return;
    pending = false;
    // Persist the attempt before even decoding the thumbnail. Keep all four
    // files if this launch crashes or never makes it back to the world.
    ticket = TICKET_READY;
    if (retire(LOADING)) {
        info->thumbnail_video_buffer = NULL;
        loading = true;
        arriving = gamelib_saveinfo_load(SLOT "Loading", info) && load(SLOT);
        loading = false;
        gamelib_saveinfo_exit(info);
        info->thumbnail_video_buffer = NULL;
    }
    if (!arriving) tig_debug_printf("Flip: resume failed, leaving the save for inspection\n");
}

bool flip_place_loading(void)
{
    return pending || loading;
}

bool flip_place_finishing_turn(void)
{
    return finishing_turn;
}

// CE reconstructs initiative on load. That resets the round to 1 and can
// skip enemies put behind us in the opening, or let someone act twice.
// Remember just the unplayed tail, starting with the player. Anyone not
// on it waits for the next round's normal sort.
bool flip_place_write_round(ObjectNode* current)
{
    if (!saving) return true;
    TigFile* file = tig_file_fopen(ROUND, "wb");
    if (!file) return false;
    int round = combat_turn_based_turn_get();
    bool ok = tig_file_fwrite(&round, sizeof(round), 1, file) == 1;
    while (current && ok) {
        if (current->obj && obj_handle_is_valid(current->obj)) {
            ObjectID id = obj_get_id(current->obj);
            ok = tig_file_fwrite(&id, sizeof(id), 1, file) == 1;
        }
        current = current->next;
    }
    return tig_file_fclose(file) == 0 && ok;
}

static bool still_here(int64_t obj, ObjectID id)
{
    // The pool is rebuilt for this map. Static IDs additionally name it.
    return obj != OBJ_HANDLE_NULL && obj_handle_is_valid(obj)
        && (id.type != OID_TYPE_P || id.d.p.map == map_current_map())
        && obj_type_is_critter(obj_field_int32_get(obj, OBJ_F_TYPE))
        && !(obj_field_int32_get(obj, OBJ_F_FLAGS) & (OF_DESTROYED | OF_EXTINCT | OF_OFF))
        && !critter_is_dead(obj);
}

bool flip_place_read_round(ObjectNode** head, int* round)
{
    TigFile* file = tig_file_fopen(ROUND, "rb");
    if (!file) return false;
    int bytes = tig_file_filelength(file) - (int)sizeof(*round);
    bool ok = bytes > 0 && bytes % sizeof(ObjectID) == 0
        && tig_file_fread(round, sizeof(*round), 1, file) == 1 && *round > 0;
    ObjectNode* remaining = NULL;
    ObjectNode** tail = &remaining;
    ObjectID id;
    while (ok && tig_file_fread(&id, sizeof(id), 1, file) == 1) {
        bytes -= sizeof(id);
        if (id.type != OID_TYPE_GUID && id.type != OID_TYPE_P) continue;
        int64_t obj = obj_pool_perm_lookup(id);
        if (!still_here(obj, id)) continue;
        ObjectNode* node = remaining;
        while (node && node->obj != obj) node = node->next;
        if (node) continue;
        // Moving one tile can leave a participant outside the new
        // perception rectangle. Their turn is still due.
        *tail = object_node_create();
        (*tail)->obj = obj;
        tail = &(*tail)->next;
        *tail = NULL;
    }
    tig_file_fclose(file);
    tig_file_remove(ROUND);
    while (*head) {
        ObjectNode* node = *head;
        *head = node->next;
        object_node_destroy(node);
    }
    *head = remaining;
    return ok && bytes == 0 && remaining && remaining->obj == player_get_local_pc_obj();
}

// A dialogue is a suspended script, not just a window. Even rebuilding
// the same line can repeat a reward or offer different choices. Pack the
// exchange inside the private archive, with no handles or live pointers.
typedef struct Exchange {
    int script_line;
    DialogState state;
    char actions[5][1000];
} Exchange;

static Exchange exchange;
static int return_line;
static bool restoring;

bool flip_place_dialog(DialogState* state, int script_line)
{
    if (!flip_enabled()) return false;
    return_line = script_line;
    if (!restoring) return false;
    exchange.state.dlg = state->dlg;
    exchange.state.pc_obj = state->pc_obj;
    exchange.state.npc_obj = state->npc_obj;
    *state = exchange.state;
    for (int i = 0; i < state->num_options; i++) {
        state->actions[i] = exchange.actions[i][0] ? exchange.actions[i] : NULL;
    }
    return true;
}

static bool write_exchange(const DialogState* state)
{
    // On a second shutdown during the same reply, actions can still point
    // into the previous exchange.
    Exchange copy = { .script_line = return_line, .state = *state };
    object_locator_init(state->npc_obj, &copy.state.field_40);
    copy.state.pc_obj = copy.state.npc_obj = OBJ_HANDLE_NULL;
    copy.state.dlg = 0;
    memset(copy.state.actions, 0, sizeof(copy.state.actions));
    for (int i = 0; i < state->num_options; i++) {
        if (state->actions[i] != NULL
            && SDL_strlcpy(copy.actions[i], state->actions[i], sizeof(copy.actions[i])) >= sizeof(copy.actions[i])) return false;
    }
    TigFile* file = tig_file_fopen(EXCHANGE, "wb");
    if (!file) return false;
    bool ok = tig_file_fwrite(&copy, sizeof(copy), 1, file) == 1;
    return tig_file_fclose(file) == 0 && ok;
}

static bool restore_exchange(int64_t pc)
{
    if (!tig_file_exists(EXCHANGE, NULL)) return true;
    TigFile* file = tig_file_fopen(EXCHANGE, "rb");
    if (!file) return false;
    bool ok = tig_file_fread(&exchange, sizeof(exchange), 1, file) == 1;
    tig_file_fclose(file);
    tig_file_remove(EXCHANGE);
    DialogState* state = &exchange.state;
    int64_t npc;
    if (!ok || !object_locator_resolve(&npc, &state->field_40) || npc == OBJ_HANDLE_NULL) return false;
    if (state->num_options < 1 || state->num_options > 5 || state->status != DIALOG_STATUS_CONTINUE) goto failed;
    state->reply[sizeof(state->reply) - 1] = 0;
    for (int i = 0; i < state->num_options; i++) {
        state->options[i][sizeof(state->options[i]) - 1] = 0;
        exchange.actions[i][sizeof(exchange.actions[i]) - 1] = 0;
    }
    restoring = true;
    dialog_ui_start_dialog(pc, npc, state->script_num, exchange.script_line, state->num);
    restoring = false;
    if (dialog_ui_is_local_pc_in_dialog()) return true;
failed:
    // Release our saved conversation without running a script response.
    if (reaction_current_pc_get(npc) == pc) reaction_current_reset(npc, pc);
    return false;
}

// What the player hasn't saved is still unsaved when they come back. A file of its own,
// so that without it one still comes back, only less well informed.
typedef struct Unsaved {
    FlipSince since;
    int first_talk;
} Unsaved;

static void write_unsaved(void)
{
    Unsaved unsaved = { flip_since_get(), flip_autosave_first_talk() };
    TigFile* file = tig_file_fopen(UNSAVED, "wb");

    if (file == NULL) {
        return;
    }

    tig_file_fwrite(&unsaved, sizeof(unsaved), 1, file);
    tig_file_fclose(file);
}

static void read_unsaved(void)
{
    Unsaved unsaved;
    TigFile* file = tig_file_fopen(UNSAVED, "rb");
    bool ok;

    if (file == NULL) {
        return;
    }

    ok = tig_file_fread(&unsaved, sizeof(unsaved), 1, file) == 1;
    tig_file_fclose(file);
    tig_file_remove(UNSAVED);
    if (ok) {
        flip_since_set(&(unsaved.since));
        flip_autosave_set_first_talk((FlipFirstTalk)unsaved.first_talk);
    }
}

static bool in_danger(int64_t pc)
{
    if (combat_turn_based_is_active()) return false;
    if (combat_critter_is_combat_mode_active(pc)) return true;
    // Someone may already be attacking before the player draws a weapon.
    ObjectList nearby;
    bool fighting = false;
    object_list_vicinity(pc, OBJ_TM_NPC, &nearby);
    for (ObjectNode* node = nearby.head; node; node = node->next) {
        if (ai_is_fighting(node->obj)) {
            fighting = true;
            break;
        }
    }
    object_list_destroy(&nearby);
    return fighting;
}

static const FlipLayer ready_layer;

static bool press(FlipButton button)
{
    if (button == FLIP_A) {
        flip_layer_close(&ready_layer);
        // It's an old fight, which needn't wait for the player once more.
        flip_opening_is_known();
    }
    return true;
}

static void draw(void)
{
    SDL_Rect panel = { 200, 350, 240, 60 };
    int width = flip_hint_width(FLIP_TEXT_READ, FLIP_A, "Continue");
    flip_panel(&panel);
    flip_hint((FLIP_SCREEN_WIDTH - width) / 2, panel.y + 16, FLIP_TEXT_READ, FLIP_A, "Continue");
}

static const FlipLayer ready_layer = {
    .name = "resume",
    .still = FLIP_STILL_ALWAYS,
    .press = press,
    .draw = draw,
};

static void arrive(int64_t pc)
{
    arriving = false;
    read_unsaved();
    bool conversation_ok = restore_exchange(pc);
    if (in_danger(pc)) flip_layer_open(&ready_layer);
    if (!conversation_ok) {
        tig_debug_printf("Flip: couldn't restore the conversation, keeping the attempted save\n");
        flip_notice_add(flip_color_fair, "Couldn't reopen the conversation.");
        return;
    }
    if (tig_file_rename(LOADING, USED) != 0 || !save_transaction_sync_directory()) {
        tig_debug_printf("Flip: couldn't mark the attempted save used\n");
    }
    flip_notice_add(flip_color_good, "Welcome back.");
    tig_debug_printf("Flip: resumed your place\n");
}

void flip_place_loaded_by_player(void)
{
    loaded_by_player = true;
}

// A save remembers whether fights were in turns then. But the player has chosen
// that in the options, which belong to no save. The engine refuses while the hero is in
// the middle of something, so it's tried until it works.
static void follow_fight_option(void)
{
    loaded_by_player = !combat_turn_based_set(settings_get_value(&settings, TURN_BASED_KEY));
}

static void save_place(void)
{
    Uint64 start = SDL_GetTicks();
    const DialogState* dialog = dialog_ui_local_state();
    saving = true;
    write_unsaved();
    bool ok = (!dialog || write_exchange(dialog)) && gamelib_save(SLOT, "Resume");
    saving = false;
    if (combat_turn_based_is_active()) tig_file_remove(ROUND);
    if (dialog) tig_file_remove(EXCHANGE);
    tig_file_remove(UNSAVED);
    if (ok) ticket = TICKET_READY;

    // The engine only writes these when it's quit. Last, because they matter less.
    flip_options_save();

    tig_debug_printf("Flip: %s your place in %u ms, at %u\n",
        ok ? "kept" : "couldn't keep", (unsigned)(SDL_GetTicks() - start),
        timeevent_current_datetime().milliseconds);
}

void flip_place_modal(void)
{
    TigWindowModalDialogInfo info;
    tig_window_handle_t window;
    if (!in_game) return;
    // Get back to a frame boundary. Never answer an encounter question:
    // even No would choose a fight on the player's behalf.
    if (tig_window_modal_dialog_get(&info, &window)) {
        if (!wmap_rnd_asking() && flip_powering_off()) {
            tig_window_modal_dialog_answer(TIG_WINDOW_MODAL_DIALOG_CHOICE_CANCEL);
        }
    } else if (slide_ui_is_active() && flip_powering_off()) {
        flip_key(SDL_SCANCODE_ESCAPE);
    }
}

static bool safe_turn(int64_t pc)
{
    // Same restriction as F7. CE rebuilds the turn list on load and
    // interrupts goals: don't interrupt an attack after it has spent AP.
    return !combat_turn_based_is_active()
        || (combat_turn_based_whos_turn_get() == pc && anim_ready_to_end_turn(pc));
}

static void close_windows(void)
{
    if (inven_ui_drag_item_obj_get() != OBJ_HANDLE_NULL) inven_ui_drop_dragged_item();
    // Stop travel normally: puts the party back on the map at the current
    // waypoint via a pending teleport. Sleep keeps only completed hours.
    if (wmap_ui_is_created()) wmap_ui_close();
    if (sleep_ui_is_active()) sleep_ui_close();
    if (inven_ui_is_created()) inven_ui_destroy();
    while (intgame_mode_get() != INTGAME_MODE_MAIN && !dialog_ui_is_local_pc_in_dialog()) {
        IntgameMode mode = intgame_mode_get();
        if (!intgame_mode_set(INTGAME_MODE_MAIN) || intgame_mode_get() == mode) break;
    }
}

bool flip_place_is_quiet(int64_t pc)
{
    return !teleport_is_pending() && intgame_mode_get() == INTGAME_MODE_MAIN
        && !combat_turn_based_is_active() && anim_ready_to_end_turn(pc) && !in_danger(pc);
}

// Only when the player has already paused. Never interrupt walking,
// dialogue or a fight for a timer, and don't write on every menu tap.
static void checkpoint(int64_t pc)
{
    if (SDL_GetTicks() < next_checkpoint
        || mainmenu_ui_window_type_get() != MM_WINDOW_MAINMENU_IN_PLAY
        || !flip_place_is_quiet(pc)) return;

    next_checkpoint = SDL_GetTicks() + CHECKPOINT_MS;
    save_place();
}

void flip_place_play_frame(void)
{
    finishing_turn = true;
    gamelib_ping();
    finishing_turn = false;
}

// Finish ordinary simulation frames, not a forced end-turn or a save
// inside the AI. Stop before advancing even one frame of the next decision.
// False if there's no longer a game to save, or it needs more frames than
// the shutdown can wait for.
static bool finish_turn(int64_t pc, Uint64 deadline)
{
    for (int frame = 0; frame < MAX_TURN_FRAMES; frame++) {
        if (safe_turn(pc) || teleport_is_pending() || SDL_GetTicks() >= deadline) return true;

        flip_place_play_frame();

        // The main loop takes them to the title.
        if (teleport_has_lost_pc()) return false;
        if (player_get_local_pc_obj() != pc || critter_is_dead(pc)) {
            flip_place_forget();
            return false;
        }
    }
    return safe_turn(pc);
}

void flip_place_tick(bool menu)
{
    static Uint64 deadline;
    static bool was_menu;
    if (!flip_enabled() || (menu && !in_game)) return;

    int64_t pc = player_get_local_pc_obj();
    if (pc == OBJ_HANDLE_NULL || !map_is_valid() || gamelib_in_load() || gamelib_in_save()) return;
    if (critter_is_dead(pc)) {
        flip_place_forget();
        return;
    }

    in_game = true;
    if (arriving) arrive(pc);
    if (loaded_by_player) follow_fight_option();
    bool entered_menu = menu && !was_menu;
    was_menu = menu;

    if (!flip_powering_off()) {
        deadline = 0;
        if (entered_menu) checkpoint(pc);
        if (!menu) flip_autosave_tick(pc);
        return;
    }

    if (!deadline) {
        deadline = SDL_GetTicks() + WAIT_MS;
        tig_debug_printf("Flip: power off, mode %d, %s\n", intgame_mode_get(),
            safe_turn(pc) ? "between actions" : "waiting for the player's turn");
    }
    if (menu && !safe_turn(pc)) {
        mainmenu_ui_dismiss();
        return;
    }

    bool in_time = finish_turn(pc, deadline);
    if (!in_game || teleport_has_lost_pc()) return;

    // Closing the map or a window can itself start a journey or an action.
    bool safe = !teleport_is_pending() && safe_turn(pc);
    if (safe) {
        close_windows();
        safe = !teleport_is_pending() && safe_turn(pc) && !critter_is_dead(pc);
    }

    if (safe) {
        save_place();
    } else if (in_time && SDL_GetTicks() < deadline) {
        return; // Try again next frame.
    } else {
        tig_debug_printf("Flip: out of time, retaining the last save\n");
    }

    // Don't return to play, or tell the launcher the player deliberately
    // quit. If shutdown is cancelled, the snapshot no longer represents now.
    while (flip_powering_off()) SDL_Delay(50);
    retire(USED); // A cancelled shutdown still has a game, even in the menu.
    deadline = 0;
}
