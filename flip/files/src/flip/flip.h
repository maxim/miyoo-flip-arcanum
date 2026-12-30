#ifndef ARCANUM_FLIP_FLIP_H_
#define ARCANUM_FLIP_FLIP_H_

#include <stdbool.h>

#include <tig/tig.h>

#include "flip/place.h"
#include "game/obj.h"
#include "game/timeevent.h"
#include "game/ui.h"

struct AnimRunInfo;

// Our layer for the Miyoo Flip, as the rest of the engine sees it. It includes
// this header and nothing else from here.
//
// Everything is off unless ARC_FLIP_PAD is set in the environment. Then every
// function below does nothing, and the engine plays as it does on a PC.

// Switches the layer on, if it's asked for. Call it before `tig_init`.
void flip_init(void);

bool flip_enabled(void);

// Writes the quick save: the engine's own for its own key, and for ours the one whose
// turn it is. Says so if that fails.
#define FLIP_KEY_QUICK_SAVE SDL_SCANCODE_F13
bool flip_quick_save_run(SDL_Scancode key);

// Writes the options now, if any has changed.
void flip_options_save(void);

// For play-tests that look at the saves: only what they save themselves.
void flip_autosave_disable(void);

// Tells the layer which window holds the world.
void flip_set_world_window(tig_window_handle_t window_handle);

// Another game starts or is loaded: closes our panels and forgets the old one.
void flip_reset(void);

// Ends the program, once the engine has closed everything.
void flip_leave(int exit_code);

// Scrolls the world while the pointer is pushed against the edge of what the
// screen shows. Returns false if the engine should do it its own way.
bool flip_scroll_at_edges(void);

// The hero runs in turns, because a step then costs half as much.
bool flip_runs_in_turns(int64_t obj);

// Whether they may step on this tile though they know of a trap there: the hero
// does, on purpose.
bool flip_crosses_trap(int64_t obj, int64_t loc);

// How long the next picture of this animation should take. The others' turns go by faster,
// and some of the hero's own steps.
int flip_pace(const struct AnimRunInfo* run_info, int milliseconds);

// Whether the engine shall play no footsteps for them, as we do: our picture of the hero
// puts its feet down at other times.
bool flip_walks_unheard(int64_t obj);

// A step or a part of a blow was due then, and is done only now, as frames take a
// while. If that's more than an ordinary frame, the next one counts from `due` and not
// from now, and `delay` becomes what it is with fast frames. So everybody is as fast as
// with those, and no faster.
bool flip_catches_up(const DateTime* due, int* delay);

// How long a picture that should take so many milliseconds really takes on average, with
// frames as long as this: until the next frame, or it catches up.
float flip_real_delay(int milliseconds, float frame_ms);

// Around the engine's drawing: whoever the camera follows glides, instead of
// jumping several pixels at a time.
void flip_before_draw(void);
void flip_after_draw(void);

// Who or what gets a ring on the ground, and in which color, counted from 0. False
// after the last.
bool flip_mark(int index, int64_t* obj, tig_color_t* color);

// How far from its own tile, in pixels. A door would cover its ring there.
SDL_Point flip_mark_shift(int64_t obj);

// Who is hidden behind something and has to shine through it, counted from 0.
// OBJ_HANDLE_NULL after the last.
int64_t flip_shines_through(int index);

// For the fight log: somebody attacks, hits or misses (or hits themselves), casts
// something, or dies, this is what it did, and a word that floats over someone's head.
void flip_log_attack(int64_t source, int64_t target, int64_t weapon, int hit_loc);
void flip_log_outcome(int64_t target, bool hits);
void flip_log_spell(int64_t source, int64_t target, int spell);
void flip_log_death(int64_t obj);
void flip_log_damage(int64_t target, int damage, int fatigue);
void flip_log_float(int64_t obj, const char* text);

// The original shows this message in its bar at the bottom. Without that bar,
// we show it. Both do nothing while it's there.
void flip_message(const UiMessage* message);
void flip_message_str(char* str);

// Something the original only lit up a button for: a quest goes on, a place is
// on the map, somebody dies.
void flip_news_quest(int64_t pc_obj, int quest, int old_state, int state);
void flip_news_place(int area);
void flip_news_death(int64_t victim_obj);

// Somebody starts to talk with the hero, and their first words may already come
// with a gift.
void flip_news_talk_begins(void);

// Scripts and conversations can award a fate point without showing a message.
void flip_news_fate_point(int64_t pc_obj);

// This was built from a schematic, so many at once. It isn't in anyone's pack yet.
void flip_news_built(int64_t builder_obj, int64_t item_obj, int count);

// Somebody has picked this up, or taken it from a body or a chest. Only something to
// read is told, because it ends up at the end of the pack.
void flip_news_taken(int64_t owner_obj, int64_t item_obj);

// They couldn't carry what they were given.
void flip_news_left(int64_t owner_obj, int64_t item_obj);

// The game asks "how many", about something new.
void flip_quantity_asked(void);

// The hero is dead, and the menu comes next.
void flip_menu_after_death(void);

// The game was saved or loaded under this name.
void flip_since_saved(const char* name);
void flip_since_loaded(const char* name);

// Around the question whether to leave the game: says how long ago the last save
// was, unless there's no game to lose.
void flip_question_quit(bool asks, bool in_game);

// Whether there's nothing to take out of this. Then it says so instead of opening
// a window, except that the same chest opens the second time, to put things in.
bool flip_loot_is_pointless(int64_t target_obj);

// What L2 does travels with the saved game, in a file of its own, so that saves
// from before still load. Around the interface's own part of the save.
void flip_actions_save(void);
void flip_actions_load(void);

// The text over someone's head, by its place in the engine's list. We draw it
// ourselves, and leave it up for as long as it takes to read.
void flip_speech_show(int slot, int64_t obj, int type, const char* text);
void flip_speech_hide(int slot);
int flip_speech_duration(int slot, int duration);

// The words of a film, or of the voice over a slide (subtitles.h). Open them before it
// starts, for the voice with this number, say how far it is, and close them at the end.
// Opening returns false if there's nothing to show, also while the player has them off.
#define SUBTITLES_KEY "subtitles"
bool flip_subtitles_exist(void);
bool flip_subtitles_open(const char* media_path, int voice);
void flip_subtitles_show(int ms);
void flip_subtitles_close(void);

// A number or a word that floats over someone's head, which the engine draws: how far
// to move the box it rises in, so that it stays on the screen. `width` is the text's.
SDL_Point flip_float_shift(int64_t obj, const TigRect* box, int width);

// The hero got or lost this item, which may only be moving from the pack to the
// hand. Losing it clears its hotkeys.
void flip_favorites_item_moved(int64_t item, bool removed);

// In a conversation, someone has said something new, or the character has
// answered with this.
void flip_conversation_changed(void);
void flip_conversation_answered(const char* text);

// Play-test fast mode: skip the two intro movies on -newgame (no-op unless
// ARC_FLIP_PROBE and ARC_FLIP_FAST are both set).
void flip_probe_note_newgame(void);
bool flip_probe_skip_intro(void);

#endif /* ARCANUM_FLIP_FLIP_H_ */
