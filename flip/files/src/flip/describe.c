#include "flip/describe.h"

#include <stdarg.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "flip/things.h"
#include "game/item.h"
#include "game/mes.h"
#include "game/object.h"
#include "game/player.h"
#include "game/skill.h"
#include "game/spell.h"
#include "game/written.h"
#include "ui/skill_ui.h"
#include "ui/written_ui.h"

// Adds a line at the end.
static void add_line(char* text, size_t size, SDL_PRINTF_FORMAT_STRING const char* format, ...)
{
    size_t length = strlen(text);
    va_list arguments;

    if (length > 0 && length + 1 < size) {
        text[length++] = '\n';
        text[length] = '\0';
    }

    va_start(arguments, format);
    SDL_vsnprintf(text + length, size - length, format, arguments);
    va_end(arguments);
}

static bool is_newspaper(int64_t obj)
{
    return obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_WRITTEN
        && obj_field_int32_get(obj, OBJ_F_WRITTEN_SUBTYPE) == WRITTEN_TYPE_NEWSPAPER;
}

void flip_describe_name(int64_t obj, char* name, size_t size)
{
    char text[MAX_STRING];

    text[0] = '\0';
    object_examine(obj, player_get_local_pc_obj(), text);
    flip_trim_end(text);

    // A few things in the game's files have no name.
    if (text[0] == '\0' && item_is_item(obj)) {
        SDL_strlcpy(text, "Nameless thing", sizeof(text));
    }
    SDL_strlcpy(name, text, size);

    if (is_newspaper(obj)) {
        written_ui_newspaper_headline(obj_field_int32_get(obj, OBJ_F_WRITTEN_TEXT_START_LINE), text);
        if (text[0] != '\0') {
            SDL_snprintf(name, size, "Newspaper: %s", text);
        }
    }
}

int flip_describe_variant(int64_t item)
{
    switch (obj_field_int32_get(item, OBJ_F_TYPE)) {
    case OBJ_TYPE_WRITTEN:
        return obj_field_int32_get(item, OBJ_F_WRITTEN_TEXT_START_LINE) * WRITTEN_TYPE_COUNT
            + obj_field_int32_get(item, OBJ_F_WRITTEN_SUBTYPE);
    case OBJ_TYPE_KEY:
        return obj_field_int32_get(item, OBJ_F_KEY_KEY_ID);
    default:
        // What its name comes from.
        return obj_field_int32_get(item, item_is_identified(item) ? OBJ_F_DESCRIPTION : OBJ_F_ITEM_DESCRIPTION_UNKNOWN);
    }
}

void flip_describe_spell(int spell, char* text, size_t size)
{
    int64_t hero = player_get_local_pc_obj();
    int seconds;
    int upkeep = spell_maintain_cost(spell, hero, &seconds);

    text[0] = '\0';
    add_line(text, size, "%s", spell_description(spell));
    if (seconds == 1) {
        add_line(text, size, "Keeping it up: %d fatigue each second", upkeep);
    } else if (seconds > 1) {
        add_line(text, size, "Keeping it up: %d fatigue every %d seconds", upkeep, seconds);
    }
}

void flip_describe_skill(int skill, char* text, size_t size)
{
    int number = skill_ui_skill(skill);
    const char* description = IS_TECH_SKILL(number)
        ? tech_skill_description(GET_TECH_SKILL(number))
        : basic_skill_description(GET_BASIC_SKILL(number));

    SDL_strlcpy(text, description != NULL ? description : "", size);
}
