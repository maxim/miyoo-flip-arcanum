#ifndef ARCANUM_FLIP_DESCRIBE_H_
#define ARCANUM_FLIP_DESCRIBE_H_

#include <stddef.h>

#include "game/obj.h"

// Spells and skills in words, as the original's message window has them.

void flip_describe_spell(int spell, char* text, size_t size);

// By its number in ui/skill_ui.h.
void flip_describe_skill(int skill, char* text, size_t size);

// The name as the character knows it, without what identifying would tell. A
// newspaper has its headline.
void flip_describe_name(int64_t obj, char* name, size_t size);

// Tells apart items that share a prototype but aren't the same thing: another
// issue of a newspaper, another letter, another key, or one that has been
// identified.
int flip_describe_variant(int64_t item);

#endif /* ARCANUM_FLIP_DESCRIBE_H_ */
