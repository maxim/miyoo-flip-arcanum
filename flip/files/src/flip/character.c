#include <stdio.h>
#include <string.h>

#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/hero.h"
#include "flip/notice.h"
#include "flip/page.h"
#include "flip/party.h"
#include "flip/view.h"
#include "flip/windows.h"
#include "game/background.h"
#include "game/critter.h"
#include "game/level.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/player.h"
#include "game/portrait.h"
#include "game/resistance.h"
#include "game/skill.h"
#include "game/spell.h"
#include "game/stat.h"
#include "game/tech.h"
#include "ui/charedit_ui.h"
#include "ui/mainmenu_ui.h"
#include "ui/schematic_ui.h"

// The character sheet: spending points on a new hero, after a level, or for a
// follower, and everything there is to know about them.
//
// The window's own functions check the rules and tell what's wrong. This page
// only shows what's there, and what the next point would cost and change.

#define NAME_Y (FLIP_PAGE_TOP + 1)
#define TABS_Y (NAME_Y + 28)
#define LIST_Y (TABS_Y + 36)
#define LIST_WIDTH 316
#define ROW_HEIGHT 28
#define ROWS_SHOWN ((FLIP_PAGE_BOTTOM - LIST_Y) / ROW_HEIGHT)
#define RIGHT_X 344
#define RIGHT_WIDTH (640 - RIGHT_X - FLIP_PAGE_MARGIN)

#define PORTRAIT_SIZE 128

#define TEXT_LENGTH 4000

// How long a button is held until it repeats, and how often then.
#define REPEAT_WAIT 0.32f
#define REPEAT_EVERY 0.09f

typedef enum Tab {
    TAB_ABILITIES,
    TAB_SKILLS,
    TAB_TECH,
    TAB_MAGICK,
    TAB_SCHEME,
    TAB_DETAILS,
    TAB_COUNT,
} Tab;

static const char* const tab_names[TAB_COUNT] = {
    "Abilities",
    "Skills",
    "Technology",
    "Magick",
    "Scheme",
    "Details",
};

static Tab tab;
static FlipList lists[TAB_COUNT];

// What a held button goes on changing. It must never go on with anything else.
typedef struct Repeating {
    FlipButton button;
    int64_t obj;
    Tab tab;
    int row;
} Repeating;

static Repeating repeating;
static bool repeats;
static float repeat_in;

static int64_t who(void)
{
    return charedit_obj_get();
}

static int selected(void)
{
    return lists[tab].selected;
}

static int unspent(void)
{
    return stat_level_get(who(), STAT_UNSPENT_POINTS);
}

// ----- Writing the right side -----

// The next line on the right side.
static int right_y;

static void right_line(SDL_Color color, const char* text)
{
    flip_text_fitted(RIGHT_X, right_y, RIGHT_WIDTH, FLIP_TEXT_READ, color, text);
    right_y += flip_text_line_height(FLIP_TEXT_READ);
}

static void right_title(const char* title)
{
    right_y = LIST_Y;
    flip_text_fitted(RIGHT_X, right_y, RIGHT_WIDTH, FLIP_TEXT_TITLE, flip_color_gold, title);
    right_y += flip_text_line_height(FLIP_TEXT_TITLE) + 2;
}

// Something the hero needs, in red if it's missing.
static void right_need(const char* name, int needed, int has)
{
    char text[80];

    if (needed > 0) {
        snprintf(text, sizeof(text), "Needs %s %d", name, needed);
        right_line(has >= needed ? flip_color_text : flip_color_poor, text);
    }
}

static void right_cost(int cost)
{
    char text[40];

    if (charedit_can_change()) {
        snprintf(text, sizeof(text), cost == 1 ? "Costs %d point" : "Costs %d points", cost);
        right_line(cost <= unspent() ? flip_color_good : flip_color_poor, text);
    }
}

// As much of a text as there's room for. X shows all of it.
static void right_text(const char* text)
{
    int line_height = flip_text_line_height(FLIP_TEXT_READ);
    int room;
    int count;
    int index;
    FlipLine lines[16];

    right_y += 6;
    text += strspn(text, " \n");
    room = SDL_min((FLIP_PAGE_BOTTOM - right_y) / line_height, 16);
    count = flip_text_wrap(FLIP_TEXT_READ, RIGHT_WIDTH, text, lines, 16);
    for (index = 0; index < SDL_min(count, room); index++) {
        flip_text_line(RIGHT_X, right_y, FLIP_TEXT_READ, flip_color_text, &(lines[index]));
        right_y += line_height;
    }
}

// What follows the title in one of the window's explanations.
static const char* hint_body(int hint)
{
    const char* text = charedit_hint_text(hint);
    const char* line_break = strchr(text, '\n');

    return line_break != NULL ? line_break + 1 : text;
}

static void append(char* text, const char* format, ...)
{
    size_t length = strlen(text);
    va_list args;

    va_start(args, format);
    vsnprintf(text + length, TEXT_LENGTH - length, format, args);
    va_end(args);
}

// ----- What depends on the abilities -----

