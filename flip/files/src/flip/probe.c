#include "flip/probe.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "flip/autosave.h"
#include "flip/flip.h"
#include "flip/half.h"
#include "flip/journey.h"
#include "flip/layer.h"
#include "flip/notice.h"
#include "flip/panels.h"
#include "flip/pointer.h"
#include "flip/probe_clock.h"
#include "flip/probe_standing.h"
#include "flip/probe_turns.h"
#include "flip/probe_walk.h"
#include "flip/probe_world.h"
#include "flip/sampler.h"
#include "flip/since.h"
#include "flip/still.h"
#include "flip/speech.h"
#include "flip/view.h"
#include "flip/walk.h"
#include "game/ai.h"
#include "game/anim.h"
#include "game/anim_private.h"
#include "game/area.h"
#include "game/bless.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/curse.h"
#include "game/feature.h"
#include "game/gmovie.h"
#include "game/hrp.h"
#include "game/item.h"
#include "game/location.h"
#include "game/map.h"
#include "game/newspaper.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/player.h"
#include "game/proto.h"
#include "game/quest.h"
#include "game/reaction.h"
#include "game/reputation.h"
#include "game/rumor.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/tech.h"
#include "game/teleport.h"
#include "game/timeevent.h"
#include "ui/dialog_ui.h"
#include "ui/fate_ui.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/replay_ui.h"
#include "ui/slide_ui.h"
#include "ui/wmap_rnd.h"
#include "ui/written_ui.h"

static int pipe_fd = -1;
static int done_fd = -1;
static int frames;

// How much longer each frame takes, and one in so many: "slow".
#define HITCH_EVERY 40
static int slow_ms;
static int hitch_ms;

static char answer_path[256];
static char partial_path[256];

static bool start(void)
{
    static bool tried;
    const char* folder;
    char path[256];

    if (tried) {
        return pipe_fd >= 0;
    }

    tried = true;
    folder = SDL_getenv("ARC_FLIP_PROBE");
    if (folder == NULL) {
        return false;
    }

    snprintf(answer_path, sizeof(answer_path), "%s/answer", folder);
    snprintf(partial_path, sizeof(partial_path), "%s/answer.partial", folder);
    // Signals `ask` that the answer file is ready, so it doesn't poll with sleep.
    // Created before `ask` so any caller seeing `ask` can rely on `done` too.
    snprintf(path, sizeof(path), "%s/done", folder);
    if (mkfifo(path, 0600) == 0 || errno == EEXIST) {
        done_fd = open(path, O_RDWR | O_NONBLOCK);
    }

    snprintf(path, sizeof(path), "%s/ask", folder);
    if (mkfifo(path, 0600) != 0 && errno != EEXIST) {
        return false;
    }

    // Open for both, so it stays open when a test closes its end.
    pipe_fd = open(path, O_RDWR | O_NONBLOCK);
    return pipe_fd >= 0;
}

static void notify_done(void)
{
    if (done_fd >= 0) {
        ssize_t ignored = write(done_fd, "\n", 1);
        (void)ignored;
    }
}

static void write_ok_answer(void)
{
    FILE* stream = fopen(partial_path, "w");

    if (stream != NULL) {
        fprintf(stream, "ok\n");
        fclose(stream);
        rename(partial_path, answer_path);
    }
    notify_done();
}

static void write_state(FILE* stream)
{
    const FlipLayer* top = flip_layer_top();
    SDL_FPoint pointer = flip_pointer_position();
    char words[1000] = "";

    if (top->describe != NULL) {
        top->describe(words, sizeof(words));
    }

    fprintf(stream, "layer=%s ground=%s scene=%s mode=%d\n",
        top->name, flip_layer_ground()->name, flip_layer_scene()->name, intgame_mode_get());
    fprintf(stream, "view=%.0f,%.0f,%.0f,%.0f pointer=%.0f,%.0f%s\n",
        flip_view.x, flip_view.y, flip_view.w, flip_view.h,
        pointer.x, pointer.y, flip_pointer_is_shown() ? "" : " hidden");
    fprintf(stream, "frames=%d rows=%d stick=%.2f,%.2f right=%.2f,%.2f\n",
        frames, replay_ui_remaining(),
        flip_pad.left.x, flip_pad.left.y, flip_pad.right.x, flip_pad.right.y);
    fprintf(stream, "clock=%d ms=%u still=%d\n",
        timeevent_game_seconds_get(),
        timeevent_current_datetime().milliseconds,
        flip_is_still());
    fprintf(stream, "says %s\n", words);
}

