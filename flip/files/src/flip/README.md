# The Flip layer

Our buttons and screens for the Miyoo Flip. It's off unless `ARC_FLIP_PAD` is set. The rest of the engine includes `flip.h` and nothing else.

The engine draws its 800×600 picture as always. `view.c` decides which part of it the 640×480 screen shows, and layers draw on top in the screen's own pixels.

## Layers

A layer is one file with one `FlipLayer` (`layer.h`): functions for buttons, time and drawing. Leave out what you don't need. The topmost layer gets all the input.

- **Grounds** follow what the game shows by itself: the world, a conversation, a window. `grounds.c` lists them from top to bottom, and the first one that's `active` counts.
- **Open layers** are our own panels on top of a ground. `flip_layer_open` and `flip_layer_close` are all it takes. Closing one always returns to what was beneath, and a panel closes with its ground.

This works inside the engine's own loops too (menus, questions), because input comes in with every `tig_ping`. So your functions may call engine functions that show a box and wait for an answer.

### Buttons

| Function | When |
|---|---|
| `press` | At once. Return true if you take the button |
| `tap`, `hold`, `release` | Let go quickly; still down after 0.24 s; let go after that. Only for buttons that `press` took |
| `step(dx, dy)` | The D-pad, repeating. With `.stick_steps`, the left stick too |
| `tick(seconds)` | Every frame. `flip_pad.left` and `.right` are the sticks, `flip_pad.held[]` the buttons |

For Select + L1: in `press(FLIP_L1)`, check `flip_pad.held[FLIP_SELECT]` and call `flip_button_used(FLIP_SELECT)`, so Select doesn't count as tapped as well.

## A new panel

```c
#include "flip/layer.h"
#include "flip/paint.h"

static int row;

static void enter(void) { row = 0; }

static bool press(FlipButton button)
{
    if (button == FLIP_B) {
        flip_layer_close(&flip_orders_layer);
    }

    return true; // nothing gets through to the world
}

static void step(int dx, int dy)
{
    (void)dx;
    row = SDL_clamp(row + dy, 0, 4);
    flip_redraw(); // draw is called only when something asks for it
}

static void draw(void)
{
    SDL_Rect panel = { 100, 80, 440, 300 };

    flip_dim();
    flip_panel(&panel);
    flip_text(120, 96, FLIP_TEXT_TITLE, flip_color_gold, "Orders");
}

const FlipLayer flip_orders_layer = {
    .name = "orders",
    .stick_steps = true,
    .enter = enter,
    .press = press,
    .step = step,
    .draw = draw,
};
```

Every `.c` file in this folder is built by itself. `sampler.c` is a complete one that uses everything in `paint.h`, `question.c` a small one.

`enter` also runs when the panel comes back on top after something covered it. If it shouldn't start over then, set it up where you open it.

A ground is never opened, so it gets no `closed`. If it keeps anything about what it showed, let `leave` ask its own `active` and forget it when that's false. That isn't enough if the game closes it while the guide covers it: `leave` doesn't run again then. So `enter` has to check that it's still about the same thing, as in `reading.c` and `loot.c`.

`.still` holds the world while the layer is open: `FLIP_STILL_IN_FIGHT` only in a real-time fight, for panels where every second counts, and `FLIP_STILL_ALWAYS` for something that waits until the player is there. It stops the engine's clock as the main menu does (`still.c`), and nothing has to be undone.

A ground with `.takes_over`, such as a conversation, closes whatever was opened on another one, so that no panel comes back just where the next press goes.

A second press of A right after the first one closed a layer never reaches the world (`flip_layer_is_double_a`).

### Saying what the buttons do

Holding Select shows the guide for any layer that has a `guide` function; `layer.c` sees to that. In it, name the buttons that work right now, with `guide.h`:

```c
static void guide(void)
{
    flip_guide_dpad("Pick an order");
    flip_guide_button(FLIP_A, "Give it", NULL); // the last one is for holding it
    flip_guide_button(FLIP_B, "Back", NULL);
}
```

What it says about the world is in `world_guide.c`. Change it along with the buttons in `world.c`.

### Parts to build with