typedef struct Effect {
    const char* name;
    int stat;
} Effect;

// Health and fatigue aren't stats.
#define EFFECT_HEALTH -1
#define EFFECT_FATIGUE -2

static const Effect effects[] = {
    { "Health", EFFECT_HEALTH },
    { "Fatigue", EFFECT_FATIGUE },
    { "Carries", STAT_CARRY_WEIGHT },
    { "Damage bonus", STAT_DAMAGE_BONUS },
    { "Armor bonus", STAT_AC_ADJUSTMENT },
    { "Speed", STAT_SPEED },
    { "Healing", STAT_HEAL_RATE },
    { "Poison recovery", STAT_POISON_RECOVERY },
    { "Reaction", STAT_REACTION_MODIFIER },
    { "Followers", STAT_MAX_FOLLOWERS },
};

#define EFFECT_COUNT ((int)SDL_arraysize(effects))

static void measure(int* values)
{
    int index;

    for (index = 0; index < EFFECT_COUNT; index++) {
        switch (effects[index].stat) {
        case EFFECT_HEALTH:
            values[index] = object_hp_max(who());
            break;
        case EFFECT_FATIGUE:
            values[index] = critter_fatigue_max(who());
            break;
        default:
            values[index] = stat_level_get(who(), effects[index].stat);
            break;
        }
    }
}

// Tries the next point, as the engine does in `stat_base_set`, and says what it
// would change.
static void right_effects(int stat)
{
    int before[EFFECT_COUNT];
    int after[EFFECT_COUNT];
    int value = stat_base_get(who(), stat);
    char text[80];
    int index;

    measure(before);
    obj_arrayfield_int32_set(who(), OBJ_F_CRITTER_STAT_BASE_IDX, stat, value + 1);
    measure(after);
    obj_arrayfield_int32_set(who(), OBJ_F_CRITTER_STAT_BASE_IDX, stat, value);

    for (index = 0; index < EFFECT_COUNT; index++) {
        if (before[index] != after[index]) {
            snprintf(text, sizeof(text), "%s %d \xBB %d", effects[index].name, before[index], after[index]);
            right_line(flip_color_text, text);
        }
    }
}

// ----- Abilities -----

// The window's explanations start here: health, fatigue. The abilities follow.
#define HINT_HEALTH 106
#define HINT_ABILITIES 109

static int ability_count(void)
{
    return CHAREDIT_ROW_COUNT;
}

static int ability_hint(int row)
{
    return row < 2 ? HINT_HEALTH + row : HINT_ABILITIES + row - 2;
}

static const char* ability_name(int row)
{
    if (row < 2) {
        return row == 0 ? "Health" : "Fatigue";
    }

    return stat_name(charedit_row_stat(row));
}

static void ability_value(int row, char* text, size_t size)
{
    if (row == 0) {
        snprintf(text, size, "%d of %d", object_hp_current(who()), object_hp_max(who()));
    } else if (row == 1) {
        snprintf(text, size, "%d of %d", critter_fatigue_current(who()), critter_fatigue_max(who()));
    } else {
        snprintf(text, size, "%d", stat_level_get(who(), charedit_row_stat(row)));
    }
}

// What it is without things worn, spells and the like, if they change it.
static void right_base(int stat)
{
    int base = stat_base_get(who(), stat);
    int by_effects = stat_level_get(who(), stat) - base;
    char text[80];

    if (by_effects != 0) {
        snprintf(text, sizeof(text), "Base %d, %+d by race or effects", base, by_effects);
        right_line(by_effects > 0 ? flip_color_good : flip_color_poor, text);
    }
}

static void ability_draw(int row)
{
    int stat = charedit_row_stat(row);

    right_title(ability_name(row));
    if (row >= 2) {
        right_base(stat);
    }

    if (row < 2) {
        right_cost(1);
    } else if (stat_level_get(who(), stat) >= stat_level_max(who(), stat)) {
        right_line(flip_color_muted, "As high as it gets");
    } else {
        right_cost(stat_cost(stat_base_get(who(), stat) + 1));
        right_effects(stat);
    }
    right_text(hint_body(ability_hint(row)));
}

static void ability_explain(int row, char* text)
{
    append(text, "%s", hint_body(ability_hint(row)));
}

// ----- Skills -----

static int skill_count(void)
{
    return SKILL_COUNT;
}

static const char* skill_title(int skill)
{
    return IS_TECH_SKILL(skill) ? tech_skill_name(GET_TECH_SKILL(skill)) : basic_skill_name(GET_BASIC_SKILL(skill));
}

static int skill_level(int skill)
{
    return IS_TECH_SKILL(skill)
        ? tech_skill_level(who(), GET_TECH_SKILL(skill))
        : basic_skill_level(who(), GET_BASIC_SKILL(skill));
}

static int skill_cost(int skill)
{
    return IS_TECH_SKILL(skill)
        ? tech_skill_cost_inc(who(), GET_TECH_SKILL(skill))
        : basic_skill_cost_inc(who(), GET_BASIC_SKILL(skill));
}