static void ask_player(const char* text)
{
    TigWindowModalDialogInfo info = { 0 };
    TigWindowModalDialogChoice choice;

    info.type = TIG_WINDOW_MODAL_DIALOG_TYPE_OK_CANCEL;
    info.x = 237;
    info.y = 232;
    info.text = text;
    hrp_center(&(info.x), &(info.y));
    tig_window_modal_dialog(&info, &choice);
    tig_debug_printf("Flip: answered %s\n", choice == TIG_WINDOW_MODAL_DIALOG_CHOICE_OK ? "yes" : "no");
}

static void show_message(char* text)
{
    UiMessage message = { 0 };

    message.type = UI_MSG_TYPE_FEEDBACK;
    message.str = text;
    intgame_message_window_display_msg(&message);
}

// To a map's own starting point, or to a tile on it.
void flip_probe_travel(const char* text)
{
    TeleportData teleport = { 0 };
    int map;
    int64_t x;
    int64_t y;
    char dark[6] = "";
    int count = sscanf(text, "%d %" SCNd64 " %" SCNd64 " %5s", &map, &x, &y, dark);

    if (count < 1 || (count < 3 && !map_get_starting_location(map, &x, &y))) {
        tig_debug_printf("Flip: can't go to '%s'\n", text);
        return;
    }

    teleport.obj = player_get_local_pc_obj();
    teleport.map = map;
    teleport.loc = LOCATION_MAKE(x, y);
    if (strcmp(dark, "dark") == 0) {
        // As most journeys do it.
        teleport.flags = TELEPORT_FADE_OUT | TELEPORT_FADE_IN;
        teleport.fade_in.flags = FADE_IN;
    } else if (strcmp(dark, "power") == 0) {
        // As spruce announces it, before the next frame can take them there.
        mkdir("/tmp/save_poweroff.lock", 0777);
        FILE* file = fopen("/tmp/save_poweroff.lock/pid", "w");
        if (file) {
            fputs("1\n", file);
            fclose(file);
        }
    }
    teleport_do(&teleport);
}

// As "Walk there" on the map does.
static void journey_to(const char* text)
{
    int64_t x;
    int64_t y;

    if (sscanf(text, "%" SCNd64 " %" SCNd64, &x, &y) == 2) {
        flip_journey_start(LOCATION_MAKE(x, y));
    }
}

// `learn quest 1001 2`, for instance.
static void learn(const char* text)
{
    int64_t hero_obj = player_get_local_pc_obj();
    char what[20];
    int number;
    int more = 0;

    if (sscanf(text, "%19s %d %d", what, &number, &more) < 2) {
        return;
    }

    if (strcmp(what, "quest") == 0) {
        quest_state_set(hero_obj, number, more, OBJ_HANDLE_NULL);
    } else if (strcmp(what, "spell") == 0) {
        // Together with the wits for casting it.
        stat_base_set(hero_obj, STAT_INTELLIGENCE, 20);
        stat_base_set(hero_obj, STAT_WILLPOWER, 20);
        spell_add(hero_obj, number, true);
    } else if (strcmp(what, "rumor") == 0) {
        rumor_known_set(hero_obj, number);
    } else if (strcmp(what, "reputation") == 0) {
        reputation_add(hero_obj, number);
    } else if (strcmp(what, "blessing") == 0) {
        bless_add(hero_obj, number);
    } else if (strcmp(what, "curse") == 0) {
        curse_add(hero_obj, number);
    } else if (strcmp(what, "place") == 0) {
        area_set_known(hero_obj, number);
    } else if (strcmp(what, "discipline") == 0) {
        for (; more > 0; more--) {
            tech_degree_inc(hero_obj, number);
        }
    } else if (strcmp(what, "schematic") == 0) {
        obj_arrayfield_uint32_set(hero_obj, OBJ_F_PC_SCHEMATICS_FOUND_IDX,
            obj_arrayfield_length_get(hero_obj, OBJ_F_PC_SCHEMATICS_FOUND_IDX), number);
    }
}

