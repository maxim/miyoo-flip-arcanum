#ifndef ARCANUM_FLIP_STEP_H_
#define ARCANUM_FLIP_STEP_H_

#include <stdbool.h>
#include <stdint.h>

struct AnimRunInfo;

// The hero's steps. We write the coming ones into the way the engine is walking
// already, instead of asking it for a new way after each step. That's because
// for a new way the engine
//  - walks one more tile in the old direction, if the last step ended a few
//    pixels too far, and waits a whole second if that tile was the target,
//  - and turns the hero on the spot first, which takes up to 130 ms.

// Whether the hero is walking to a tile.
bool flip_step_is_on(int64_t hero);

// The same for this very tile, and not on the way to something else.
bool flip_step_goes_to(int64_t hero, int64_t tile);

// The tile the hero is on, or is just stepping onto. A step is always finished,
// so any new way starts there.
int64_t flip_step_place(int64_t hero);

// Finishes the step the hero is in, and then goes this many tiles this way. To
// be called every frame. Gives the tile at the end, or 0 if the engine doesn't let
// the hero walk now.
int64_t flip_step_go(int64_t hero, int towards, int tiles, bool run);

typedef struct FlipStep {
    int towards;
    int64_t start;
    int64_t end;
    bool is_past_half;
} FlipStep;

// The step the hero is in the middle of. False if there's none, or if it can't be
// changed any more.
bool flip_step_get(int64_t hero, FlipStep* step);

// Turns around, and goes back to where the step began.
bool flip_step_turn_back(int64_t hero);

// Ends the step at once, on the tile where it began or the one where it ends,
// and faces the new way. The picture catches up with that little by little.
bool flip_step_cut(int64_t hero, int64_t tile, int towards);

// What the stick was pushed when the hero left a half or turned on the way back from one, and
// which way the picture went. The engine may go a third way.
typedef struct FlipDeparture {
    int64_t to;
    int pushed;
    int seen;
} FlipDeparture;

// Faces that way, and begins an ordinary walk of one step, by the same rules for running as
// above.
bool flip_step_set_out(int64_t hero, int64_t next, bool run, int pushed, int seen);

// That step, from now on until it ends, however it does. Then NULL, as for any other step.
const FlipDeparture* flip_step_departure(int64_t hero);

// Ends such a step, wherever it is, and puts the hero back on the tile they came from. False if
// somebody stands there by now.
bool flip_step_send_home(int64_t hero);

// Stops after the step the hero is in.
void flip_step_stop(int64_t hero);

// The engine says so before each step it begins, for whatever reason, and after each picture
// of one. Another game or place makes us forget what we've seen of them.
void flip_step_begins(const struct AnimRunInfo* run_info);
void flip_step_goes_on(const struct AnimRunInfo* run_info);
void flip_step_forget(void);

// Every frame, before anything is pressed: notices a step from a loaded game.
void flip_step_tick(int64_t hero, float ms);

// Whether we saw the hero's step begin, by the stick. Not one from a loaded game, nor one of
// a walk that A or anything else has begun.
bool flip_step_is_ours(int64_t hero);

// What another pace wins in that step. And by how much the picture is ahead of the ordinary
// pace then, in milliseconds.
void flip_step_add_time(float ms);
float flip_step_ahead(int64_t hero, float pixel_ms);

// The way of the step the hero has begun, as long as they're still on the tile they came from.
// Otherwise -1, also in a fight, while the engine doesn't let anybody change it, if the step
// isn't ours, or if it was turned or cut. They may stand on that tile then.
int flip_step_begun(int64_t hero);

// Ends such a step with the engine's own interrupt, and the hero stands on that tile.
bool flip_step_end(int64_t hero);

// For a hero who does nothing: an interrupt, such as the start of a fight in turns, leaves
// them in the middle of a stride.
void flip_step_put_feet_together(int64_t hero);

// How far the hero still has to go until the step is done, or 0, and how long a pixel takes
// on average at the ordinary pace, with frames as long as this.
float flip_step_left(int64_t hero);
float flip_step_pixel_ms(int64_t hero, float frame_ms);

// Whether this is the hero's walk, and it's about its pace: not another animation beside it,
// and not a door that they open on the way.
bool flip_step_is_pace(const struct AnimRunInfo* run_info);

// The length of a way on the screen, as if a tile were as far down as it's across there.
float flip_ground_distance(float across, float down);

// The engine asks these two before it charges the hero for a step. It would charge
// twice for some, and the prompt, the tiles and the bar promise one price for each.
//
// Whether the hero only crosses the corner of a tile, on the way straight up, down
// or sideways to the one behind it. It also asks before each picture, as whatever is beside
// that tile isn't in their way.
bool flip_step_is_on_corner(const struct AnimRunInfo* run_info);

// Whether the hero was let go between two steps, and stays there. To the engine
// that's a new target, which costs as much as a step.
bool flip_step_only_stops(const struct AnimRunInfo* run_info);

// Looks this way, if the hero just stands there.
void flip_step_face(int64_t hero, int towards);

#endif /* ARCANUM_FLIP_STEP_H_ */