static int skill_stat(int skill)
{
    return IS_TECH_SKILL(skill) ? tech_skill_stat(GET_TECH_SKILL(skill)) : basic_skill_stat(GET_BASIC_SKILL(skill));
}

// How high that ability has to be for the next level.
static int skill_needed(int skill)
{
    return IS_TECH_SKILL(skill)
        ? tech_skill_min_stat_level_required(tech_skill_base(who(), GET_TECH_SKILL(skill)) + 4)
        : basic_skill_min_stat_level_required(basic_skill_base(who(), GET_BASIC_SKILL(skill)) + 4);
}

static int skill_training(int skill)
{
    return IS_TECH_SKILL(skill)
        ? tech_skill_training_get(who(), GET_TECH_SKILL(skill))
        : basic_skill_training_get(who(), GET_BASIC_SKILL(skill));
}

static const char* skill_text(int skill)
{
    return IS_TECH_SKILL(skill)
        ? tech_skill_description(GET_TECH_SKILL(skill))
        : basic_skill_description(GET_BASIC_SKILL(skill));
}

// ----- What a skill is good for -----

// What the engine makes of the level, in percent, with the difficulty of the game.
static int skill_percent(int skill)
{
    return IS_TECH_SKILL(skill)
        ? tech_skill_effectiveness(who(), GET_TECH_SKILL(skill), OBJ_HANDLE_NULL)
        : basic_skill_effectiveness(who(), GET_BASIC_SKILL(skill), OBJ_HANDLE_NULL);
}

// The same with one point more. If an ability is too low, the engine gives none.
static int skill_percent_after(int skill)
{
    int field = IS_TECH_SKILL(skill) ? OBJ_F_CRITTER_TECH_SKILL_IDX : OBJ_F_CRITTER_BASIC_SKILL_IDX;
    int index = IS_TECH_SKILL(skill) ? GET_TECH_SKILL(skill) : GET_BASIC_SKILL(skill);
    int value = obj_arrayfield_int32_get(who(), field, index);
    int percent;

    if (stat_level_get(who(), skill_stat(skill)) < skill_needed(skill)) {
        return skill_percent(skill);
    }

    obj_arrayfield_int32_set(who(), field, index, value + 1);
    percent = skill_percent(skill);
    obj_arrayfield_int32_set(who(), field, index, value);

    return percent;
}

// NULL for those that only count against somebody else: there's no number then.
static const char* skill_percent_name(int skill)
{
    switch (skill) {
    case SKILL_BOW:
    case SKILL_MELEE:
    case SKILL_THROWING:
    case SKILL_FIREARMS:
        return "Base chance to hit";
    case SKILL_DODGE:
        return "Base chance to dodge";
    case SKILL_HAGGLE:
        return "Off a shop's profit";
    case SKILL_SPOT_TRAP:
    case SKILL_HEAL:
    case SKILL_REPAIR:
    case SKILL_PICK_LOCKS:
    case SKILL_DISARM_TRAPS:
        return "Base chance";
    default:
        return NULL;
    }
}

static void skill_worth(int skill, char* text, size_t size)
{
    const char* name = skill_percent_name(skill);
    int now = skill_percent(skill);
    int after = skill_level(skill) < 20 ? skill_percent_after(skill) : now;

    if (name == NULL) {
        text[0] = '\0';
    } else if (after != now) {
        snprintf(text, size, "%s %d \xBB %d%%", name, now, after);
    } else {
        snprintf(text, size, "%s %d%%", name, now);
    }
}

static void skill_value(int skill, char* text, size_t size)
{
    snprintf(text, size, "%d", skill_level(skill));
}

static void skill_draw(int skill)
{
    char text[80];

    right_title(skill_title(skill));
    if (skill_level(skill) >= 20) {
        right_line(flip_color_muted, "As high as it gets");
    } else {
        right_cost(skill_cost(skill));
        right_need(stat_name(skill_stat(skill)), skill_needed(skill), stat_level_get(who(), skill_stat(skill)));
    }

    if (skill_training(skill) > 0) {
        snprintf(text, sizeof(text), "Training: %s", training_name(skill_training(skill)));
        right_line(flip_color_text, text);
    }

    skill_worth(skill, text, sizeof(text));
    if (text[0] != '\0') {
        right_line(flip_color_text, text);
    }
    right_text(skill_text(skill));
}

static void skill_explain(int skill, char* text)
{
    char worth[80];

    append(text,
        "%s\n\nLevel %d of 20, depends on %s.\nTraining: %s",
        skill_text(skill),
        skill_level(skill),
        stat_name(skill_stat(skill)),
        skill_training(skill) > 0 ? training_name(skill_training(skill)) : "none");

    skill_worth(skill, worth, sizeof(worth));
    if (worth[0] != '\0') {
        append(text, "\n%s", worth);
    }
}

// ----- Technology -----

static int tech_count(void)
{
    return TECH_COUNT;
}

static const char* tech_title(int tech)
{
    return tech_discipline_name_get(tech);
}

