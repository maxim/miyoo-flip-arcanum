#include "flip/guide.h"

#include "flip/fight.h"
#include "flip/panels.h"
#include "flip/weapons.h"
#include "game/combat.h"

// What the buttons do in the world, for world.c.

static void tell_fight(void)
{
    flip_guide_left_stick("Walk");
    flip_guide_dpad("Whom to attack, and where");
    flip_guide_button(FLIP_A, "Attack, or do what fits", NULL);
    flip_guide_button(FLIP_B, "Stop", NULL);
    flip_guide_button(FLIP_Y, "End your turn", NULL);
}

static void tell_calm(void)
{
    flip_guide_left_stick("Walk, all the way to run");
    flip_guide_button(FLIP_A, flip_in_combat() ? "Attack, or do what fits" : "Talk, open, take, use", NULL);
    flip_guide_button(FLIP_B, "Stop, step back", NULL);
    if (flip_in_combat()) {
        flip_guide_button(FLIP_Y, "Put away the weapon", NULL);
    } else {
        flip_guide_button(FLIP_Y, "Fight an enemy in sight", "Get ready to fight");
    }
}

// In real time the D-pad walks, unless R2 is held.
static void tell_weapons(void)
{
    if (flip_weapon_loads_by_hand()) {
        flip_guide_button(FLIP_R2, "Load the gun", "Next weapon");
    } else {
        flip_guide_button(FLIP_R2, "Next weapon", NULL);
    }

    if (flip_in_combat() && !flip_fight_is_on()) {
        flip_guide_dpad("Walk. With R2 held: where to hit");
    }
}

void flip_guide_world(void)
{
    const char* quick = flip_quick_action_name();

    if (combat_turn_based_is_active()) {
        tell_fight();
    } else {
        tell_calm();
    }

    flip_guide_button(FLIP_X, "Inventory", NULL);
    flip_guide_button(FLIP_L1, "Next target", "Show all names");
    flip_guide_button(FLIP_R1, "Actions", "Slower pointer");
    flip_guide_button(FLIP_L2, quick[0] != '\0' ? quick : "Quick action", "Choose it");
    tell_weapons();
    flip_guide_right_stick("Look around, point");
    flip_guide_pair(FLIP_L3, FLIP_R3, "Zoom out, zoom in", NULL);
    flip_guide_button(FLIP_SELECT, "Quick panels", "This guide");
    flip_guide_with_select(FLIP_L1, "Map");
    flip_guide_with_select(FLIP_R2, "Save");
    flip_guide_with_select(FLIP_L2, "Load the last save");
    flip_guide_button(FLIP_START, "Menu", NULL);
}
