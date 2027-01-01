#ifndef ARCANUM_FLIP_PLACE_H_
#define ARCANUM_FLIP_PLACE_H_

#include <stdbool.h>
#include <stdint.h>

struct DialogState;
struct GameSaveInfo;
struct ObjectNode;

// Once on startup, then in the menu's normal load path.
bool flip_place_pending(bool other_game);
void flip_place_load(struct GameSaveInfo* info, bool (*load)(const char* name));

// Only between frames, never inside an event, script or transition.
void flip_place_tick(bool menu);
void flip_place_forget(void);
// The game goes back to the title because the next map couldn't be read, from `true` to
// `false`. During a shutdown, the place kept at the last pause is then all there is.
void flip_place_lost(bool lost);

// The player has loaded one of their own saves, and doesn't come back to their place.
void flip_place_loaded_by_player(void);

// Whether nothing is going on that a save would interrupt: no walk, talk, fight or
// open window.
bool flip_place_is_quiet(int64_t pc);

// Whether a save under this name is ours, not one from the menu.
bool flip_place_is_name(const char* name);
bool flip_place_before_commit(void);

// The engine knows the turn order but a normal save only records whose turn it is.
bool flip_place_write_round(struct ObjectNode* current);
bool flip_place_read_round(struct ObjectNode** head, int* round);
bool flip_place_loading(void);
bool flip_place_finishing_turn(void);

// Lets the game go on for one frame of 16 ms at once, without a picture.
void flip_place_play_frame(void);

// The movie and question loops don't come back for frames.
bool flip_powering_off(void);
void flip_place_modal(void);
bool flip_place_dialog(struct DialogState* state, int script_line);

#endif /* ARCANUM_FLIP_PLACE_H_ */