static void tech_schematic_text(int tech, int degree, char* text, size_t size)
{
    char first[256] = "";
    char second[256] = "";

    schematic_ui_learned_schematic_component_names(tech, degree, first, second);
    snprintf(text, size, "%s: %s + %s", schematic_ui_learned_schematic_product_name(tech, degree), first, second);
}

static void tech_draw(int tech)
{
    int degree = tech_degree_get(who(), tech) + 1;
    char text[700];

    right_title(tech_title(tech));
    if (degree >= DEGREE_COUNT) {
        right_line(flip_color_good, "Everything learned");
        right_text(tech_discipline_description_get(tech));
        return;
    }

    snprintf(text, sizeof(text), "Next: %s", tech_degree_name_get(degree));
    right_line(flip_color_text, text);
    right_cost(tech_degree_cost_get(degree));
    right_need(stat_name(STAT_INTELLIGENCE), tech_degree_min_intelligence_get(degree), stat_level_get(who(), STAT_INTELLIGENCE));
    tech_schematic_text(tech, degree, text, sizeof(text));
    right_text(text);
    right_text(tech_discipline_description_get(tech));
}

static void tech_explain(int tech, char* text)
{
    int degree;
    char schematic[700];

    append(text, "%s", tech_discipline_description_get(tech));
    for (degree = DEGREE_NOVICE; degree < DEGREE_COUNT; degree++) {
        tech_schematic_text(tech, degree, schematic, sizeof(schematic));
        append(text,
            "\n\n%s%s (Intelligence %d)\n%s",
            tech_degree_name_get(degree),
            degree <= tech_degree_get(who(), tech) ? ", learned" : "",
            tech_degree_min_intelligence_get(degree),
            schematic);
    }
}

// ----- Magick -----

static int college_count(void)
{
    return COLLEGE_COUNT;
}

static const char* college_title(int college)
{
    return spell_college_name(college);
}

static void college_draw(int college)
{
    int level = spell_college_level_get(who(), college);
    int spell = college * MAX_SPELL_LEVEL + level;
    char text[80];

    right_title(college_title(college));
    if (level >= MAX_SPELL_LEVEL) {
        right_line(flip_color_good, "Every spell learned");
        right_text(spell_college_description(college));
        return;
    }

    snprintf(text, sizeof(text), "Next: %s", spell_name(spell));
    right_line(flip_color_text, text);
    right_cost(spell_cost(spell));
    right_need("level", spell_min_level(spell), stat_level_get(who(), STAT_LEVEL));
    right_need(stat_name(STAT_WILLPOWER), spell_min_willpower(spell), stat_level_get(who(), STAT_WILLPOWER));
    right_need(stat_name(STAT_INTELLIGENCE), spell_min_intelligence(spell), stat_level_get(who(), STAT_INTELLIGENCE));
    snprintf(text, sizeof(text), "Casting costs %d fatigue", spell_cast_cost(spell, who()));
    right_line(flip_color_text, text);
    right_text(spell_description(spell));
}

static void college_explain(int college, char* text)
{
    int level;

    append(text, "%s", spell_college_description(college));
    for (level = 0; level < MAX_SPELL_LEVEL; level++) {
        int spell = college * MAX_SPELL_LEVEL + level;

        append(text,
            "\n\n%s%s (level %d, Willpower %d)\n%s",
            spell_name(spell),
            level < spell_college_level_get(who(), college) ? ", learned" : "",
            spell_min_level(spell),
            spell_min_willpower(spell),
            spell_description(spell));
    }
}

// ----- Schemes: the game spends the points by itself -----

// One of them was left over from testing the game.
static bool is_real_scheme(int index)
{
    const char* name = NULL;

    charedit_scheme_get(index, &name);
    return name != NULL && strstr(name, "Test Scheme") == NULL;
}

static int real_scheme_count(void)
{
    int count = 0;
    int index;

    for (index = 0; index < charedit_scheme_count(); index++) {
        count += is_real_scheme(index);
    }

    return count;
}

// Its place in the window's list, from its place in ours.
static int scheme_place(int row)
{
    int index;

    for (index = 0; index < charedit_scheme_count(); index++) {
        if (is_real_scheme(index) && row-- == 0) {
            return index;
        }
    }

    return 0;
}

static int scheme_id(int index)
{
    const char* name;

    return charedit_scheme_get(scheme_place(index), &name);
}

static const char* scheme_title(int index)
{
    const char* name = "";

    charedit_scheme_get(scheme_place(index), &name);
    return name != NULL ? name : "";
}

static void scheme_value(int index, char* text, size_t size)
{
    snprintf(text, size, "%s", scheme_id(index) == auto_level_scheme_get(who()) ? "Chosen" : "");
}

// A rule is a list such as "dx 8, firearms 4": each up to there before the next.
static void append_steps(const char* rule, char* text)
{
    static char steps[TEXT_LENGTH];
    char* rest;
    char* step;
    const char* before = "";

    SDL_strlcpy(steps, rule, sizeof(steps));
    for (step = SDL_strtok_r(steps, ",", &rest); step != NULL; step = SDL_strtok_r(NULL, ",", &rest)) {
        char word[40];
        int value;
        const char* name;

        if (sscanf(step, " %39s %d", word, &value) != 2) {
            continue;
        }

        name = auto_level_word_name(word);
        append(text, "%s%s %d", before, name != NULL ? name : word, value);
        before = ", ";
    }
}

