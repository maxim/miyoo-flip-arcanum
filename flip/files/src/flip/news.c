#include "flip/news.h"

#include <string.h>

#include "flip/describe.h"
#include "flip/flip.h"
#include "flip/grounds.h"
#include "flip/items.h"
#include "flip/layer.h"
#include "flip/log.h"
#include "flip/notice.h"
#include "flip/paint.h"
#include "flip/panels.h"
#include "flip/party.h"
#include "game/area.h"
#include "game/item.h"
#include "game/player.h"
#include "game/quest.h"
#include "game/stat.h"
#include "ui/intgame.h"

// A quest is told in a few words. The rest is in the logbook.
#define SUBJECT_LENGTH 90

#define LOOK_SECONDS 0.25f

#define HEARD "You've heard of a quest"

static void tell(SDL_Color color, const char* text)
{
    flip_log_message(text);
    flip_notice_add_important(color, text);
}

// ----- Quests, places and deaths -----

// Cuts it between two words.
static void shorten(char* text)
{
    char* end;

    if (strlen(text) <= SUBJECT_LENGTH) {
        return;
    }

    text[SUBJECT_LENGTH] = '\0';
    end = strrchr(text, ' ');
    strcpy(end != NULL ? end : text + SUBJECT_LENGTH - 3, "...");
}

void flip_news_quest(int64_t pc_obj, int quest, int old_state, int state)
{
    const char* what;
    SDL_Color color = flip_color_gold;
    char subject[1000] = "";
    char text[200];

    if (!flip_enabled() || pc_obj != player_get_local_pc_obj() || state == old_state) {
        return;
    }

    switch (state) {
    case QUEST_STATE_MENTIONED:
        what = HEARD;
        break;
    case QUEST_STATE_ACCEPTED:
        what = "New quest";
        break;
    case QUEST_STATE_ACHIEVED:
        what = "Quest done, go and tell";
        break;
    case QUEST_STATE_COMPLETED:
        what = "Quest finished";
        color = flip_color_good;
        break;
    case QUEST_STATE_OTHER_COMPLETED:
        what = "Somebody else finished";
        break;
    case QUEST_STATE_BOTCHED:
        what = "Quest failed";
        color = flip_color_poor;
        break;
    default:
        return;
    }

    quest_copy_description(pc_obj, quest, subject, sizeof(subject));
    shorten(subject);

    // Often one is offered and taken in the same talk.
    if (state == QUEST_STATE_ACCEPTED) {
        SDL_snprintf(text, sizeof(text), HEARD ": %s", subject);
        flip_notice_take_back(text);
    }

    SDL_snprintf(text, sizeof(text), "%s: %s", what, subject);
    tell(color, text);
}

void flip_news_place(int area)
{
    char text[200];

    if (flip_enabled() && !area_is_unnamed(area) && area_get_name(area) != NULL) {
        SDL_snprintf(text, sizeof(text), "New on the map: %s", area_get_name(area));
        tell(flip_color_gold, text);
    }
}

void flip_news_death(int64_t victim_obj)
{
    char name[80];
    char text[120];

    if (!flip_enabled() || victim_obj == player_get_local_pc_obj() || !flip_party_has(victim_obj)) {
        return;
    }

    flip_describe_name(victim_obj, name, sizeof(name));
    SDL_snprintf(text, sizeof(text), "%s is dead!", name);
    tell(flip_color_poor, text);
}

// It goes when the page does, unlike what's important.
void flip_news_built(int64_t builder_obj, int64_t item_obj, int count)
{
    char who[80] = "You";
    char name[FLIP_ITEM_NAME_LENGTH];
    char text[250];

    if (!flip_enabled()) {
        return;
    }

    if (builder_obj != player_get_local_pc_obj()) {
        flip_describe_name(builder_obj, who, sizeof(who));
    }
    flip_describe_name(item_obj, name, sizeof(name));
    SDL_snprintf(text, sizeof(text), count > 1 ? "%s built: %s (%d)" : "%s built: %s", who, name, count);
    flip_log_message(text);
    flip_notice_add(flip_color_good, text);
}

void flip_news_taken(int64_t owner_obj, int64_t item_obj)
{
    char name[FLIP_ITEM_NAME_LENGTH];
    char text[FLIP_ITEM_NAME_LENGTH + 40];

    if (flip_enabled() && owner_obj == player_get_local_pc_obj() && obj_field_int32_get(item_obj, OBJ_F_TYPE) == OBJ_TYPE_WRITTEN) {
        flip_describe_name(item_obj, name, sizeof(name));
        SDL_snprintf(text, sizeof(text), "Something to read: %s", name);
        tell(flip_color_gold, text);
    }
}

