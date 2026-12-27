#include "flip/windows.h"

#include "flip/layer.h"
#include "game/obj.h"
#include "game/player.h"
#include "game/uap.h"
#include "ui/charedit_ui.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "ui/logbook_ui.h"
#include "ui/schematic_ui.h"
#include "ui/wmap_ui.h"

void flip_window_open_sheet(int64_t obj)
{
    bool may_spend = obj == player_get_local_pc_obj() || uap_fixes_enabled();

    charedit_open(obj, may_spend ? CHAREDIT_MODE_ACTIVE : CHAREDIT_MODE_PASSIVE);
}

void flip_window_open(FlipWindow window)
{
    int64_t pc_obj = player_get_local_pc_obj();

    // Most of the engine's functions close a window that's already open.
    if (flip_window_is_open(window)) {
        return;
    }

    switch (window) {
    case FLIP_WINDOW_INVENTORY:
        inven_ui_open(pc_obj, OBJ_HANDLE_NULL, INVEN_UI_MODE_INVENTORY);
        break;
    case FLIP_WINDOW_CHARACTER:
        flip_window_open_sheet(pc_obj);
        break;
    case FLIP_WINDOW_LOGBOOK:
        logbook_ui_open(pc_obj);
        break;
    case FLIP_WINDOW_SCHEMATICS:
        schematic_ui_toggle(pc_obj, pc_obj);
        break;
    case FLIP_WINDOW_MAP:
        wmap_ui_open();
        break;
    default:
        break;
    }

    flip_redraw();
}

bool flip_window_is_open(FlipWindow window)
{
    switch (window) {
    case FLIP_WINDOW_INVENTORY:
        return inven_ui_is_created();
    case FLIP_WINDOW_CHARACTER:
        return charedit_is_created();
    case FLIP_WINDOW_LOGBOOK:
        return logbook_ui_is_created();
    case FLIP_WINDOW_SCHEMATICS:
        return intgame_mode_get() == INTGAME_MODE_SCHEMATIC;
    case FLIP_WINDOW_MAP:
        return wmap_ui_is_created();
    default:
        return false;
    }
}

void flip_window_close_all(void)
{
    inven_ui_destroy();
    charedit_close();
    logbook_ui_close();
    schematic_ui_close();
    wmap_ui_close();
    flip_redraw();
}

void flip_window_switch(FlipWindow from, int by)
{
    int window = from;

    flip_window_close_all();
    do {
        window = (window + by + FLIP_WINDOW_COUNT) % FLIP_WINDOW_COUNT;
        flip_window_open(window);
    } while (!flip_window_is_open(window) && window != (int)from);
}