- `picker.h`: a grid of icons or a list of names, with tabs, sections, reasons why something's dimmed, and scrolling. Fill it again whenever the game may have changed, and right before acting on an entry; the focus stays on the same thing. If that thing is gone, something else is in focus: act only if `flip_picker_is_steady`, or A does what nobody chose. After the player's own action, call `flip_picker_settle`.
- `reader.h`: a long text that scrolls. `flip_reader_open(title, text)` is all an explanation needs.
- `describe.h`: spells, skills and items in words.
- `log.h`: what was said, and the last hundred messages.
- `flip_notice_place_above(y)`, in each `draw`: the game's messages show above that line instead of over the head of your panel. `picker.h` and `reader.h` do it already.

## Our panels

| File | What it is |
|---|---|
| `conversation.c` | Ground. The speaker, their words and the replies. The engine decides which there are, and `flip_conversation_changed` tells us about new ones |
| `speech.c` | What's said over people's heads, in our type. It stays long enough to read. When many talk at once, the bubbles make room for each other, and those that don't fit are only in the log |
| `actions.c` | R1, L2 and holding L2 |
| `action.c` | One thing the hero can do: its name, cost, why not now, and how the engine starts it |
| `favorites.c` | The engine's ten hotkeys, which are saved with the game. A staff's spells stay there when it goes from the pack to the hand |
| `loot.c` | Ground over the game's window for containers, bodies and stealing. That window goes on working beneath, and `inven_ui_item_hand_over` in `ui/inven_ui.c` moves things by its rules |
| `reading.c` | Ground over the game's window for books, letters and so on. Pictures are left to that window |
| `quick.c` | Select |
| `subtitles.c` | What the voices say in the films and over the slides, from text files beside them (`subtitles.h`). The words aren't in this repo. The film player calls it for each picture, and `slide_ui.c` as the voice goes on |
| `news.c` | What has happened: levels, quests, places, what changes hands in a conversation. The engine calls it where it happens |

Nothing here keeps an item's handle. Actions remember the prototype, and what tells two of the same prototype apart (`flip_describe_variant`: the issue of a newspaper, whose key it is). They look for such an item when it's used, because the one from before may be gone.

People get another handle on every map. A follower is remembered by their `ObjectID`, and `flip_followers` lists only the ones who are here: a handle from before crashes the game.

What something costs, and why it can't be done, comes from the engine, in its own words where it has them (`item_error_str`). Where it only knew the answer while doing the thing, there's a question next to that code: `combat_weapon_swap_price`, `reload_work_left`, `skill_ui_cost`, `skill_steal_quantity`, `inven_ui_loot_check`, `inven_ui_item_refusal`.

## In the world

| File | What it is |
|---|---|
| `walk.c`, `detour.c` | The stick. `detour.c` finds a short way around small things, once for each new tile |
| `half.c`, `legs.c` | A tap is one footstep: the hero stops halfway to the next tile, but only in the picture. **Read the rule in `half.h` before you change anything about walking** |
| `step.c` | Turns or ends a step that's under way, and what a step costs |
| `around.c`, `target.c` | What A could be for, and which of it |
| `aimed.c`, `aim.c` | What a spell, a thing or a skill does and to whom, and aiming it |
| `opening.c` | The first moment of a fight, when presses that were meant for something else don't count, and who fights where the hero can't see it |
| `hidden.c` | Who stands behind a tree, a wall or a roof. Trees can't be clicked, so it asks `object_at_screen_pos` for what's seen (0x04). The engine draws them once more over it (`object_shining_draw_all`). Whoever hasn't moved is only looked at twice a second, and not at all while the world stands still |
| `seeing.c` | The lift in the dark and the rings under the hero and under what L1 has chosen. The graphics card does the lift, in `tig_video_flip`; the ring is drawn with the world, under everything that stands |
| `errand.c` | What A sent the hero to do, until they're there. The engine gives up without a word when it finds no way, or tries the same for ever. This tries another side, asks followers for room, and otherwise says that it can't be done. `world.c` ends it with any button that starts something, and whenever another layer takes over |
| `locks.c` | What's locked, why it stays so, and picking it |
| `stall.c` | Ends a turn in which nothing has moved for a while, and logs what was under way |
| `strip.c`, `fightlog.c` | The line at the bottom with the tags for L2 and R2 above it, and what happened in a fight |
| `probe.c`, `probe_clock.c`, `probe_world.c`, `probe_walk.c`, `probe_turns.c`, `probe_standing.c` | The play-tests' questions, and their fast clock |

