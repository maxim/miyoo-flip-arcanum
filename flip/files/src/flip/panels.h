#ifndef ARCANUM_FLIP_PANELS_H_
#define ARCANUM_FLIP_PANELS_H_

#include "flip/layer.h"

// The panels that buttons in the world open. Each is in a file of its own.

// The grid of everything the hero can do now: R1. actions.c
extern const FlipLayer flip_actions_layer;
void flip_actions_open(void);

// The quick action, on whatever A would act on: L2. Holding L2 chooses it.
// actions.c
void flip_quick_action(void);
void flip_quick_action_choose(void);

// What L2 would do, such as "Harm". Empty if nothing's chosen or used yet.
const char* flip_quick_action_name(void);

// The same with its price, such as "Harm · 4 AP, 5 fatigue", and whether it can be
// done now. False if there's nothing to tell.
bool flip_quick_action_tell(char* text, size_t size, bool* possible);

// Inventory, character, spells, map and so on: Select. quick.c
extern const FlipLayer flip_quick_panels_layer;
void flip_quick_panels_open(void);

// Who that is, as the player knows them. The engine only calls somebody by name
// after the first conversation, but we do as soon as they've said it. conversation.c
void flip_conversation_name(int64_t npc_obj, char* text, size_t size);

// Another game: what was chosen or used last is no longer true.
void flip_actions_reset(void);

#endif /* ARCANUM_FLIP_PANELS_H_ */
