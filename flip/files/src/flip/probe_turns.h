#ifndef ARCANUM_FLIP_PROBE_TURNS_H_
#define ARCANUM_FLIP_PROBE_TURNS_H_

#include <stdbool.h>
#include <stdio.h>

// Run many walks among hidden traps in one request so the caller does not
// have to wait for an answer after each walk.
//
//   turns FILE X Y   plays each line of the file from this tile of the map. Such a line is
//                    "-1,0 ~1,1 @2,0 | 2 96 - 240 7 288 save load": the tiles with a hidden
//                    trap, with a ~ for one the hero knows of and with an @ for somebody who
//                    stands there, all seen from the first tile. Then what's pushed for how many
//                    milliseconds, or not at all, and a quick save and load. The traps do no
//                    harm, so the walk goes on.
//
// Each walk answers with one line: a word for every frame in
// which anything has changed, and "| furthest=2 stands=1,1" at the end:
//   30:7:0,0>-1,0:0,0:h:40,-3:8,-4
//                         the frame, what's pushed, the step from one tile to the next, the tile
//                         the engine has the hero on, an h if they set out from a half, and where
//                         they were drawn just before and where the engine had them, in pixels
//                         from the middle of the first tile
//   30:!-1,0              the trap there has gone off
//   30:=-1,0              the hero stands there now, and with a ? on a trap that hasn't
//   save load             or save-failed, load-failed
//   crowded               at the beginning, if there's more than hidden traps
//
// Returns false if the question is about something else.
bool flip_probe_turns(const char* line, FILE* stream);

#endif /* ARCANUM_FLIP_PROBE_TURNS_H_ */