The balance is the original's. This layer changes what's shown, asked and pressed, never a price, a chance or what somebody can do.

## Handling one of the game's windows

Write a ground: a layer with `.active`, `.view = FLIP_VIEW_WHOLE` and `.bars = true`, and put it in the list in `grounds.c`, above `window_layer`. That one stays for windows nobody handles yet.

- `.pointer = true` keeps the right stick as a mouse. Buttons that `press` doesn't take then do the usual: A and B click, Start is Escape.
- `flip_pointer_move` and `flip_pointer_click` work the window for you, `flip_key` presses a key. Positions are in the 800×600 picture.
- `flip_view_look_at` zooms in on a part that's too small to read. `flip_view_to_screen` tells where something in the picture is on the screen.
- L3 and R3 zoom the world in steps, which are a table at the top of `view.c`. So one pixel of the picture isn't one of the screen: divide distances on the screen by `flip_view_scale()`. `flip_view_wide` is what 1:1 would show, for rules that zooming in shouldn't change.
- To draw a window all by yourself, as `question.c` does, leave it out in `is_left_out` in `flip.c`. It goes on working, but can't be seen or clicked.

## Walking further than the engine can

The engine finds ways of up to about 50 tiles. `journey.c` walks the rest: it hands the engine a stretch at a time and starts the next one before the hero stops. Whatever ends it also has to stop the stretch the hero is on, but nothing they've begun since.

- `route.c` finds the way, in the time between frames. Going to a place, it's A*. For the end of the town, it spreads out until it reaches a sector outside from which one can travel to the chosen place. What it learns about tiles is kept by patches of 16×16, because the engine holds only 16 sectors in memory and loading one is slow.
- `flip_route_search` looks at the clock after every 64 tiles, and after each new patch, because that may load land. A frame can still take as long as one patch more than the 20 ms.
- `ways.c` finds the ways to other maps, and marks signs on the map once the hero has seen them.

## What a step costs

The engine charges for a step when the hero gets to another tile, and it charged twice for some: straight up, down or sideways, a step crosses the corner of a tile that isn't meant, and a walk that's stopped between two steps counts as a new target. `flip_step_is_on_corner` and `flip_step_only_stops` leave those out, for the hero only.

## A page of our own instead

Most of the game's windows are pages by now: no `.bars`, so the window isn't seen, but it stays open and does the work. `logbook.c` is a simple one.

- `page.h` has the title, tabs, lists that scroll, texts to read, and a list of choices. The line of hints is `flip_hints` in `paint.h`, the same one for pages, panels and the reader; it goes from 20 to 16 px when it would be too wide. `keyboard.h` types, `items.h` lists and explains things, `party.h` goes through hero and followers, `windows.h` changes windows.
- What a page needs from the engine is at the end of the `ui` file, under `Flip:`. Many of those functions send the window the same message the mouse would, so that the engine's rules stay in one place.
- `FlipItems` in `items.h` is somebody's things as a list. Fill it before every use: the focus stays on the same thing, and `flip_items_are_steady` works as for the picker. Keep a handle only for as long as a choice is open, and check that it's still theirs before acting on it.
- `story.c` knows which things the story needs: those that a dialog or script asks for by number. The list is worked out once and kept in `modules/Arcanum/flip-story.txt`, and again when the number or size of the dialogs or scripts changes. The package brings it in `ArcanumZFlip.dat` as `flip\arcanum-story.txt`, so the Flip never has to work it out from a slow card. Ask `flip_story_asks` before anything that could lose one.
- `flip_item_waste` in `items.c` says why a remedy would do nothing for somebody. Salves and staffs have spells, bandages have none, and the brewed potions share script 30282, whose third counter says what they heal.
- `since.c` knows how long ago the last save was, in time played.
- `worth.c` says why the hero can't use a thing, and what it's a part for.
- `flip_choice_add_with` puts a price next to a choice and says why it can't be made now.
- Set `.still = FLIP_STILL_IN_FIGHT`. An action that takes time then has to close the page, as `make_way_for` in `inventory.c` does.
- A ground's `closed` is never called, only that of open panels. To start over when a window opens again, reset in `active`, as `map.c` does.
- What runs the game's scripts, such as asking for a price, belongs in `tick` and not in `draw`.