// Calls this for everybody this many tiles around the hero.
#define NEAR 90

static void each_near(void (*visit)(int64_t npc_obj, void* context), void* context)
{
    int64_t location = obj_field_int64_get(player_get_local_pc_obj(), OBJ_F_LOCATION);
    LocRect around;
    ObjectList objects;
    ObjectNode* node;

    around.x1 = LOCATION_GET_X(location) - NEAR;
    around.y1 = LOCATION_GET_Y(location) - NEAR;
    around.x2 = LOCATION_GET_X(location) + NEAR;
    around.y2 = LOCATION_GET_Y(location) + NEAR;
    object_list_rect(&around, OBJ_TM_NPC, &objects);
    for (node = objects.head; node != NULL; node = node->next) {
        visit(node->obj, context);
    }
    object_list_destroy(&objects);
}

static void write_npc(int64_t npc_obj, void* context)
{
    int64_t location = obj_field_int64_get(npc_obj, OBJ_F_LOCATION);
    char name[200];

    object_examine(npc_obj, npc_obj, name);
    fprintf(context, "%" PRId64 " %" PRId64 " %s%s%s\n",
        LOCATION_GET_X(location),
        LOCATION_GET_Y(location),
        name,
        critter_is_dead(npc_obj) ? " (dead)" : "",
        critter_substitute_inventory_get(npc_obj) != OBJ_HANDLE_NULL ? " (sells)" : "");
}

// Who to open the inventory with, and how.
typedef struct Meeting {
    int mode;
    char name[100];
    int64_t npc_obj;
} Meeting;

static void find_npc(int64_t npc_obj, void* context)
{
    Meeting* meeting = context;
    char name[200];

    object_examine(npc_obj, npc_obj, name);
    if (strstr(name, meeting->name) != NULL) {
        meeting->npc_obj = npc_obj;
    }
}

static void meet(const char* text)
{
    Meeting meeting = { 0 };

    if (sscanf(text, "%d %99[^\n]", &(meeting.mode), meeting.name) == 2) {
        each_near(find_npc, &meeting);
        if (meeting.npc_obj != OBJ_HANDLE_NULL) {
            inven_ui_open(player_get_local_pc_obj(), meeting.npc_obj, meeting.mode);
        }
    }
}

static void find_talker(int64_t npc_obj, void* context)
{
    int64_t* talker_obj = context;
    int64_t hero_obj = player_get_local_pc_obj();

    if (critter_pc_leader_get(npc_obj) == OBJ_HANDLE_NULL
        && ai_can_speak(npc_obj, hero_obj, false) == AI_SPEAK_OK
        && (*talker_obj == OBJ_HANDLE_NULL || object_dist(hero_obj, npc_obj) < object_dist(hero_obj, *talker_obj))) {
        *talker_obj = npc_obj;
    }
}

static void start_dialog(const char* text)
{
    int64_t talker_obj = OBJ_HANDLE_NULL;
    int64_t gift_obj;
    int number;
    int line;
    int description = 0;

    each_near(find_talker, &talker_obj);
    if (sscanf(text, "%d %d %d", &number, &line, &description) < 2 || talker_obj == OBJ_HANDLE_NULL) {
        return;
    }

    if (description != 0
        && object_create(proto_get_by_description(description), obj_field_int64_get(talker_obj, OBJ_F_LOCATION), &gift_obj)) {
        item_transfer(gift_obj, talker_obj);
    }
    dialog_ui_start_dialog(player_get_local_pc_obj(), talker_obj, number, 0, line);
}

static void fill_purse(int quantity)
{
    int64_t npc_obj = inven_ui_target_obj_get();

    if (npc_obj != OBJ_HANDLE_NULL) {
        item_gold_transfer(npc_obj, OBJ_HANDLE_NULL, item_gold_get(npc_obj), OBJ_HANDLE_NULL);
        item_gold_transfer(OBJ_HANDLE_NULL, npc_obj, quantity, OBJ_HANDLE_NULL);
    }
}

