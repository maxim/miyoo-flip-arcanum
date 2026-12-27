#include "flip/worth.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "flip/items.h"
#include "flip/party.h"
#include "flip/things.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/proto.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/tech.h"
#include "ui/schematic_ui.h"

// ----- Whether it can be used -----

static const char* size_reason(int64_t item_obj, bool is_hero)
{
    unsigned int flags = (unsigned int)obj_field_int32_get(item_obj, OBJ_F_ARMOR_FLAGS);

    // Of the three sizes, whoever isn't small or large is in the middle, and one
    // thing never comes in two sizes for them.
    if ((flags & OARF_SIZE_LARGE) != 0) {
        return is_hero ? "Too big for you" : "Too big for them";
    }
    if ((flags & OARF_SIZE_SMALL) != 0) {
        return is_hero ? "Too small for you" : "Too small for them";
    }

    return is_hero ? "Not your size" : "Not their size";
}

// Only what won't change by putting something else away.
static const char* wear_reason(int64_t item_obj, int64_t user_obj)
{
    bool is_hero = user_obj == flip_hero();
    int place = flip_item_place(item_obj);

    if (!IS_WEAR_INV_LOC(place)) {
        return "";
    }

    switch (item_check_wield(item_obj, place, user_obj)) {
    case ITEM_CANNOT_WRONG_WEARABLE_SIZE:
        return size_reason(item_obj, is_hero);
    case ITEM_CANNOT_WRONG_WEARABLE_GENDER:
        return stat_level_get(user_obj, STAT_GENDER) == GENDER_MALE ? "Only for women" : "Only for men";
    case ITEM_CANNOT_WIELD_MAGIC_ITEMS:
        return is_hero ? "You can't use magickal things" : "They can't use magickal things";
    case ITEM_CANNOT_WIELD_TECH_ITEMS:
        return is_hero ? "You can't use technological things" : "They can't use technological things";
    case ITEM_CANNOT_NOT_WIELDABLE:
        return is_hero ? "You can't hold it" : "They can't hold it";
    case ITEM_CANNOT_BROKEN:
        return "It's broken";
    default:
        return "";
    }
}

static int needed_strength(int64_t item_obj, int64_t user_obj)
{
    return obj_field_int32_get(item_obj, OBJ_F_TYPE) == OBJ_TYPE_WEAPON
        ? item_weapon_min_strength(item_obj, user_obj)
        : 0;
}

static int needed_intelligence(int64_t item_obj)
{
    return obj_field_int32_get(item_obj, OBJ_F_TYPE) == OBJ_TYPE_SCROLL && item_is_identified(item_obj)
        ? spell_min_intelligence(obj_field_int32_get(item_obj, OBJ_F_ITEM_SPELL_1))
        : 0;
}

bool flip_worth_is_unfit(int64_t item_obj, int64_t user_obj, char* text, size_t size)
{
    int strength = needed_strength(item_obj, user_obj);
    int intelligence = needed_intelligence(item_obj);

    SDL_strlcpy(text, flip_item_is_worn(item_obj) ? "" : wear_reason(item_obj, user_obj), size);
    if (text[0] == '\0' && strength > stat_level_get(user_obj, STAT_STRENGTH)) {
        snprintf(text, size, "Needs %d Strength", strength);
    } else if (text[0] == '\0' && intelligence > stat_level_get(user_obj, STAT_INTELLIGENCE)) {
        snprintf(text, size, "Needs %d Intelligence", intelligence);
    }

    return text[0] != '\0';
}

// ----- What can be built with it -----

#define SCHEMATICS_MAX 300

// Everything somebody of us knows how to build. Reading one means going through
// the game's text files, so they're only read again when somebody has learned
// something.
static SchematicInfo known[SCHEMATICS_MAX];
static int known_count;
static Uint64 known_mark;

static void know(int schematic)
{
    if (known_count < SCHEMATICS_MAX) {
        schematic_ui_info_get(schematic, &(known[known_count++]));
    }
}

static int found_count(int64_t obj)
{
    return obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_PC
        ? obj_arrayfield_length_get(obj, OBJ_F_PC_SCHEMATICS_FOUND_IDX)
        : 0;
}

static Uint64 mark_of(const int64_t* party, int count)
{
    Uint64 mark = (Uint64)count + 1;
    int index;
    int tech;

    for (index = 0; index < count; index++) {
        mark = mark * 31 + (Uint64)party[index];
        mark = mark * 31 + (Uint64)found_count(party[index]);
        for (tech = 0; tech < TECH_COUNT; tech++) {
            mark = mark * 31 + (Uint64)tech_degree_get(party[index], tech);
        }
    }

    return mark;
}

static void read_known(void)
{
    int64_t party[FLIP_PARTY_MAX];
    int count = flip_party(party);
    Uint64 mark = mark_of(party, count);
    int index;
    int tech;
    int degree;

    if (mark == known_mark) {
        return;
    }
    known_mark = mark;
    known_count = 0;

    for (index = 0; index < count; index++) {
        for (tech = 0; tech < TECH_COUNT; tech++) {
            for (degree = DEGREE_NOVICE; degree <= tech_degree_get(party[index], tech); degree++) {
                know(tech_schematic_get(tech, degree));
            }
        }
        for (degree = 0; degree < found_count(party[index]); degree++) {
            know((int)obj_arrayfield_uint32_get(party[index], OBJ_F_PC_SCHEMATICS_FOUND_IDX, degree));
        }
    }
}

static bool takes(const SchematicInfo* info, int proto)
{
    int index;

    for (index = 0; index < 3; index++) {
        if (info->item1[index] == proto || info->item2[index] == proto) {
            return true;
        }
    }

    return false;
}

bool flip_worth_is_part(int64_t item_obj, char* text, size_t size)
{
    int proto = proto_get_description(item_obj);
    bool any = false;
    int index;

    read_known();
    if (text != NULL) {
        text[0] = '\0';
    }

    for (index = 0; index < known_count; index++) {
        const char* name;

        if (!takes(&(known[index]), proto)) {
            continue;
        }

        any = true;
        name = schematic_ui_text_get(known[index].name);

        // Two of us may know the same.
        if (text != NULL && strstr(text, name) == NULL) {
            SDL_strlcat(text, text[0] != '\0' ? ", " : "", size);
            SDL_strlcat(text, name, size);
        }
    }

    return any;
}
