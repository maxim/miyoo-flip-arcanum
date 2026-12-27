#ifndef ARCANUM_FLIP_GROUNDS_H_
#define ARCANUM_FLIP_GROUNDS_H_

#include "flip/layer.h"

// The grounds that have a file of their own. grounds.c puts them in order.

extern const FlipLayer flip_conversation_layer; // conversation.c
extern const FlipLayer flip_loot_layer; // loot.c
extern const FlipLayer flip_question_layer; // question.c
extern const FlipLayer flip_reading_layer; // reading.c
extern const FlipLayer flip_world_layer; // world.c
extern const FlipLayer flip_menu_layer; // menu.c
extern const FlipLayer flip_saves_layer; // saves.c
extern const FlipLayer flip_ready_hero_layer; // hero.c
extern const FlipLayer flip_own_hero_layer; // hero.c
extern const FlipLayer flip_character_layer; // character.c
extern const FlipLayer flip_quantity_layer; // quantity.c
extern const FlipLayer flip_inventory_layer; // inventory.c
void flip_inventory_show(int64_t item_obj); // Opens it with this in focus.
extern const FlipLayer flip_trade_layer; // trade.c
void flip_trade_follow_party(void); // Called every frame. Closes a pack whose owner has left.
extern const FlipLayer flip_logbook_layer; // logbook.c
extern const FlipLayer flip_schematics_layer; // schematics.c
extern const FlipLayer flip_map_layer; // map.c
extern const FlipLayer flip_options_layer; // options.c
extern const FlipLayer flip_sleep_layer; // sleep.c
extern const FlipLayer flip_fate_layer; // fate.c

#endif /* ARCANUM_FLIP_GROUNDS_H_ */
