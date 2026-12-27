#ifndef ARCANUM_FLIP_ENLARGE_H_
#define ARCANUM_FLIP_ENLARGE_H_

#include <SDL3/SDL.h>

// Zooming in without blurring the picture. Linear scaling alone smears each pixel over
// its neighbors. Nearest alone makes some pixels wider than others at 1.5 and 2.5, and
// that shimmers while the hero walks. So nearest doubles the picture first, and linear
// does the rest.

// Returns what to draw instead of the picture, and changes `view` to the part of it that
// the screen shows. Up to 1:1 that's the picture itself.
SDL_Texture* flip_enlarge(SDL_Renderer* renderer, SDL_Texture* picture, SDL_FRect* view);

// The graphics card has lost everything.
void flip_enlarge_forget(void);

#endif /* ARCANUM_FLIP_ENLARGE_H_ */