static void scheme_explain(int index, char* text)
{
    const char* rule = auto_level_scheme_rule(scheme_id(index));

    if (scheme_id(index) == 0 || rule == NULL) {
        append(text, "You spend the points yourself.");
        return;
    }

    append(text, "With every new level, the game spends the points by itself, in this order: ");
    append_steps(rule, text);
    append(text, ".");
}

static void scheme_draw(int index)
{
    static char text[TEXT_LENGTH];

    text[0] = '\0';
    scheme_explain(index, text);
    right_title(scheme_title(index));
    right_text(text);
}

static void scheme_choose(int index)
{
    auto_level_scheme_set(who(), scheme_id(index));
    charedit_refresh();
}

// ----- Details: what can't be changed here -----

typedef struct Detail {
    const char* name;
    int stat;
    int hint;
} Detail;

// Resistances aren't stats either.
#define DETAIL_RESISTANCE 1000
#define DETAIL_BACKGROUND 2000
#define DETAIL_RACE 2001

static const Detail details[] = {
    { "Race", DETAIL_RACE, 0 },
    { "Gender", STAT_GENDER, 0 },
    { "Age", STAT_AGE, 0 },
    { "Background", DETAIL_BACKGROUND, 0 },
    { "Level", STAT_LEVEL, 104 },
    { "Experience", STAT_EXPERIENCE_POINTS, 105 },
    { "Fate points", STAT_FATE_POINTS, 0 },
    { "Alignment", STAT_ALIGNMENT, 102 },
    { "Magick or tech", STAT_MAGICK_TECH_APTITUDE, 108 },
    { "Carry weight", STAT_CARRY_WEIGHT, 118 },
    { "Damage bonus", STAT_DAMAGE_BONUS, 119 },
    { "Armor bonus", STAT_AC_ADJUSTMENT, 120 },
    { "Speed", STAT_SPEED, 121 },
    { "Healing rate", STAT_HEAL_RATE, 122 },
    { "Poison recovery", STAT_POISON_RECOVERY, 123 },
    { "Reaction", STAT_REACTION_MODIFIER, 124 },
    { "Most followers", STAT_MAX_FOLLOWERS, 125 },
    { "Normal resistance", DETAIL_RESISTANCE + RESISTANCE_TYPE_NORMAL, 127 },
    { "Magick resistance", DETAIL_RESISTANCE + RESISTANCE_TYPE_MAGIC, 128 },
    { "Fire resistance", DETAIL_RESISTANCE + RESISTANCE_TYPE_FIRE, 129 },
    { "Poison resistance", DETAIL_RESISTANCE + RESISTANCE_TYPE_POISON, 130 },
    { "Electrical resistance", DETAIL_RESISTANCE + RESISTANCE_TYPE_ELECTRICAL, 131 },
};

static int detail_count(void)
{
    return (int)SDL_arraysize(details);
}

static const char* detail_name(int row)
{
    return details[row].name;
}

static bool has_background(void)
{
    return obj_field_int32_get(who(), OBJ_F_TYPE) == OBJ_TYPE_PC;
}

static void detail_value(int row, char* text, size_t size)
{
    int stat = details[row].stat;

    if (stat == DETAIL_RACE) {
        snprintf(text, size, "%s", race_name(stat_level_get(who(), STAT_RACE)));
    } else if (stat == STAT_GENDER) {
        snprintf(text, size, "%s", gender_name(stat_level_get(who(), STAT_GENDER)));
    } else if (stat == DETAIL_BACKGROUND) {
        SDL_strlcpy(text, has_background() ? background_description_get_name(background_text_get(who())) : "None", size);
    } else if (stat >= DETAIL_RESISTANCE) {
        snprintf(text, size, "%d%%", object_get_resistance(who(), stat - DETAIL_RESISTANCE, true));
    } else {
        snprintf(text, size, "%d", stat_level_get(who(), stat));
    }
}

static const char* detail_text(int row)
{
    switch (details[row].stat) {
    case DETAIL_BACKGROUND:
        return has_background() ? background_description_get_body(background_text_get(who())) : "Only the hero has one.";
    case DETAIL_RACE:
    case STAT_GENDER:
        return flip_hero_race_text(who());
    case STAT_AGE:
        return "In years. It grows as time goes by.";
    case STAT_FATE_POINTS:
        return "A fate point makes one thing go well for certain, such as the next hit or theft. Great deeds earn them.";
    default:
        return hint_body(details[row].hint);
    }
}

// Beside what one can see of somebody.
static void right_portrait(void)
{
    SDL_Rect picture = { RIGHT_X, right_y + 6, PORTRAIT_SIZE, PORTRAIT_SIZE };

    if (flip_portrait(&picture, portrait_get(who()))) {
        right_y += PORTRAIT_SIZE + 8;
    }
}