static void wear_out(int damage)
{
    int64_t weapon_obj = item_wield_get(player_get_local_pc_obj(), ITEM_INV_LOC_WEAPON);

    if (weapon_obj != OBJ_HANDLE_NULL) {
        object_hp_damage_set(weapon_obj, damage);
    }
}

// As in a damaged save: the first remedy in the pack does something that isn't there.
static void spoil(int spell)
{
    int64_t item_obj = item_find_first_of_type(player_get_local_pc_obj(), OBJ_TYPE_FOOD);

    if (item_obj != OBJ_HANDLE_NULL) {
        obj_field_int32_set(item_obj, OBJ_F_ITEM_SPELL_1, spell);
    }
}

// The first follower goes to another map, and stays a follower.
static void send_follower_away(int map)
{
    TeleportData teleport = { 0 };
    ObjectList followers;
    int64_t follower = OBJ_HANDLE_NULL;
    int64_t x;
    int64_t y;

    object_list_followers(player_get_local_pc_obj(), &followers);
    if (followers.head != NULL) {
        follower = followers.head->obj;
    }
    object_list_destroy(&followers);

    if (follower == OBJ_HANDLE_NULL || !map_get_starting_location(map, &x, &y)) {
        return;
    }

    teleport.obj = follower;
    teleport.map = map;
    teleport.loc = LOCATION_MAKE(x, y);
    teleport_do(&teleport);
}

// A text of this many letters, with its length at the end.
static void write_long_text(char* text, size_t size, int letters)
{
    static const char words[] = "Some people never know when they have said enough, so they go on and on. ";
    int index;

    letters = SDL_clamp(letters, 0, (int)size - 1);
    for (index = 0; index < letters; index++) {
        text[index] = words[index % (int)(sizeof(words) - 1)];
    }
    text[letters] = '\0';

    if (letters > 8) {
        SDL_snprintf(text + letters - 6, 7, "%5d.", letters);
    }
}

static bool can_be_opened(int64_t obj, int mode)
{
    if (obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_CONTAINER) {
        return true;
    }

    return critter_is_dead(obj) == (mode == INVEN_UI_MODE_LOOT);
}

static int64_t find_nearest(unsigned int types, int mode)
{
    int64_t hero = player_get_local_pc_obj();
    int64_t here = obj_field_int64_get(hero, OBJ_F_LOCATION);
    int64_t nearest = OBJ_HANDLE_NULL;
    int64_t nearest_distance = 0;
    ObjectList objects;
    ObjectNode* node;

    object_list_vicinity(hero, types, &objects);
    for (node = objects.head; node != NULL; node = node->next) {
        int64_t distance = location_dist(here, obj_field_int64_get(node->obj, OBJ_F_LOCATION));

        if (can_be_opened(node->obj, mode)
            && (nearest == OBJ_HANDLE_NULL || distance < nearest_distance)) {
            nearest = node->obj;
            nearest_distance = distance;
        }
    }
    object_list_destroy(&objects);

    return nearest;
}

static void open_nearest(unsigned int types, int mode)
{
    int64_t nearest = find_nearest(types, mode);

    if (nearest != OBJ_HANDLE_NULL) {
        inven_ui_open(player_get_local_pc_obj(), nearest, mode);
    }
}

static void fill_pockets(char* text)
{
    int64_t person = find_nearest(OBJ_TM_NPC, INVEN_UI_MODE_STEAL);
    int kind = (int)strtol(text, &text, 10);
    int64_t item;

    if (person != OBJ_HANDLE_NULL
        && object_create(proto_get_by_description(kind), obj_field_int64_get(person, OBJ_F_LOCATION), &item)) {
        obj_field_int32_set(item, OBJ_F_AMMO_QUANTITY, SDL_atoi(text));
        item_transfer(item, person);
    }
}