void flip_news_left(int64_t owner_obj, int64_t item_obj)
{
    char name[FLIP_ITEM_NAME_LENGTH];
    char text[FLIP_ITEM_NAME_LENGTH + 40];

    if (!flip_enabled() || !flip_party_has(owner_obj)) {
        return;
    }

    if (obj_field_int32_get(item_obj, OBJ_F_TYPE) == OBJ_TYPE_GOLD) {
        SDL_snprintf(name, sizeof(name), "%d gold", item_gold_get(item_obj));
    } else {
        flip_describe_name(item_obj, name, sizeof(name));
    }

    SDL_snprintf(text, sizeof(text), "Left on the ground: %s", name);
    tell(flip_color_gold, text);
}

void flip_news_fate_point(int64_t pc_obj)
{
    char text[80];

    if (flip_enabled() && pc_obj == player_get_local_pc_obj()) {
        SDL_snprintf(text, sizeof(text), "You earned a fate point. You have %d.", stat_base_get(pc_obj, STAT_FATE_POINTS));
        tell(flip_color_good, text);
    }
}

bool flip_news_has(FlipNews news)
{
    switch (news) {
    case FLIP_NEWS_CHARACTER:
        return intgame_primary_button_is_lit(UI_PRIMARY_BUTTON_CHAR);
    case FLIP_NEWS_LOGBOOK:
        return intgame_primary_button_is_lit(UI_PRIMARY_BUTTON_LOGBOOK);
    case FLIP_NEWS_MAP:
        return intgame_primary_button_is_lit(UI_PRIMARY_BUTTON_WORLDMAP);
    default:
        return false;
    }
}

// ----- What changes hands in a conversation -----

// So many of one name that one of the party has.
typedef struct Thing {
    int64_t owner_obj;
    char name[FLIP_ITEM_NAME_LENGTH];
    int count;
} Thing;

// What a pack, a body and the hotkeys can hold, for all of them.
#define MOST_THINGS (FLIP_PARTY_MAX * 140)

// The game takes from the hero's followers, too.
typedef struct Holdings {
    int64_t members[FLIP_PARTY_MAX];
    int gold[FLIP_PARTY_MAX];
    int member_count;
    Thing things[MOST_THINGS];
    int thing_count;
    Uint64 mark;
} Holdings;

// What they had when we looked last.
static Holdings before;
static Holdings now;
static bool is_watching;
static float seconds_waited;

static Thing* find_thing(Holdings* holdings, int64_t owner_obj, const char* name)
{
    int index;

    for (index = 0; index < holdings->thing_count; index++) {
        Thing* thing = &(holdings->things[index]);

        if (thing->owner_obj == owner_obj && strcmp(thing->name, name) == 0) {
            return thing;
        }
    }

    return NULL;
}

static void add_thing(Holdings* holdings, int64_t owner_obj, int64_t item_obj)
{
    char name[FLIP_ITEM_NAME_LENGTH];
    Thing* thing;
    int quantity_field;

    flip_describe_name(item_obj, name, sizeof(name));
    thing = find_thing(holdings, owner_obj, name);

    if (thing == NULL) {
        if (holdings->thing_count == MOST_THINGS) {
            return;
        }
        thing = &(holdings->things[holdings->thing_count++]);
        thing->owner_obj = owner_obj;
        thing->count = 0;
        SDL_strlcpy(thing->name, name, sizeof(thing->name));
    }

    thing->count += item_stack_fields_get(item_obj, &quantity_field) != -1
        ? obj_field_int32_get(item_obj, quantity_field)
        : 1;
}

static void add_member(Holdings* holdings, int64_t member_obj)
{
    int64_t* items;
    int count = item_list_get(member_obj, &items);
    int index;

    // Gold is counted for itself, and what a script hides isn't news.
    for (index = 0; index < count; index++) {
        if (obj_field_int32_get(items[index], OBJ_F_TYPE) != OBJ_TYPE_GOLD && !flip_item_is_hidden(items[index])) {
            add_thing(holdings, member_obj, items[index]);
        }
    }
    if (count > 0) {
        item_list_free(items);
    }
}

