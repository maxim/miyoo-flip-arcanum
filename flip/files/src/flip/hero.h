#ifndef ARCANUM_FLIP_HERO_H_
#define ARCANUM_FLIP_HERO_H_

#include <stdint.h>

#include <SDL3/SDL.h>

// What several pages show of a character.

// Their portrait, as large as fits into `rect`.
void flip_hero_portrait(const SDL_Rect* rect, int64_t obj);

// The eight abilities, four rows of two. Returns where the space beneath starts.
int flip_hero_abilities(int x, int y, int width, int64_t obj);

// What the game says about the race of this hero, man or woman.
const char* flip_hero_race_text(int64_t obj);

// Going back from spending the points makes the game start over with a new hero.
// This turns it into the one that was there before.
void flip_hero_bring_back(void);

// Their name.
void flip_hero_name(int64_t obj, char* name, size_t size);

#endif /* ARCANUM_FLIP_HERO_H_ */
