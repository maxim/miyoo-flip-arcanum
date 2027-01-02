#ifndef ARCANUM_FLIP_PROBE_H_
#define ARCANUM_FLIP_PROBE_H_

// Lets play-tests ask what the game shows, instead of guessing from pictures.
// Off unless ARC_FLIP_PROBE names a folder. There, the test writes a question
// into the pipe "ask", and the answer appears in the file "answer".
//
//   state          the layer on top, what it says about itself, view, pointer
//   place          the map, and the tile the character stands on
//   near           everybody within 90 tiles, who is dead, and who has something to sell
//   meet MODE NAME opens the inventory with one of them, by the InvenUiMode
//   party          health, possessions, time and turn before and after a load
//   pack           dragged state, item IDs and positions
//   actors         nearby speakers and first follower's combat state
//   missing-dialog make the current exchange refer to a missing script
//   flee, far-follower
//                  send the first companion fleeing or just out of sight
//   encounter N    force table N with encounter awareness enabled
//   shop           trade with the nearest living NPC
//   movie          play the opening movie while in the world
//   go MAP [X Y]   takes the character there, into the middle of that tile
//   travel ...     the same as the game does it, where nobody looks at the picture.
//                  "dark" after the tile fades out first, and in again;
//                  with "power", the Flip begins to shut down just then
//   journey X Y    the hero sets out for that tile, as with "Walk there" on the map
//   send-away MAP  the first follower goes there without the hero
//   sampler        opens a panel that shows what paint.h can do
//   question TEXT  puts up one of the game's question boxes
//   message TEXT   shows a message, as the game would
//   say TEXT       has the character say it, over their head
//   talk N [N...]  makes the speech N letters long, and as many replies as
//                  there are numbers after it; one with a "c" costs something,
//                  and one with a "w" is the game's own note for the world map
//   dialog NUMBER LINE [PROTO]
//                  whoever is nearest and can speak starts one of the game's own
//                  talks, at this line. They have one of these with them to give
//   notices        the game's messages that are shown or wait for it
//   doom           the first follower dies
//   leave          the first follower leaves the hero
//   rows FILE      does what the engine's test rows in a file say
//                  (ui/replay_ui.c), such as "0 now give 10079 5"
//   spells         how the game's rules mark every spell: as a favor, as harm, or neither
//   trouble stun|paralyse|stone|down|dead|off
//                  something is wrong with the hero, or nothing any more
//   look-from N    how many things are around the hero, with the picture N tiles up
//                  from them
//   actions, quick, quick-choose, quick-panels
//                  what R1, L2, holding L2 and Select do in the world
//   loot           opens the nearest container or body, as a click on it would
//   steal          puts a hand in the pockets of whoever is nearest
//   pockets PROTO N
//                  gives whoever is nearest this many bullets of that kind
//   read TYPE NUMBER
//                  opens a book (0), note (1), newspaper (2), telegram (3)
//                  or plaque (6) of game/written.h by its first line
//   identify       the hero knows all about what's in the pack
//   charges N      its magical things have this many uses left
//   newspaper N    puts one into the pack, by the number of its first line
//   points N       uses up action points until this many are left
//   chatter N      has this many people around say something at once
//   bubbles        where on the screen what people say is
//   freeze MS      one frame takes this long, as if the lid had been closed
//   slow MS [HITCH]
//                  every frame takes this much longer from now on, as on the Flip, and
//                  one in forty takes HITCH. "slow 0" ends that
//   slides [ending]  runs the credits or the campaign's ending scripts
//   fate [POINTS]  opens the window for spending fate points, with this many of them
//   vanish         what the question how many is about isn't there any more
//   purse N        the one who is met has this much gold
//   wear N         damages the weapon in the hero's hand
//   spoil N        the first remedy in the pack has spell number N, as after damage
//   drag           the weapon hangs on the pointer, as in the original's inventory
//   since N        the last save was this many minutes ago
//   experience N   for the next level
//   learn WHAT N [M]  puts something into the logbook, the schematics or the map:
//                  quest N STATE, rumor N, reputation N, blessing N, curse N,
//                  place N, spell N, discipline N DEGREES, or
//                  schematic N, one that's found, by its line in schematic.mes
//
// In the world (probe_world.c), where DX and DY are tiles from the hero, and
// PROTO is a number from game/descriptions.h:
//
//   hero                         place, health, weapon, action points, and more
//   target                       the prompt, and what A would act on
//   targets                      everything A could act on
//   ways                         what's in the way in each direction
//   areas                        the places on the map, for `go 1 X Y`
//   blocked                      the parts of the land nearby where the world map
//                                can't be opened, each by the tile in its middle
//   log                          the fight log
//   log-place                    the corner it's in, from 0: lower left, upper right,
//                                lower right, upper left
//   seeing                       how dark it is, and who is behind something
//   spawn PROTO DX DY [fight]    somebody or something appears; "fight" makes
//                                them attack, "ours" makes them join the hero
//   give PROTO [N]               puts something into the hero's pack, N times;
//                                bullets and the like as one stack of N
//   friends                      where the followers are, and how they are
//   effects N                    how often each of the party has this effect
//                                (rules/effect.mes), and their dexterity
//   friend DX DY                 the first follower stands there
//   trap PROTO DX DY [KIND] [hidden]  sets a trap the hero knows of, or that nobody
//                                has noticed; KIND is one of game/trap.c's
//                                TRAP_SCRIPT_ numbers
//   alone                        everyone but the party is gone
//   rules                        which of the community's fight rules are on, whether
//                                the gun in hand is loaded by hand, and how full it is
//   calm                         nobody fights us any more
//   store N                      the weapon in the hero's hand pays N fatigue of each spell
//   hang                         the first follower's attack never begins
//   stall                        how long nothing has moved, and what's under way
//   heal [all]                   the hero is well again, or with "all" the followers too
//   tire N                       the hero has lost N fatigue. With all of it they drop
//   have N                       how many of these the hero carries, by prototype number
//   story N                      whether the story asks for one of these, and the party has
//                                one at most
//   hurt N                       the hero and the followers have lost N health
//   lock, unlock                 the door, window or chest that A is about
//   stat N VALUE                 sets one of the hero's stats (game/stat.h)
//   spell N                      the damage a spell says it does (game/spell.h)
//   cast SPELL, skill N, use PROTO, throw PROTO
//                                starts what a panel or the inventory would
//
// More about walking is in probe_walk.h and probe_turns.h, and about standing in probe_standing.h.

// Called every frame.
void flip_probe_answer(void);

// "MAP X Y": takes the character there, once the engine gets to it.
void flip_probe_travel(const char* text);

// The hero's action when a quick save begins.
void flip_probe_quick_save(void);

// For the fast test clock: the ask pipe fd to poll while idle.
int flip_probe_fd(void);

#endif /* ARCANUM_FLIP_PROBE_H_ */
