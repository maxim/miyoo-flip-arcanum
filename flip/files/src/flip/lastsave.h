#ifndef ARCANUM_FLIP_LASTSAVE_H_
#define ARCANUM_FLIP_LASTSAVE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What a save is called and how old it is, the quick saves, and going back to the
// newest one.

// The engine calls a save "Slot0012Shrouded Hills", and its quick save
// "SlotAutoAuto-Save". This is what the player reads.
const char* flip_save_title(const char* name);

// The town nearby, or NULL.
const char* flip_save_place(int map, int64_t location);

// "12 minutes ago". Empty if the clock can't be right.
void flip_save_age(const char* name, char* text, size_t size);

// Which one Last Save loads: "Quick Save 2, 12 minutes ago: Bo in Shrouded Hills".
void flip_last_save_tell(char* text, size_t size);

// Asks first, unless the hero is dead.
void flip_last_save_load(void);

// Three take turns, so that one press at a bad moment doesn't cost everything.
void flip_quick_save(void);

// Says that the card has no room.
void flip_save_failed(void);

#endif /* ARCANUM_FLIP_LASTSAVE_H_ */