// Makes the conversation as long as this: the letters of the speech, then those
// of each reply. The replies do what they did before.
static void talk_longer(char* text)
{
    DialogState* state = (DialogState*)dialog_ui_local_state();
    int index;

    if (state == NULL) {
        return;
    }

    write_long_text(state->reply, sizeof(state->reply), (int)strtol(text, &text, 10));

    state->num_options = 0;
    for (index = 0; index < 5 && *text != '\0'; index++) {
        write_long_text(state->options[index], sizeof(state->options[index]), (int)strtol(text, &text, 10));
        state->actions[index] = *text == 'c' ? "in1" : NULL;
        if (*text == 'w') {
            SDL_strlcpy(state->options[index], "[begin WorldMap]", sizeof(state->options[index]));
        }
        text += *text == 'c' || *text == 'w';
        intgame_dialog_set_option(index, state->options[index]);
        state->num_options++;
    }

    flip_conversation_changed();
}

// ----- What a test needs for the panels -----

static void for_each_item(void (*change)(int64_t item, int number), int number)
{
    int64_t* items;
    int count = item_list_get(player_get_local_pc_obj(), &items);
    int index;

    for (index = 0; index < count; index++) {
        change(items[index], number);
    }
    item_list_free(items);
}

static void identify(int64_t item, int number)
{
    (void)number;
    obj_field_int32_set(item, OBJ_F_ITEM_FLAGS, obj_field_int32_get(item, OBJ_F_ITEM_FLAGS) | OIF_IDENTIFIED);
}

static void set_charges(int64_t item, int number)
{
    if (obj_field_int32_get(item, OBJ_F_ITEM_SPELL_MANA_STORE) > 0) {
        obj_field_int32_set(item, OBJ_F_ITEM_SPELL_MANA_STORE, number);
    }
}

static void give_newspaper(int number)
{
    int64_t hero = player_get_local_pc_obj();

    item_transfer(newspaper_create(number, obj_field_int64_get(hero, OBJ_F_LOCATION)), hero);
}

// Uses up action points until only this many are left.
static void leave_points(int number)
{
    int64_t hero = player_get_local_pc_obj();

    if (combat_turn_based_is_active() && combat_turn_based_whos_turn_get() == hero) {
        combat_consume_action_points(hero, SDL_max(combat_action_points_get() - number, 0));
    }
}

static void have_everyone_talk(int most)
{
    static char line[] = "I say, did you see that? The whole thing just fell out of the sky!";
    ObjectList objects;
    ObjectNode* node;

    object_list_vicinity(player_get_local_pc_obj(), OBJ_TM_NPC | OBJ_TM_PC, &objects);
    for (node = objects.head; node != NULL && most > 0; node = node->next, most--) {
        dialog_ui_float_line(node->obj, OBJ_HANDLE_NULL, line, -1);
    }
    object_list_destroy(&objects);
}

static void write_place(FILE* stream)
{
    int64_t location = obj_field_int64_get(player_get_local_pc_obj(), OBJ_F_LOCATION);
    char* name = "";

    map_get_name(map_current_map(), &name);
    fprintf(stream, "map=%d %s at %" PRId64 " %" PRId64 "\n",
        map_current_map(), name, LOCATION_GET_X(location), LOCATION_GET_Y(location));
}

static char* after_word(char* line, const char* word)
{
    size_t length = strlen(word);

    if (strncmp(line, word, length) != 0) {
        return NULL;
    }

    return line[length] == ' ' ? line + length + 1 : line + length;
}

static int64_t companion(void)
{
    int64_t pc = player_get_local_pc_obj();
    return obj_arrayfield_length_get(pc, OBJ_F_CRITTER_FOLLOWER_IDX)
        ? obj_arrayfield_handle_get(pc, OBJ_F_CRITTER_FOLLOWER_IDX, 0) : OBJ_HANDLE_NULL;
}

static void write_pack(FILE* stream)
{
    int64_t pc = player_get_local_pc_obj();
    int count = obj_field_int32_get(pc, OBJ_F_CRITTER_INVENTORY_NUM);
    fprintf(stream, "count=%d dragging=%d\n", count, inven_ui_drag_item_obj_get() != OBJ_HANDLE_NULL);
    for (int i = 0; i < count; ++i) {
        int64_t obj = obj_arrayfield_handle_get(pc, OBJ_F_CRITTER_INVENTORY_LIST_IDX, i);
        char id[OID_STR_LEN + 1];
        objid_id_to_str(id, obj_get_id(obj));
        fprintf(stream, "%s at %d\n", id, item_inventory_location_get(obj));
    }
}

