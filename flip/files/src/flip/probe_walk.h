#ifndef ARCANUM_FLIP_PROBE_WALK_H_
#define ARCANUM_FLIP_PROBE_WALK_H_

#include <stdbool.h>
#include <stdio.h>

// How well the stick gets the hero around things, for play-tests. It plays
// ordinary frames without drawing them, so it takes a fraction of the time, and a
// busy computer doesn't change what comes out.
//
//   push D SECONDS [run]     pushes the stick in one of the engine's directions,
//                            from 0 for up and on clockwise, and says where the
//                            hero went
//   push-around SEED N AWAY  puts the hero next to N small things in the way, at
//                            most AWAY tiles from here, and pushes from there in
//                            all eight directions, three seconds each
//   tap D MS [N GAP] [run]   pushes it for so many milliseconds, N times with GAP
//                            milliseconds in between, and watches where the hero is
//                            drawn
//   play D MS - MS save ...  pushes one way after the other, or not at all, and makes quick
//                            saves in between, all to the frame of 16 ms. After `run` the
//                            stick is pushed all the way. With `late` in front, the camera
//                            comes after the engine. travel:MAP,X,Y goes there meanwhile,
//                            and `load` loads the newest save.
//                            turn:D counts from there how long it takes until the hero is
//                            seen to go that way, and answers turned=MS, and
//                            jump=N, the most pixels in one frame.
//                            Each save answers in=X,Y, the tile of the step the hero is
//                            in, and to=X,Y, where the walk ends. Then it's as `standing`
//   tiles                    a map of what's in the way around the hero
//
// Each push is one line:
//   from X,Y towards D  where it began
//   blocked             whether something was in the way at once
//   ahead, back         how many tiles the hero got on, and at worst went back
//   still, longest      how many milliseconds they stood, in all and at a time
//   around              if they stood in the end: how many steps the shortest way
//                       around would take, or 0 if there's none nearby
//
// Each tap is one line as well:
//   right, down         how far the hero went on the screen, in pixels
//   stopped, stands     when they had stopped, and when they looked it, in
//                       milliseconds since the stick was let go
//   slid                how far they moved without moving their legs
//   jump                the furthest they moved in one frame, with a tile as far down
//                       as it's across
//
// Returns false if the question is about something else.
bool flip_probe_walk(const char* line, FILE* stream);

// One frame with the stick pushed in this direction, or let go with -1.
void flip_probe_push(int towards, bool run);

#endif /* ARCANUM_FLIP_PROBE_WALK_H_ */
