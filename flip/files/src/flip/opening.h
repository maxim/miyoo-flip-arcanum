#ifndef ARCANUM_FLIP_OPENING_H_
#define ARCANUM_FLIP_OPENING_H_

#include <stdbool.h>
#include <stddef.h>

#include "flip/pad.h"

// The first moment of a fight. The hands are still busy with something else then,
// and the same buttons suddenly mean something else: Y ends the turn instead of
// taking everything from a body. So for a second nothing is done that was meant
// for before, and the strip says who attacks. In real time the world stands still
// until the player does something.

// Every frame, before the buttons are handed out.
void flip_opening_tick(float seconds);

// The player is about to start a fight. Then there's nothing to get used to.
void flip_opening_is_ours(void);

// In the frame in which somebody else starts one.
bool flip_opening_begins(void);

// Whether this button was probably meant for something from before the fight.
bool flip_opening_refuses(FlipButton button);

// Whether the world waits for the player, and that they've done something. Buttons
// from before the fight still don't count until the first second is over.
bool flip_opening_holds(void);
void flip_opening_go_on(void);

// It isn't new at all: the player goes back to a fight they know.
void flip_opening_is_known(void);

// Who attacks, and whose turn it is. False if that's no news any more.
bool flip_opening_text(char* text, size_t size);

void flip_opening_reset(void);

// Who of our own people fights whom, and where: "Virgil fights Wolf, to the left". For
// when the hero doesn't see any of it. False if nobody does.
bool flip_opening_tell_afar(char* text, size_t size);

#endif /* ARCANUM_FLIP_OPENING_H_ */