static Uint64 party_mark(void)
{
    int64_t members[FLIP_PARTY_MAX];
    int count = flip_party(members);
    Uint64 mark = 0;
    int index;

    for (index = 0; index < count; index++) {
        mark = mark * 31 + flip_items_mark(members[index]);
        mark = mark * 31 + (Uint64)item_gold_get(members[index]);
    }

    return mark;
}

static void take_stock(Holdings* holdings)
{
    int index;

    holdings->mark = party_mark();
    holdings->thing_count = 0;
    holdings->member_count = flip_party(holdings->members);

    for (index = 0; index < holdings->member_count; index++) {
        holdings->gold[index] = item_gold_get(holdings->members[index]);
        add_member(holdings, holdings->members[index]);
    }
}

static bool has_member(const Holdings* holdings, int64_t obj)
{
    int index;

    for (index = 0; index < holdings->member_count; index++) {
        if (holdings->members[index] == obj) {
            return true;
        }
    }

    return false;
}

// Whoever joins or leaves brings or takes along what's their own.
static bool stays(int64_t member_obj)
{
    return has_member(&before, member_obj) && has_member(&now, member_obj);
}

static int count_of(const Holdings* holdings, const char* name)
{
    int count = 0;
    int index;

    for (index = 0; index < holdings->thing_count; index++) {
        const Thing* thing = &(holdings->things[index]);

        if (stays(thing->owner_obj) && strcmp(thing->name, name) == 0) {
            count += thing->count;
        }
    }

    return count;
}

static int gold_of(const Holdings* holdings)
{
    int gold = 0;
    int index;

    for (index = 0; index < holdings->member_count; index++) {
        if (stays(holdings->members[index])) {
            gold += holdings->gold[index];
        }
    }

    return gold;
}

// Whether an earlier one in the list has this name, too.
static bool is_named_before(const Holdings* holdings, int index)
{
    int earlier;

    for (earlier = 0; earlier < index; earlier++) {
        if (strcmp(holdings->things[earlier].name, holdings->things[index].name) == 0) {
            return true;
        }
    }

    return false;
}

static void write_thing(char* text, size_t size, const char* name, int count)
{
    char thing[FLIP_ITEM_NAME_LENGTH + 20];

    SDL_snprintf(thing, sizeof(thing), count > 1 ? "%s%s (%d)" : "%s%s", text[0] != '\0' ? ", " : "", name, count);
    SDL_strlcat(text, thing, size);
}

// What there is more of in `more` than in `less`.
static void list_difference(const Holdings* more, const Holdings* less, char* text, size_t size)
{
    int gold = gold_of(more) - gold_of(less);
    int index;

    if (gold > 0) {
        SDL_snprintf(text, size, "%d gold", gold);
    }

    for (index = 0; index < more->thing_count; index++) {
        const char* name = more->things[index].name;
        int difference = count_of(more, name) - count_of(less, name);

        if (difference > 0 && !is_named_before(more, index)) {
            write_thing(text, size, name, difference);
        }
    }
}

static void tell_things(SDL_Color color, const char* what, const char* things)
{
    char text[250];

    if (things[0] != '\0') {
        SDL_snprintf(text, sizeof(text), "%s: %s", what, things);
        tell(color, text);
    }
}

static void look(void)
{
    char got[220] = "";
    char gave[220] = "";

    if (party_mark() == before.mark) {
        return;
    }

    take_stock(&now);
    list_difference(&now, &before, got, sizeof(got));
    list_difference(&before, &now, gave, sizeof(gave));
    tell_things(flip_color_gold, "You gave", gave);
    tell_things(flip_color_good, "You got", got);
    before = now;
}

void flip_news_talk_begins(void)
{
    if (!flip_enabled()) {
        return;
    }

    // Right after another talk, which may have ended with a gift.
    if (is_watching) {
        look();
    } else {
        take_stock(&before);
    }
    is_watching = true;
}

void flip_news_tick(float seconds)
{
    if (flip_layer_scene() != &flip_conversation_layer) {
        // The last words may have been about a gift, too. What comes after them,
        // such as buying something, isn't news.
        if (is_watching) {
            look();
        }
        is_watching = false;
        return;
    }

    // Back from a shop, for instance.
    if (!is_watching) {
        flip_news_talk_begins();
        return;
    }

    seconds_waited += seconds;
    if (seconds_waited >= LOOK_SECONDS) {
        seconds_waited = 0.0f;
        look();
    }
}

void flip_news_reset(void)
{
    is_watching = false;
}
