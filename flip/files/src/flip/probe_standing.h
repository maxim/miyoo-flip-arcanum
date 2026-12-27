#ifndef ARCANUM_FLIP_PROBE_STANDING_H_
#define ARCANUM_FLIP_PROBE_STANDING_H_

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

// Compare the position on screen with the position the engine uses:
//
//   standing     one line about the hero, and one about everything that moves
//   vulnerable   takes back `rows 'invulnerable on'`
//   relight      has the light on the hero worked out again, by whatever needs it first
//
// `standing` says:
//   at, free        the tile, and whether people can stand there
//   others          how many living people the engine has on the same tile
//   offset          how far from its middle the engine has them, in pixels
//   half, off       the way they're halfway to (half.h) and how far from where the engine has
//                   them their picture is, and how far from there it's drawn, as it glides
//   may             whether they may stand halfway to somewhere now
//   looks           which way they look, as one of the engine's directions
//   light           how light it is where the engine has them, from 0 to 255
//   legs            1 if the engine has them walk, and 2 if they run
//   does            what the engine has them do, apart from fidgeting and from what plays
//                   beside everything else, such as a glow
//   people          how many others are walking
//   goals           how many goals the engine thinks there are, and how many there are
//   broken          in how many frames THE RULE of half.h was broken, and how at last
//   held            whether a trap or a spell holds them
//   armed           how many traps are on their tile and haven't gone off
//   pack            how many things they carry
//
//   beside          in how many frames something else ran on the hero while they walked at
//                   another pace than the usual one. That's part of the rule as well: it
//                   keeps its own time
//   pace            the part of the usual time that the last step's pictures took, once the
//                   stick was let go
//   ahead           how much of a step they've won by letting go early and still owe
//
// Every frame, once anybody may ask: looks whether THE RULE is kept.
void flip_probe_watch(void);

// The tile where the hero's walk ends, or the one they're on.
int64_t flip_probe_goal(int64_t hero);

// Returns false if the question is about something else.
bool flip_probe_standing(const char* line, FILE* stream);

#endif /* ARCANUM_FLIP_PROBE_STANDING_H_ */
