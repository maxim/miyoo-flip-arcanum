#ifndef ARCANUM_FLIP_SINCE_H_
#define ARCANUM_FLIP_SINCE_H_

#include <stdbool.h>
#include <stddef.h>

#include <SDL3/SDL.h>

// How long ago the game was last saved, for whoever is about to leave it.

// The engine says when it has saved or loaded, through flip.h.

// Another game begins.
void flip_since_reset(void);

// Whether this game has never been saved, and else how long that or loading it is
// ago, in time played.
bool flip_since_is_new(void);
Uint64 flip_since_ms(void);

// All of it, to go on counting after the Flip was switched off.
typedef struct FlipSince {
    int start;
    Uint64 ms;
    char slot[8];
} FlipSince;

FlipSince flip_since_get(void);
void flip_since_set(const FlipSince* since);

// For play-tests: as if that was so many minutes ago.
void flip_since_pretend(int minutes);

// What loading another save would cost: "You'd lose 5 minutes of play."
void flip_since_loss(char* text, size_t size);

// In a sentence, such as "The last save was 5 minutes ago."
void flip_since_text(char* text, size_t size);

#endif /* ARCANUM_FLIP_SINCE_H_ */