static void detail_draw(int row)
{
    char text[80];

    right_title(detail_name(row));
    if (details[row].stat == DETAIL_RACE || details[row].stat == STAT_GENDER || details[row].stat == STAT_AGE) {
        right_portrait();
    }

    if (details[row].stat == DETAIL_BACKGROUND && has_background()) {
        right_line(flip_color_text, background_description_get_name(background_text_get(who())));
    } else if (details[row].stat == STAT_EXPERIENCE_POINTS) {
        snprintf(text, sizeof(text), "Next level in %d", level_experience_points_to_next_level(who()));
        right_line(flip_color_text, text);
    }
    right_text(detail_text(row));
}

static void detail_explain(int row, char* text)
{
    append(text, "%s", detail_text(row));
}

// ----- What the tabs have in common -----

typedef struct TabInfo {
    int (*count)(void);
    const char* (*name)(int row);

    // Either a word on the right of the row, or how many of so many dots.
    void (*value)(int row, char* text, size_t size);
    int (*level)(int64_t obj, int row);
    int levels;

    void (*draw)(int row);
    void (*explain)(int row, char* text);

    // Leave out if points can't be spent here.
    void (*change)(int row, bool more);
    bool (*can_take_back)(int row);
} TabInfo;

static const TabInfo tabs[TAB_COUNT] = {
    [TAB_ABILITIES] = {
        .count = ability_count,
        .name = ability_name,
        .value = ability_value,
        .draw = ability_draw,
        .explain = ability_explain,
        .change = charedit_row_change,
        .can_take_back = charedit_row_can_take_back,
    },
    [TAB_SKILLS] = {
        .count = skill_count,
        .name = skill_title,
        .value = skill_value,
        .draw = skill_draw,
        .explain = skill_explain,
        .change = charedit_skill_change,
        .can_take_back = charedit_skill_can_take_back,
    },
    [TAB_TECH] = {
        .count = tech_count,
        .name = tech_title,
        .level = tech_degree_get,
        .levels = DEGREE_COUNT - 1,
        .draw = tech_draw,
        .explain = tech_explain,
        .change = charedit_tech_change,
        .can_take_back = charedit_tech_can_take_back,
    },
    [TAB_MAGICK] = {
        .count = college_count,
        .name = college_title,
        .level = spell_college_level_get,
        .levels = MAX_SPELL_LEVEL,
        .draw = college_draw,
        .explain = college_explain,
        .change = charedit_college_change,
        .can_take_back = charedit_college_can_take_back,
    },
    [TAB_SCHEME] = {
        .count = real_scheme_count,
        .name = scheme_title,
        .value = scheme_value,
        .draw = scheme_draw,
        .explain = scheme_explain,
    },
    [TAB_DETAILS] = {
        .count = detail_count,
        .name = detail_name,
        .value = detail_value,
        .draw = detail_draw,
        .explain = detail_explain,
    },
};

// ----- Buttons -----

static void change(bool more)
{
    if (charedit_can_change() && tabs[tab].change != NULL) {
        tabs[tab].change(selected(), more);
        flip_redraw();
    }
}

static void start_repeating(FlipButton button)
{
    repeating = (Repeating) { button, who(), tab, selected() };
    repeats = true;
    repeat_in = REPEAT_WAIT;
}

static bool is_still_repeating(void)
{
    return flip_pad.held[repeating.button]
        && repeating.obj == who()
        && repeating.tab == tab
        && repeating.row == selected();
}

// While the button is held, until nothing changes any more.
static void change_again(void)
{
    int before = unspent();

    if (repeating.button == FLIP_Y && !tabs[tab].can_take_back(selected())) {
        repeats = false;
        return;
    }

    change(repeating.button == FLIP_A);
    if (unspent() == before) {
        repeats = false;
    }
}

static void tick(float seconds)
{
    // A follower whose sheet this is may leave or die.
    if (!mainmenu_ui_is_active() && !flip_party_has(who())) {
        charedit_close();
        return;
    }

    if (!repeats) {
        return;
    }

    if (!is_still_repeating()) {
        repeats = false;
        return;
    }

    repeat_in -= seconds;
    if (repeat_in <= 0) {
        repeat_in = REPEAT_EVERY;
        change_again();
    }
}

static void leave(void)
{
    repeats = false;
}

static void explain(void)
{
    static char text[TEXT_LENGTH];

    text[0] = '\0';
    tabs[tab].explain(selected(), text);
    flip_reader_open(tabs[tab].name(selected()), text);
}

static bool in_menu(void)
{
    return mainmenu_ui_is_active();
}

// Whether a point has been spent on this new hero.
static bool has_spent(void)
{
    int index;
    int row;

    for (index = 0; index < TAB_COUNT; index++) {
        for (row = 0; tabs[index].can_take_back != NULL && row < tabs[index].count(); row++) {
            if (tabs[index].can_take_back(row)) {
                return true;
            }
        }
    }

    return false;
}

static void next_step(void)
{
    mainmenu_ui_press_button(0);
}

static void step_before(void)
{
    mainmenu_ui_back();
    flip_hero_bring_back();
}

