#ifndef ARCANUM_FLIP_WORTH_H_
#define ARCANUM_FLIP_WORTH_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Whether a thing is worth having: what one wants to know before paying for it.

// Why this person can't use it well however things are in their hands now, such
// as "Too big for you". Empty, and false, if they can.
bool flip_worth_is_unfit(int64_t item_obj, int64_t user_obj, char* text, size_t size);

// What the hero and the followers know how to build with it, such as "Healing
// Salve, Fuel". Empty, and false, if nothing. `text` can be NULL.
bool flip_worth_is_part(int64_t item_obj, char* text, size_t size);

#endif /* ARCANUM_FLIP_WORTH_H_ */
