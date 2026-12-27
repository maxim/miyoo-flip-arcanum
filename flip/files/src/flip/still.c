#include "flip/still.h"

#include "flip/fight.h"
#include "flip/layer.h"
#include "flip/opening.h"
#include "game/combat.h"
#include "game/timeevent.h"

static bool is_still;

static bool wants_still(void)
{
    if (flip_opening_holds()) {
        return true;
    }

    switch (flip_layer_still()) {
    case FLIP_STILL_ALWAYS:
        return true;
    case FLIP_STILL_IN_FIGHT:
        return flip_in_combat() && !combat_turn_based_is_active();
    default:
        return false;
    }
}

// The engine counts how often it was told to pause, so each pause of ours has
// to end exactly once.
void flip_still_tick(void)
{
    bool wanted = wants_still();

    if (wanted == is_still) {
        return;
    }

    is_still = wanted;
    if (is_still) {
        timeevent_pause();
    } else {
        timeevent_unpause();
    }
}

bool flip_is_still(void)
{
    return is_still;
}