// In the menus the sheet is one step of making a hero. In the game it's a
// window like the others.
static void go_on(void)
{
    char title[60];

    if (!in_menu()) {
        charedit_close();
    } else if (unspent() > 0) {
        snprintf(title, sizeof(title), unspent() == 1 ? "%d point left to spend" : "%d points left to spend", unspent());
        flip_ask(title, "You can also spend them later: Select, Character.", "Spend them now", "Go on", next_step);
    } else {
        next_step();
    }
}

static void go_back(void)
{
    if (!in_menu()) {
        charedit_close();
    } else if (has_spent()) {
        flip_ask("Back to name and race?", "The points you've spent are given back, and you spend them again.", "Stay here", "Go back", step_before);
    } else {
        step_before();
    }
}

static void show_other(int by)
{
    int64_t obj = flip_party_next(who(), by);

    if (obj != who()) {
        repeats = false;
        charedit_close();
        flip_window_open_sheet(obj);
    }
}

static void press_a(void)
{
    if (tab == TAB_SCHEME && charedit_can_change()) {
        scheme_choose(selected());
    } else if (tabs[tab].change != NULL) {
        change(true);
        start_repeating(FLIP_A);
    }
}

static void show_tab(int by);

static bool press(FlipButton button)
{
    flip_redraw();

    switch (button) {
    case FLIP_A:
        press_a();
        break;
    case FLIP_Y:
        if (tabs[tab].change != NULL) {
            change(false);
            start_repeating(FLIP_Y);
        }
        break;
    case FLIP_X:
        explain();
        break;
    case FLIP_B:
        go_back();
        break;
    case FLIP_START:
        go_on();
        break;
    case FLIP_L1:
    case FLIP_R1:
        // There are no other windows yet while a hero is made.
        if (in_menu()) {
            show_tab(button == FLIP_L1 ? -1 : 1);
        } else {
            flip_window_switch(FLIP_WINDOW_CHARACTER, button == FLIP_L1 ? -1 : 1);
        }
        break;
    case FLIP_L2:
    case FLIP_R2:
        if (!in_menu()) {
            show_other(button == FLIP_L2 ? -1 : 1);
        }
        break;
    default:
        break;
    }

    return true;
}

// There are sixty of them, and a follower's own is somewhere in the middle.
static void go_to_chosen_scheme(void)
{
    int index;

    for (index = 0; index < tabs[TAB_SCHEME].count(); index++) {
        if (scheme_id(index) == auto_level_scheme_get(who())) {
            lists[TAB_SCHEME].selected = index;
        }
    }
}

static void show_tab(int by)
{
    tab = (tab + by + TAB_COUNT) % TAB_COUNT;
    if (tab == TAB_SCHEME) {
        go_to_chosen_scheme();
    }
    repeats = false;
    flip_redraw();
}

static void step(int dx, int dy)
{
    // Why the last point couldn't be spent is old news on another row.
    flip_notice_dismiss();

    if (dx != 0) {
        show_tab(dx);
    } else if (flip_list_step(&(lists[tab]), tabs[tab].count(), dy)) {
        repeats = false;
    }
}

// ----- Drawing -----

static void who_name(char* name, size_t size)
{
    char examined[1000] = "";

    if (obj_field_int32_get(who(), OBJ_F_TYPE) == OBJ_TYPE_PC) {
        flip_hero_name(who(), name, size);
    } else {
        object_examine(who(), player_get_local_pc_obj(), examined);
        SDL_strlcpy(name, examined, size);
    }
}

static bool has_company(void)
{
    return !in_menu() && flip_party_next(who(), 1) != who();
}

static void draw_name(void)
{
    char name[60];
    char text[100];
    int x = FLIP_PAGE_MARGIN;
    int points = unspent();
    int width;

    snprintf(text, sizeof(text), points == 1 ? "%d point to spend" : "%d points to spend", points);
    width = flip_text_width(FLIP_TEXT_READ, text);
    flip_text(640 - FLIP_PAGE_MARGIN - width, NAME_Y, FLIP_TEXT_READ, points > 0 ? flip_color_gold : flip_color_muted, text);

    if (has_company()) {
        x = flip_button(x, NAME_Y, FLIP_TEXT_READ, FLIP_L2) + 4;
        x = flip_button(x, NAME_Y, FLIP_TEXT_READ, FLIP_R2) + 10;
    }

    who_name(name, sizeof(name));
    snprintf(text, sizeof(text), "%s, level %d", name, stat_level_get(who(), STAT_LEVEL));
    flip_text_fitted(x, NAME_Y, 640 - FLIP_PAGE_MARGIN - width - 16 - x, FLIP_TEXT_READ, flip_color_text, text);
}

static void draw_dots(int right, int y, int level, int levels)
{
    int index;

    for (index = 0; index < levels; index++) {
        SDL_Rect dot = { right - (levels - index) * 15, y, 11, 11 };
        SDL_Color empty = { 74, 56, 38, 255 };

        flip_fill_round(&dot, 5, index < level ? flip_color_gold : empty);
    }
}