## The world

`world.c` says which button does what. The rest has a file for each part:

| Files | What they do |
|---|---|
| `walk` | The stick and the D-pad walk, slide along walls and open doors. Known traps count as walls |
| `cross` | Pushing on against a known trap: the warning, and then the way over it. `trap_known_at` in `game/trap.c` asks `flip_crosses_trap` |
| `glide`, `camera` | The engine moves people in jumps. `glide` draws whoever the camera follows in between, and `camera` keeps them on the screen: a little ahead, over to a chosen target, or on whoever has their turn |
| `flip_catches_up` in `flip.c` | A step or a blow that's late because of a slow frame. `anim_schedule_next_ping` asks it, and then the next one follows in the same frame, as many milliseconds later as with 60 frames a second |
| `things`, `around`, `target` | Everything seen near the hero; what A could do with each; and which of them it is |
| `fight`, `shot`, `tiles`, `parts`, `weapons` | Turns, prices and chances, from where the weapon in hand works, tiles in reach, body parts, R2 |
| `aimed`, `area`, `aim` | What the engine waits for a target for, whom it would hit, and the ground that aims it. `flip_aim_at_target` does it at once on what A is about |
| `choosing` | The things in the pack that a spell or skill would do something to. `aim` opens it at once for what works on nothing else (`flip_aim_is_for_pack`), and X does for the rest |
| `strip`, `fightlog`, `names`, `battery` | What's drawn on top |

**Both sets of fight rules have to work**: the community's and the original's. Guns are loaded by hand only under the first (`flip_weapon_loads_by_hand`), and only its real-time fights have action points (`flip_fight_counts_points`). Never assume either. A play-test asks `loads_by_hand`, or `ask rules`. To play it all by the original's:

To try the original rules, set `mod combat-rebalance`, `mod real-time-pacing`, `aptitude balance` and `mod better-shops` to `0` in `arcanum-ce.cfg` before starting the game.

Every number and every rule is the engine's own. If something isn't allowed, ask the engine why, and don't work it out here.

For panels:

- `flip_target()` is what A would act on now. `flip_target_next(1)` moves that on, and `flip_target_pick(obj)` chooses.
- **Aiming** starts by itself. Call the engine's own `spell_ui_activate`, `skill_ui_begin` or `item_ui_activate`, and close your panel. For throwing, call `flip_aim_throw(item)`.
- `flip_strip_say` puts words in the place of the prompt.

The hero moves about 16 times a second in the engine and 60 times on the screen. So nothing here may move an object by itself: `glide` changes where the hero is drawn only while the engine draws, and puts it back.

## Drawing

`paint.h` has text, panels, buttons and the game's pictures. Texts are in Windows-1252, as in the game's files. Use 20 px for what's read, 16 px for labels. Draw only in `draw`, and call `flip_redraw` when it should look different. Otherwise nothing is sent to the screen.

## Testing

Give each layer a `describe` function so it can report what the player sees. To query the running game, set `ARC_FLIP_PROBE` to an empty directory before launch. Write one command per line to the `ask` pipe there and read the new `answer` file. See `probe.h` for the commands.

- `state` reports the top layer, its description, the view and the pointer. `standing` compares the hero's position on screen with the engine's position.
- `rows FILE` runs the engine's own test rows, listed in `ui/replay_ui.c`. An item's number there is the one in `game/descriptions.h` plus 20. Names such as `@box` last for one call.
- `slow 45 150` adds 45 ms to a frame and a longer pause every fortieth frame. Use `slow 0` to turn it off. A slow frame must not count as a released button or a stopped hero.

## The font

Besley Narrow Medium is under the SIL Open Font License (`fonts/OFL.txt`). You can use `stb_truetype.h` under the MIT license or as public domain software.
