#include "flip/party.h"

#include "game/obj.h"
#include "game/object.h"
#include "game/player.h"

int flip_followers(int64_t* followers)
{
    ObjectList list;
    ObjectNode* node;
    int count = 0;

    object_list_followers(player_get_local_pc_obj(), &list);
    for (node = list.head; node != NULL && count < FLIP_MAX_FOLLOWERS; node = node->next) {
        followers[count++] = node->obj;
    }
    object_list_destroy(&list);

    return count;
}

int flip_party(int64_t* members)
{
    members[0] = player_get_local_pc_obj();
    return 1 + flip_followers(members + 1);
}

bool flip_party_has(int64_t obj)
{
    int64_t members[FLIP_PARTY_MAX];
    int count = flip_party(members);
    int index;

    for (index = 0; index < count; index++) {
        if (members[index] == obj) {
            return true;
        }
    }

    return false;
}

int64_t flip_party_next(int64_t obj, int by)
{
    int64_t members[FLIP_PARTY_MAX];
    int count = flip_party(members);
    int index;

    for (index = 0; index < count; index++) {
        if (members[index] == obj) {
            return members[(index + by + count) % count];
        }
    }

    return members[0];
}