static void draw_row(int index, const SDL_Rect* row)
{
    const TabInfo* info = &(tabs[tab]);
    int right = row->x + row->w - 10;
    char value[60] = "";

    if (index == selected()) {
        flip_focus(row);
    }

    if (info->level != NULL) {
        draw_dots(right, row->y + (ROW_HEIGHT - 11) / 2, info->level(who(), index), info->levels);
        right -= info->levels * 15;
    } else {
        int room = right - row->x - 26 - flip_text_width(FLIP_TEXT_READ, info->name(index));

        info->value(index, value, sizeof(value));
        right -= SDL_min(flip_text_width(FLIP_TEXT_READ, value), room);
        flip_text_fitted(right, row->y + 1, room, FLIP_TEXT_READ, flip_color_gold, value);
    }

    flip_text_fitted(row->x + 10, row->y + 1, right - row->x - 18, FLIP_TEXT_READ, flip_color_text, info->name(index));
}

static void draw_list(void)
{
    SDL_Rect area = { FLIP_PAGE_MARGIN, LIST_Y, LIST_WIDTH, ROWS_SHOWN * ROW_HEIGHT };
    FlipList* list = &(lists[tab]);
    int count = tabs[tab].count();
    int index;

    flip_list_follow(list, count, ROWS_SHOWN);
    for (index = list->first; index < SDL_min(count, list->first + ROWS_SHOWN); index++) {
        SDL_Rect row = { area.x, area.y + (index - list->first) * ROW_HEIGHT, area.w - 10, ROW_HEIGHT };

        draw_row(index, &row);
    }
    flip_list_scrollbar(&area, list, count, ROWS_SHOWN);
}

static void draw_hints(void)
{
    bool can_spend = charedit_can_change() && tabs[tab].change != NULL;
    bool learns = tab == TAB_TECH || tab == TAB_MAGICK;
    const char* a = "";
    const char* y = "";

    if (can_spend) {
        a = unspent() == 0 ? "" : (learns ? "Learn" : "Add");
        y = tabs[tab].can_take_back(selected()) ? "Take back" : "";
    } else if (tab == TAB_SCHEME && charedit_can_change()) {
        a = "Choose";
    }

    flip_page_hints((FlipHint[]) {
        { FLIP_A, a },
        { FLIP_Y, y },
        { FLIP_X, "Explain" },
        { FLIP_START, in_menu() ? "Go on" : "" },
        { FLIP_B, in_menu() ? "Back" : "Close" },
        { 0, NULL },
    });
}

static void draw(void)
{
    if (in_menu()) {
        flip_page_begin("Spend your points", NULL);
    } else {
        flip_page_begin_window(FLIP_WINDOW_CHARACTER);
    }

    // Not over the rows, which say what's missing.
    flip_notice_place_beside(RIGHT_X, RIGHT_WIDTH);
    draw_name();
    flip_page_tabs(TABS_Y, tab_names, TAB_COUNT, tab);
    draw_list();
    if (selected() < tabs[tab].count()) {
        tabs[tab].draw(selected());
    }
    draw_hints();
}

static void guide(void)
{
    flip_guide_dpad("Move, left and right to another part");
    if (charedit_can_change() && tabs[tab].change != NULL) {
        flip_guide_button(FLIP_A, "Spend a point on it", "And more");
        flip_guide_button(FLIP_Y, "Take the point back", "And more");
    } else if (charedit_can_change() && tab == TAB_SCHEME) {
        flip_guide_button(FLIP_A, "Choose it", NULL);
    }
    flip_guide_button(FLIP_X, "Explain it", NULL);
    if (in_menu()) {
        flip_guide_pair(FLIP_L1, FLIP_R1, "Another part", NULL);
        flip_guide_button(FLIP_START, "Go on", NULL);
        flip_guide_button(FLIP_B, "Back", NULL);
        return;
    }

    flip_guide_pair(FLIP_L1, FLIP_R1, "Inventory, logbook, map...", NULL);
    flip_guide_pair(FLIP_L2, FLIP_R2, "Your followers", NULL);
    flip_guide_button(FLIP_B, "Close", NULL);
}

static void describe(char* text, size_t size)
{
    char value[60] = "";
    char use[80] = "";

    if (tab == TAB_SKILLS) {
        skill_worth(selected(), use, sizeof(use));
    }
    if (tabs[tab].level != NULL) {
        snprintf(value, sizeof(value), "%d", tabs[tab].level(who(), selected()));
    } else {
        tabs[tab].value(selected(), value, sizeof(value));
    }

    SDL_snprintf(text,
        size,
        "tab=%s count=%d row=%d focus=%s value=%s points=%d use=%s",
        tab_names[tab],
        tabs[tab].count(),
        selected(),
        tabs[tab].name(selected()),
        value,
        unspent(),
        use);
}

const FlipLayer flip_character_layer = {
    .name = "character",
    .still = FLIP_STILL_IN_FIGHT,
    .active = charedit_is_created,
    .view = FLIP_VIEW_WHOLE,
    .stick_steps = true,
    .leave = leave,
    .press = press,
    .step = step,
    .tick = tick,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