static void write_actors(FILE* stream)
{
    int64_t pc = player_get_local_pc_obj();
    int64_t companion_obj = companion();
    ObjectList nearby;
    int busy = 0;
    object_list_vicinity(pc, OBJ_TM_NPC, &nearby);
    for (ObjectNode* node = nearby.head; node; node = node->next) {
        if (reaction_current_pc_get(node->obj) == pc) busy++;
    }
    object_list_destroy(&nearby);
    fprintf(stream, "talking=%d knocked_out=%d\n", busy, critter_is_unconscious(pc));
    if (companion_obj != OBJ_HANDLE_NULL) {
        fprintf(stream, "follower distance=%d in_round=%d fleeing=%d\n",
            (int)location_dist(obj_field_int64_get(pc, OBJ_F_LOCATION), obj_field_int64_get(companion_obj, OBJ_F_LOCATION)),
            combat_turn_based_holds(companion_obj), (obj_field_int32_get(companion_obj, OBJ_F_CRITTER_FLAGS) & OCF_FLEEING) != 0);
    }
}

// The Flip is several times slower than any computer that plays the tests.
static void set_slowness(const char* text)
{
    slow_ms = 0;
    hitch_ms = 0;
    sscanf(text, "%d %d", &slow_ms, &hitch_ms);
    flip_probe_clock_set_slow(slow_ms, hitch_ms);
}

