#ifndef ARCANUM_FLIP_STORY_H_
#define ARCANUM_FLIP_STORY_H_

#include <stdbool.h>
#include <stdint.h>

// Things that somebody in the game asks for later, such as the Signet Ring.
// Nothing marks them, so they're what the dialogs and scripts look for.

// Finds out which ones they are, or reads it if that's known already. Quick,
// except for the first time: that goes through all of the game's dialogs and
// scripts and writes down what it finds. Building the game does that ahead.
void flip_story_load(void);

// Whether this is one of them, and the last one that the hero and the followers
// have.
bool flip_story_needs(int64_t item_obj);

// Whether using it would use it up.
bool flip_story_is_eaten(int64_t item_obj);

// Before a thing is lost: if the story needs it, asks and returns true. `doing`
// is what's about to happen, such as "Sell it", and `go_on` does it if the player
// insists.
bool flip_story_asks(int64_t item_obj, const char* doing, void (*go_on)(void));

// The same when something else is lost along with it. To the story, two different
// things can be the same one: the Repeater Rifle and the Auto Loading Chamber.
bool flip_story_asks_after(int64_t item_obj, int64_t gone_obj, const char* doing, void (*go_on)(void));

#endif /* ARCANUM_FLIP_STORY_H_ */
