#ifndef ARCANUM_FLIP_AIM_H_
#define ARCANUM_FLIP_AIM_H_

#include <stdbool.h>
#include <stdint.h>

#include "flip/layer.h"

// Aiming, whoever asked for it. Whenever the engine waits for a target - for a
// spell, a skill, an item, or an order to a follower - this ground comes up by
// itself: the pointer on the best target, L1 or left and right through the
// others, A does it, B cancels. So to use something, start it as the original
// does (`spell_ui_activate`, `skill_ui_preprocess`, `item_ui_activate`) and
// close your panel.

extern const FlipLayer flip_aim_layer;

// The engine only throws what's dragged from the inventory with the mouse. This
// aims the item without a mouse. Nothing leaves the pack until A. Returns false
// if the hero can't throw it.
bool flip_aim_throw(int64_t item);

bool flip_aim_is_on(void);

// What the pointer was put on, on the map as in glide.h. The camera shows it. False once
// a stick has moved the pointer.
bool flip_aim_spot(SDL_Point* spot);

// Forgets everything, for another game.
void flip_aim_reset(void);

// For something just started that should go straight to what A would act on, as
// the quick action does. If that's not what it's for, if it wouldn't work, or
// if it would hit a friend, aiming goes on as always.
void flip_aim_at_target(void);

// ----- For choosing.c -----

// Whether it's only for things in the pack, and can't be aimed in the world.
bool flip_aim_is_for_pack(void);

// Whether it would do something to this thing in the pack, and doing it. False
// if that isn't possible now, which the player is told.
bool flip_aim_fits(int64_t item);
bool flip_aim_at_carried(int64_t item);

// What it is, such as "Cast Divine Magick", and what it costs.
void flip_aim_title(char* title, size_t title_size, char* cost, size_t cost_size);

void flip_aim_call_off(void);

#endif /* ARCANUM_FLIP_AIM_H_ */