static void answer(char* line)
{
    FILE* stream = fopen(partial_path, "w");
    char* text;

    if (stream == NULL) {
        return;
    }

    if (after_word(line, "state") != NULL) {
        write_state(stream);
    } else if (after_word(line, "now") != NULL) {
        fprintf(stream, "%" PRIu64 "\n", flip_probe_clock_ms());
    } else if ((text = after_word(line, "rows")) != NULL) {
        // Before the answer, because then the test may write the next ones.
        fprintf(stream, "%s\n", replay_ui_load(text) ? "ok" : "can't");
    } else if (after_word(line, "pack") != NULL) {
        write_pack(stream);
    } else if (after_word(line, "actors") != NULL) {
        write_actors(stream);
    } else if (after_word(line, "party") != NULL) {
        int64_t pc = player_get_local_pc_obj();
        fprintf(stream, "hp=%d fatigue=%d gold=%d weight=%d followers=%d hour=%d off=%d\n",
            object_hp_current(pc), critter_fatigue_current(pc), item_gold_get(pc), item_total_weight(pc),
            obj_arrayfield_length_get(pc, OBJ_F_CRITTER_FOLLOWER_IDX), datetime_current_hour(),
            (obj_field_int32_get(pc, OBJ_F_FLAGS) & OF_OFF) != 0);
        fprintf(stream, "combat=%d turns=%d mine=%d round=%d ap=%d\n",
            combat_critter_is_combat_mode_active(pc), combat_turn_based_is_active(),
            combat_turn_based_whos_turn_get() == pc, combat_turn_based_turn_get(), combat_action_points_get());
    } else if (after_word(line, "place") != NULL) {
        write_place(stream);
    } else if (after_word(line, "near") != NULL) {
        each_near(write_npc, stream);
    } else if (after_word(line, "notices") != NULL) {
        flip_notice_write(stream);
    } else if (after_word(line, "bubbles") != NULL) {
        char text[2048];

        flip_speech_describe(text, sizeof(text));
        fprintf(stream, "%s", text);
    } else if (!flip_probe_world(line, stream) && !flip_probe_walk(line, stream) && !flip_probe_turns(line, stream) && !flip_probe_standing(line, stream)) {
        fprintf(stream, "ok\n");
    }

    // Renamed when it's complete, so the test never reads half of it.
    fclose(stream);
    rename(partial_path, answer_path);
    notify_done();

    if (after_word(line, "sampler") != NULL) {
        flip_layer_open(&flip_sampler_layer);
    } else if ((text = after_word(line, "question")) != NULL) {
        ask_player(text);
    } else if ((text = after_word(line, "message")) != NULL) {
        show_message(text);
    } else if ((text = after_word(line, "send-away")) != NULL) {
        send_follower_away(SDL_atoi(text));
    } else if ((text = after_word(line, "travel")) != NULL) {
        flip_probe_travel(text);
    } else if ((text = after_word(line, "go")) != NULL) {
        // Also from halfway to somewhere, on the same tile or the next one.
        flip_probe_travel(text);
        flip_half_forget();
        flip_walk_reset();
    } else if ((text = after_word(line, "journey")) != NULL) {
        journey_to(text);
    } else if (strcmp(line, "doom") == 0 && companion() != OBJ_HANDLE_NULL) {
        critter_kill(companion());
    } else if (strcmp(line, "leave") == 0 && companion() != OBJ_HANDLE_NULL) {
        critter_disband(companion(), true);
    } else if (strcmp(line, "vanish") == 0) {
        object_destroy(inven_ui_pending_item_obj_get());
    } else if ((text = after_word(line, "purse")) != NULL) {
        fill_purse(SDL_atoi(text));
    } else if ((text = after_word(line, "wear")) != NULL) {
        wear_out(SDL_atoi(text));
    } else if ((text = after_word(line, "meet")) != NULL) {
        meet(text);
    } else if ((text = after_word(line, "learn")) != NULL) {
        learn(text);
    } else if (after_word(line, "drag") != NULL) {
        inven_ui_begin_drag(item_wield_get(player_get_local_pc_obj(), ITEM_INV_LOC_WEAPON));
    } else if ((text = after_word(line, "since")) != NULL) {
        flip_since_pretend(SDL_atoi(text));
        flip_autosave_pretend(SDL_atoi(text));
    } else if ((text = after_word(line, "spoil")) != NULL) {
        spoil(SDL_atoi(text));
    } else if ((text = after_word(line, "experience")) != NULL) {
        critter_give_xp(player_get_local_pc_obj(), SDL_atoi(text));
    } else if ((text = after_word(line, "fate")) != NULL) {
        if (text[0] != '\0') {
            stat_base_set(player_get_local_pc_obj(), STAT_FATE_POINTS, SDL_atoi(text));
        }
        fate_ui_toggle(player_get_local_pc_obj());
    } else if ((text = after_word(line, "say")) != NULL) {
        dialog_ui_float_line(player_get_local_pc_obj(), OBJ_HANDLE_NULL, text, -1);
    } else if ((text = after_word(line, "talk")) != NULL) {
        talk_longer(text);
    } else if ((text = after_word(line, "dialog")) != NULL) {
        start_dialog(text);
    } else if (after_word(line, "actions") != NULL) {
        flip_actions_open();
    } else if (after_word(line, "quick-panels") != NULL) {
        flip_quick_panels_open();
    } else if (after_word(line, "quick-choose") != NULL) {
        flip_quick_action_choose();
    } else if (after_word(line, "quick") != NULL) {
        flip_quick_action();
    } else if (after_word(line, "missing-dialog") != NULL) {
        DialogState* state = (DialogState*)dialog_ui_local_state();
        if (state) state->script_num = 99999;
    } else if (after_word(line, "far-follower") != NULL && companion()) {
        int64_t loc = obj_field_int64_get(player_get_local_pc_obj(), OBJ_F_LOCATION);
        object_move_to(companion(), LOCATION_MAKE(LOCATION_GET_X(loc) + 11, LOCATION_GET_Y(loc)), 0, 0);
    } else if (after_word(line, "flee") != NULL && companion()) {
        int64_t ally = companion();
        obj_field_int32_set(ally, OBJ_F_CRITTER_FLAGS, obj_field_int32_get(ally, OBJ_F_CRITTER_FLAGS) & ~OCF_NO_FLEE);
        ai_flee(ally, player_get_local_pc_obj());
    } else if ((text = after_word(line, "encounter")) != NULL) {
        feature_override(FEATURE_ENCOUNTER_AWARENESS, true);
        wmap_rnd_force_encounter(atoi(text), -1);
    } else if (after_word(line, "shop") != NULL) {
        open_nearest(OBJ_TM_NPC, INVEN_UI_MODE_BARTER);
    } else if ((text = after_word(line, "movie")) != NULL) {
        int movie = (int)strtol(text, &text, 10);

        gmovie_play(movie > 0 ? movie : 1, 0, (int)strtol(text, NULL, 10));
    } else if (after_word(line, "loot") != NULL) {
        open_nearest(OBJ_TM_CONTAINER | OBJ_TM_NPC, INVEN_UI_MODE_LOOT);
    } else if (after_word(line, "steal") != NULL) {
        open_nearest(OBJ_TM_NPC, INVEN_UI_MODE_STEAL);
    } else if ((text = after_word(line, "read")) != NULL) {
        int number = (int)strtol(text, &text, 10);

        written_ui_start_type((WrittenType)number, (int)strtol(text, NULL, 10));
    } else if ((text = after_word(line, "pockets")) != NULL) {
        fill_pockets(text);
    } else if (after_word(line, "identify") != NULL) {
        for_each_item(identify, 0);
    } else if ((text = after_word(line, "charges")) != NULL) {
        for_each_item(set_charges, SDL_atoi(text));
    } else if ((text = after_word(line, "newspaper")) != NULL) {
        give_newspaper(SDL_atoi(text));
    } else if ((text = after_word(line, "points")) != NULL) {
        leave_points(SDL_atoi(text));
    } else if ((text = after_word(line, "chatter")) != NULL) {
        have_everyone_talk(SDL_atoi(text));
    } else if ((text = after_word(line, "freeze")) != NULL) {
        int ms = SDL_atoi(text);
        if (!flip_probe_clock_freeze(ms)) {
            SDL_Delay((Uint32)ms);
        }
    } else if ((text = after_word(line, "slow")) != NULL) {
        set_slowness(text);
    } else if ((text = after_word(line, "slides")) != NULL) {
        slide_ui_start(strcmp(text, "ending") == 0 ? SLIDE_UI_TYPE_END_GAME : SLIDE_UI_TYPE_CREDITS);
    }
}

