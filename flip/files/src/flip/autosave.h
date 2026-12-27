#ifndef ARCANUM_FLIP_AUTOSAVE_H_
#define ARCANUM_FLIP_AUTOSAVE_H_

#include <stdint.h>

// The game saves by itself, so that a death doesn't cost an evening. It has a save
// of its own for each hero, and never touches the player's.

// Every frame in the world, never inside an event, script or transition.
void flip_autosave_tick(int64_t pc);

// Another game begins.
void flip_autosave_reset(void);

// For play-tests: as if so many minutes had passed since one failed.
void flip_autosave_pretend(int minutes);

// How far a new game is, for when the Flip is switched off in the middle of it.
typedef enum FlipFirstTalk {
    NO_TALK,
    TALK_TO_COME,
    TALK_OVER,
} FlipFirstTalk;

FlipFirstTalk flip_autosave_first_talk(void);
void flip_autosave_set_first_talk(FlipFirstTalk talk);

#endif /* ARCANUM_FLIP_AUTOSAVE_H_ */
