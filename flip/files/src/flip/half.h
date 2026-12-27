#ifndef ARCANUM_FLIP_HALF_H_
#define ARCANUM_FLIP_HALF_H_

#include <stdbool.h>
#include <stdint.h>

#include <tig/tig.h>

// A footstep: let go of in the first half of a step, the hero stops halfway to the next
// tile, where a foot is down. Only straight up, down or sideways: four tiles meet there, so
// whichever of these ways they're sent next, it leads straight to the middle of one of them.
//
// THE RULE: the engine knows nothing of this. All it ever does is stand on a tile, or walk an
// ordinary walk from there that it began itself, to a tile the hero is meant to go to. We may
//  - begin such a walk,
//  - end one with the engine's own interrupt as long as the hero is on the tile they came from,
//    if we saw the stick begin it there (flip_step_begun),
//  - end one later than that if they turn back, and put them back in the middle of that tile,
//    where they've properly stood (flip_step_send_home),
//  - and change how soon its next picture comes.
// We never write its way or its goals, nor put the hero on any other tile. A game that's saved,
// a trap, a door or a fight can't be wrong then, whatever is wrong here: at worst the hero is
// drawn in the wrong place.
//
// So this is a picture that walks by itself. Two things may be going on:
//  - The engine's hero stands, and the picture walks to the half, stands there, or walks back.
//  - The engine's hero walks. The picture has less far to go than they do, so they get less
//    time for it, and both arrive together.

// All of these first look at what the engine has the hero do, and drop a picture that no
// longer goes with it. So nobody can go by one that's left from another step or place.

// Whether the picture is elsewhere than the engine's hero, and whether they're on their way
// to be together again, because the engine walks.
bool flip_half_is_on(void);
bool flip_half_is_leaving(void);

// The way in which the hero stands halfway to the next tile, or walks there. Otherwise -1,
// also on the way back.
int flip_half_towards(void);

// Whether the hero may stop halfway at all: not in a fight and not while sneaking.
bool flip_half_is_allowed(void);

// Whether there's nothing around that place that the hero could be drawn over, or
// stand in, and neither a trap nor ice on this tile, which is their own.
bool flip_half_has_room(int64_t tile, int towards);

// Ends the engine's walk, and the picture goes on to that half. False if it's past that.
bool flip_half_stop(int64_t hero, int towards);

// The picture walks back to the middle of the tile.
void flip_half_back(void);

// While both are leaving: ends the engine's walk, and the picture goes back to where it came
// from, the half or the middle. False if the engine's hero has gone too far for that.
bool flip_half_return(int64_t hero);

// The same, however far that is: the engine's hero is put back on the tile they came from, and
// the picture walks to its middle. False if somebody stands there by now.
bool flip_half_send_home(int64_t hero);

// No picture any more. The hero slides to where the engine has them.
void flip_half_give_way(void);

// The way in which the picture walks, on the screen. -1 if there's none.
int flip_half_heading(void);

// Which way that tile is from where the hero is drawn, which may be a little behind.
int flip_half_way_to(int64_t loc);

// How far it is from the picture to the half ahead, and to where it's going now.
float flip_half_ahead(int64_t hero);
float flip_half_left(void);

// While the engine's hero stands: from now on a pixel takes the picture this long.
void flip_half_set_speed(float pixel_ms);

// The engine is walking, and the rest of the picture's way shall take this part of the time
// it usually takes.
void flip_half_hurry(float pace);

// How long the engine's hero takes for a picture meanwhile, as a part of the usual time, and
// how long it would be if the picture walked at its usual pace.
float flip_half_pace(void);
float flip_half_usual_pace(void);

// Every frame. And when there's another game or place.
void flip_half_tick(float seconds);
void flip_half_forget(void);

// Where the picture is, as a point on the map. False if that's where the engine's hero is.
bool flip_half_point(int64_t obj, SDL_Point* point);

// What to draw instead of this picture of theirs.
tig_art_id_t flip_half_picture(int64_t obj, tig_art_id_t art_id);

#endif /* ARCANUM_FLIP_HALF_H_ */