static void be_slow(void)
{
    if (slow_ms > 0 && !flip_probe_clock_enabled()) {
        SDL_Delay((Uint32)(hitch_ms > 0 && frames % HITCH_EVERY == 0 ? hitch_ms : slow_ms));
    }
}

// The animation can finish before the test gets its next frame.
void flip_probe_quick_save(void)
{
    AnimID id;

    if (pipe_fd < 0) {
        return;
    }

    const char* goal = "idle";
    if (anim_is_busy(player_get_local_pc_obj(), &id)
        && id.slot_num >= 0 && id.slot_num < ANIM_RUN_INFO_COUNT) {
        goal = anim_goal_names[anim_run_info[id.slot_num].goals[0].type];
    }
    tig_debug_printf("Flip: quick save during %s\n", goal);
}

int flip_probe_fd(void)
{
    return pipe_fd;
}

void flip_probe_answer(void)
{
    char line[256];
    char* text;
    ssize_t length;
    bool interrupted;

    if (!start()) {
        return;
    }

    frames++;
    be_slow();
    flip_probe_watch();

    // The wait's final frame has now finished rendering and presenting.
    if (flip_probe_clock_take_finish()) {
        write_ok_answer();
        return;
    }

    interrupted = flip_probe_clock_interrupted();
    if (flip_probe_clock_is_waiting()) {
        flip_probe_clock_wait_done();
        return;
    }

    // One question at a time, always a whole line: `ask` waits for the answer.
    length = read(pipe_fd, line, sizeof(line) - 1);
    if (length <= 0) {
        // `ask` stops waiting when it sees a movie, but it can miss a short one.
        if (interrupted) {
            write_ok_answer();
        }
        return;
    }

    line[length] = '\0';
    line[strcspn(line, "\n")] = '\0';

    if ((text = after_word(line, "wait")) != NULL) {
        flip_probe_clock_begin_wait(SDL_atoi(text));
        flip_probe_clock_wait_done();
        return;
    }

    answer(line);
}
