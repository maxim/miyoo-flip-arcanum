# Arcanum for the Miyoo Flip

Play *Arcanum: Of Steamworks and Magick Obscura* on a Miyoo Flip, with its own buttons and sticks, and with large text. You bring your own copy of the game. This repo has my changes to the engine, and the scripts that put everything together for the card.

The engine is my [Arcanum CE: Community Fixes](https://github.com/maxim/arcanum-ce), based on [Arcanum Community Edition](https://github.com/alexbatalov/arcanum-ce) by Alexander Batalov and [Arcanum CE Combat](https://github.com/zsogg/arcanum-ce.combat) by zsogg. The Flip adds its controls, screens and shutdown saves on top. If something breaks on the handheld, please open an issue here.

The story behind it is in my blog post, [Old cRPGs on a Cheap Plastic Handheld](https://max.engineer/miyoo-flip-crpgs).

## What it looks like

These are straight from the engine, at the Flip's own 640×480.

| The engine without my changes | The same conversation with them |
|---|---|
| ![The first conversation in the original engine: small speech and replies over the world, partly on top of each other, between the original's bars](screenshots/conversation-before.png) | ![The same conversation in a large panel with the speaker's portrait, their words, and two replies to choose from with the D-pad and A](screenshots/conversation.png) |
| The game's first conversation. The original is made for 800×600, so it's shrunk to fit | **Up** and **down** pick a reply, **A** says it |

| In town | In a fight |
|---|---|
| ![A smithy in Shrouded Hills with names over people and things. The blacksmith stands in a yellow ring, and the corner says A, Talk: Blacksmith](screenshots/town.png) | ![A fight with two wolves. A list shows the chance to hit the head, the arms or the legs, and the bottom line shows what an attack with A costs](screenshots/fight.png) |
| **A** does what the corner says, to whoever has the ring. **L1** picks the next one. Hold it, and everything has a name | The **D-pad** picks where to aim. You see the chance and the price before **A** attacks |

| Inventory | Buttons |
|---|---|
| ![The inventory: what's worn on the left, a list of things on the right, and below a revolver compared with the sword in hand](screenshots/inventory.png) | ![A list of what every button does when tapped and when held](screenshots/buttons.png) |
| **X** opens it. Whatever you look at is compared with what you wear. **Y** puts it on | Hold **Select** at any time to see what the buttons do right now |

The game's art and text in these pictures belong to their owners and aren't covered by the license here. They're only here to show what my changes do.

## What it adds

- You play with buttons and sticks. You walk with the stick, and the screen says what A will do.
- Conversations, inventory, shops, the character sheet, spells, maps, books and more are redrawn with large text for the small screen.
- The game saves by itself now and then. When you switch the Flip off normally, it also tries to save right where you are, even in a fight or a conversation. If it can't, you still have the last save.
- There are five zoom steps, and a brighter picture in the dark.
- Movies play smoothly and can be skipped.
- [Fixes for any computer](https://github.com/maxim/arcanum-ce/tree/main/history) live in the desktop engine, with their credits. For example, shops restock even if you visit often, and Black Root's mayor can recognize that the guards are dead even in a game you started before the fix.

It plays with these mods:

- The [Unofficial Arcanum Patch 2.0.2](https://terra-arcanum.com/drog/uap.html) (UAP) by Drog Black Tooth, with its unfinished "beta" places. The extra races are optional. This port needs UAP even if you choose Original.
- [UAP hotfixes 1.2.1](https://github.com/Dergash/arcanum-uap-hotfixes) by Dergash, plus [his later fixes](https://github.com/Dergash/arcanum-uap-hotfixes/compare/1.2.1...aafea2dc) for Murgo's dialogue in Vooriden and missing sounds in Dernholm and Caladon.
- Corrected descriptions of 14 items in UAP, such as the Stiletto and the Teamster Gloves. Only the text changes, in your own copy, and the items work as before.
- A corrected script for Thorvald. With the hotfixes alone, he repeats in town after town how wonderful it is to be off that island, and never goes home. Now he asks you to take him home, and leaves by himself if you don't. This also works if he's already with you in an older save.
- Optionally, the main quest dialogue corrections from Arcanum CE Combat. Earlier packages also use Combat's simultaneous turns bundle. New presets can use the same engine feature without that bundle.

[Choose the rules](#choose-the-rules) when you put the game together. Inferred fixes and rebalances are separate choices.

## What you need

- A Miyoo Flip (not the Mini Flip) with [spruceOS](https://github.com/spruceUI/spruceOS) 4.7. I haven't tried other versions or systems.
- 1.5 GB free on its card.
- The English Arcanum 1.0.7.4: the offline installer from [GOG](https://www.gog.com/game/arcanum_of_steamworks_and_magick_obscura), or the folder where the game from GOG or Steam is installed. Other languages don't work with the unofficial patch.
- `UAP2.0.2.exe`, the unofficial patch, from [its page](https://terra-arcanum.com/drog/uap.html).
- A Mac or Linux computer with Git, [Docker](https://docs.docker.com/get-docker/) and about 6 GB free. On Windows, use WSL.

If you use an AI agent, point it at this repo and tell it where your game is. [AGENTS.md](AGENTS.md) walks it through all of the steps below.

## Put it together

Open a terminal and get this repo:

```sh
git clone https://github.com/maxim/miyoo-flip-arcanum
cd miyoo-flip-arcanum
```

Build the engine. The first time takes about 5 minutes. If you built the old Combat-based version here, move its generated `engine/` directory outside this checkout first. Keep any edits you made there. This is on your computer, **not** the card:

```sh
./build
```

### Choose the rules

**Continuing an earlier game?** Use the same selections you used before. If you previously ran `./package` without rule options, keep doing that. It uses `kit/settings.cfg` and the old `SaveCE`, with the optional restorations off by default. The earlier combination includes extra races, quest fixes, shuffled music, a weaker Harm, follower changes, simultaneous turns and level 100.

If you used an earlier preset, check the `# rules:` line in `ce/defaults.cfg` first. For `# rules: original`, use `--preset original`. Otherwise use `--preset custom` with `--enable NAME` for each name in the `+`-separated list. For example, the first Restored preset was `--preset custom --enable grenade-caution`. Later ones had fewer choices than today's. Choosing today's expanded Restored or Enhanced instead opens different saves.

**New campaign:** pick a starting point. These are the desktop engine's [public presets](https://github.com/maxim/arcanum-ce#optional-rules) on top of UAP, which changes some rules of its own.

| `--preset` | What it adds to UAP |
|---|---|
| `original` | Engine fixes only. |
| `restored` | Original plus the combat, dialogue, resurrection and ending repairs below. |
| `enhanced` | Restored plus Harm's initial roll capped at 30, more selective follower healing and casting, simultaneous NPC turns and level 100. |
| `custom` | Start with Original and add individual choices. |

```sh
./package ~/Downloads/setup_arcanum_*.exe ~/Downloads/UAP2.0.2.exe --preset original
```

To adjust a preset, add `--enable NAME` or `--disable NAME` for each change. For example, `--preset enhanced --disable grenade-caution` keeps the original grenade decisions. `--preset custom --enable grenade-caution --enable main-line-fixes` adds the grenade check and quest dialogue fixes without a rebalance.

| Restored option | What changes |
|---|---|
| `grenade-caution` | NPCs check the blast radius. A follower may pass up a harmless throw near another follower. Damage and friendly fire don't change. |
| `throwing-daggers` | Wielded daggers keep their target instead of landing harmlessly on a tile. Enemies benefit too. |
| `spell-effects` | Check whose effect is being shown or removed, even when two people have the same spell on them. |
| `single-turn-start` | When everyone left in the round skips, don't start the next actor twice. This can otherwise repeat decisions, not grant a second playable turn. |
| `thorvald-spectacles` | When Thorvald surrenders to a strong character of low Intelligence, he gives up the spectacles as promised. |
| `interrupted-casts` | Healers can try again after an interruption. A canceled cast can't charge a later spell twice. |
| `launcher-blast` | In turns the Grenade Launcher's shot pays for its own explosion, so it can still explode at low AP. |
| `mcpherson-reply` | Offer the missing rude reply to McPherson. It costs 10 reaction. |
| `thorvald-question` | Ask Thorvald about reaching the Wheel Clan when it's marked but he hasn't explained how. |
| `panarii-greeting` | Continue the low-Intelligence introduction to the Panarii acolyte. |
| `willoughsby-reward` | Finish training without a second negotiation payout if a potion wears off mid-conversation. |
| `loghaire-resurrection` | Remember a successful resurrection of the king in the ending. |
| `vollinger-resurrection` | Allow Vollinger to be raised and reach his existing dialogue. |
| `shrouded-hills-ending` | Use the game's unused narration instead of a credits page when the bridge dispute is unresolved. |
| `willoughsby-fee` | Willoughsby's 3,000 gold for a poor treaty completes the quest even if you object to his criticism. |
| `quest-handovers` | People take what you hand over and close the quest. Radcliffe keeps his ring, and bringing Thorvald home counts. |
| `agreed-prices` | Hold both sides to an agreed price. **This makes a few things dearer.** Thorvald collects his fee, and Parnell no longer pays you to take his pelt, but he does sell Gar at the price you settled on. |
| `armor-class-once` | Magic that changes armor class counts once, not twice. **Protection gets weaker, yours and your enemies'.** The Sword of Defense gives the 15 it promises instead of 30, and Shield of Protection 10 instead of 20. |

Other choices: `harm-limit`, `follower-healing`, `follower-casting`, `simultaneous-turns`, `level-cap-100`, `extra-races`, `music-shuffle` and `main-line-fixes`.

If the game is already installed, give its folder instead of the installer.

Now there's a folder called `card`. It has parts of your game and of the mods in it, so keep it to yourself.

## Copy it to the card

1. On the Flip, open **Apps → PortMaster** once, if you never did. That installs what ports need. Then switch the Flip off and put its card into your computer.
2. Copy the folder `Roms` from `card` onto the card, into the `Roms` that's there:

   ```sh
   rsync -rt card/Roms /Volumes/YOURCARD/
   ```

   Don't drag it over in Finder. Finder offers to replace the folder, and that would delete your other games.
3. Eject the card and put it back.

The game is in the list of Ports.

A newer version goes on the same way. Back up `SaveCE` and `Rules` (if present) under `Roms/ports/arcflip/gamedata/modules/Arcanum/`. Neither is in `card`.

Each explicit selection gets separate saves, options and shutdown checkpoints in `Rules/<choices>/SaveCE`. The folder name lists the exact enabled choices in alphabetical order, or `original` for none. Lists longer than 255 characters use `@` followed by the SHA-256 of the full list instead. The package prints the path. For updates, always use the names in `ce/defaults.cfg`. The same choices reopen the same campaign, even under a different preset name. Changing choices starts fresh unless you've played that combination before. If a later preset adds rules, use `custom` with your old choices to keep playing. The flag-free package still uses the earlier `SaveCE` directly. Don't move saves between selections.

## Buttons

Hold **Select** at any time to see what the buttons do right now.

| Button | In the world |
|---|---|
| Left stick, D-pad | Walk. Push the stick all the way to run |
| Right stick | A pointer, for the odd thing nothing else reaches |
| A | What the screen says: talk, open, take, use, attack |
| B | Stop, put the weapon away |
| X | Inventory |
| Y | End your turn in a fight. Otherwise start or leave a fight |
| L1 | Next target. Hold: everybody's names |
| R1 | Actions: spells, skills, things to use, orders. Hold: slower pointer |
| L2 | The same action again. Hold: choose which |
| R2 | Next weapon, or load the gun |
| L3, R3 | Zoom out, zoom in |
| Select | Quick panels, such as the map, the logbook and your followers |
| Start | Menu: save, load, options, quit |
| Select + L1 | Map |
| Select + R2 | Quick save |
| Select + L2 | Load the newest save |

| Button | In windows and lists |
|---|---|
| D-pad, left stick | Move |
| A, B | Choose, back |
| X | Explain |
| Y | The obvious thing, such as put on, buy or take all |
| L1, R1 | Previous, next window or tab |
| L2, R2 | Previous, next follower |

A, B or Start skips a movie.

### Subtitles

The engine can show subtitles in the movies and the ending slides. The words are the game's, so they aren't here, and without them nothing changes. If you have text files of your own, in the usual `.srt` form and UTF-8, put them on the card in `Roms/ports/arcflip/gamedata`:

- for a movie, into `modules/Arcanum/movies`, named like the movie: `01138.srt`. `02112.1.srt` is for the second voice of `02112`.
- for a slide, into `data/sound/speech/slide`, named like its voice: `v1_m.srt`

Then Options has *Subtitles* on the Sound page, which is on until you switch it off. At most two lines show at once. `{\an8}` at the start of a text puts it at the top.

## Settings

For explicit selections, change rules by building a new package and copying the whole thing. Don't edit `ce/defaults.cfg` on the card. The launcher checks that it matches the rules packed with the mods before opening any saves. For the older, flag-free setup only, `kit/settings.cfg` still supplies the defaults.

## If it doesn't start

Look at the end of `Roms/ports/arcflip/ce/log.txt` on the card. It's written when the game ends, so it can be missing, or left from an earlier time. Then check first that you opened PortMaster once, as above, that `Arcanum.sh` is in `Roms/ports`, and that everything got copied.

## Take it off again

Delete `Roms/ports/Arcanum.sh` and the folder `Roms/ports/arcflip`. Your saves are in that folder too, so copy `SaveCE` and `Rules` first if you want to keep them. Nothing else on the card changes, and nothing on the Flip itself.

On your computer, `docker image ls arcanum-flip-build` shows what to delete with `docker image rm`.

## What's in this repo

| | |
|---|---|
| `upstream.env` | The tested revision of the desktop engine, including all portable fixes |
| `flip` | Everything for the Flip: buttons, large text, saving |
| `prepare` | Downloads the engine and puts all of that on it, in `engine` |
| `build`, `Dockerfile` | Compile it for the Flip, in `out` |
| `package`, `kit` | Put it together with your game, in `card` |

Want only the fixes, for another device or your own version? `./prepare fixes` gets the pinned [desktop engine](https://github.com/maxim/arcanum-ce) without the handheld patches. Don't apply the old `fixes` and `borrowed` series again. [AGENTS.md](AGENTS.md) has more on that, and on changing things. It's written for AI agents, but it's just as good for people.

## License

The engine and my changes to it are under the [Sustainable Use License](LICENSE). You may use and change them for yourself, for anything non-commercial, or inside your own business. You may pass them on only for free and for non-commercial purposes. [THIRD-PARTY.md](THIRD-PARTY.md) lists everybody whose work is in here.

This isn't made or approved by the makers of Arcanum, Arcanum CE Combat, the mods, spruceOS or Miyoo.
