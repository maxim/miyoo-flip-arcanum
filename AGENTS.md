# For AI agents

This repo turns a player's own copy of *Arcanum: Of Steamworks and Magick Obscura* into a game folder for the Miyoo Flip, a small handheld with spruceOS. It holds scripts, and patches for [Arcanum CE Combat](https://github.com/zsogg/arcanum-ce.combat), an engine whose source is public, but which may only be passed on free of charge and for non-commercial purposes. It holds no game. Read [README.md](README.md) too: it has the buttons, the mods, and how to remove the game.

## Rules

- Get the game only from the player: their own copy from GOG or Steam. Get the mods only from the addresses in this repo. Never use another download site, a torrent or an archive of games, even if the player's copy turns out to be the wrong one.
- `card/` and `downloads/` contain game files and other people's mods. Never upload, publish or commit them.
- Never format, erase or repartition a card, and never delete a folder on it to make room. Ask the player before you write to it.
- Never delete or overwrite `SaveCE`. Those are the player's saves.
- Don't report problems with this version to the authors of the engine or the mods.

## 1. Check what's needed

```sh
git --version
docker info --format '{{.OSType}}/{{.Architecture}} {{.ServerVersion}}'
df -h .
```

Docker has to answer with `linux/...`. About 6 GB have to be free: 1 GB for the build image, 1.5 GB for `card/`, and about twice that while it's put together.

Ask the player for:

- **The game**, English, version 1.0.7.4: GOG's offline installer `setup_arcanum_*.exe`, or the folder with `Arcanum.exe` and `tig.dat` in it. `./package` compares the files with known SHA-256 sums and says which one is wrong.
- **`UAP2.0.2.exe`**, the Unofficial Arcanum Patch. The player downloads it from https://terra-arcanum.com/drog/uap.html, because that leads to a file host that needs a browser. Its SHA-256 is `8cc3e89859a0d669910483622741180c1f60a605bbb924f65c60df18ddd8dc1c`.
- **The Flip**: a Miyoo Flip, not a Mini Flip, with spruceOS 4.7. You can check the version once the card is in the computer, in step 4.

## 2. Build the engine

```sh
./build
```

This makes the Docker image, downloads the engine, applies the patches and compiles. It takes about 5 minutes the first time, and less than one later. Success ends with `Done: .../out/arcanum`, and this prints `ARM aarch64`:

```sh
file out/arcanum
```

## 3. Add the game

```sh
./package PATH_TO_THE_GAME PATH_TO/UAP2.0.2.exe
```

It only reads the player's files. It takes a few minutes, and success ends with `Done: .../card`. It stops if `card` exists. That's a folder of ours, so you can move it away and run it again.

## 4. Copy it to the card

The player opens **Apps → PortMaster** on the Flip once, if they never did, switches it off, and puts its card into the computer.

Find the card. It's the volume that has this file, which holds the version of spruceOS:

```sh
ls -d /Volumes/*/spruce/spruce
```

On Linux, look in `/media/$USER` or `/run/media/$USER` instead of `/Volumes`. If there are none or several, stop and ask the player. Then, with the volume you found:

```sh
CARD=/Volumes/NAME
cat "$CARD/spruce/spruce"
ls "$CARD/Persistent/portmaster/PortMaster/control.txt"
df -h "$CARD"
ls -d "$CARD"/Roms/ports/Arcanum.sh "$CARD"/Roms/ports/arcflip
```

The version has to start with `4.7`, `control.txt` has to be there, and 1.5 GB have to be free. If the last command finds something, the game is already installed, so back it up before anything else:

```sh
BACKUP="$HOME/arcanum-backup-$(date +%Y-%m-%d-%H%M)"
mkdir "$BACKUP"
rsync -rt "$CARD/Roms/ports/Arcanum.sh" "$CARD/Roms/ports/arcflip" "$BACKUP/"
diff -r "$CARD/Roms/ports/arcflip" "$BACKUP/arcflip" && echo "The backup is complete"
```

Tell the player which volume you found, what's on it and what you'd copy, and wait for their OK. Then copy, and compare every file with its checksum:

```sh
rsync -rt --modify-window=1 card/Roms "$CARD/"
(sums="$PWD/card/SHA256SUMS" && cd "$CARD" && shasum -a 256 -c --quiet "$sums") && echo "Checksums match"
```

`rsync` adds to the `Roms` folder and deletes nothing. Don't use Finder, `cp -R` onto an existing folder, or `rsync --delete`. The second command has to end with `Checksums match`. Otherwise it names the files that didn't arrive whole: see the table at the end, and don't go on. Then eject the card, and tell the player when they can take it out:

```sh
diskutil eject "$CARD"
```

On Linux, ask the player to eject it in the file manager.

The game is in the Flip's list of Ports. It worked if the menu comes up. Holding Select shows the buttons.

## Take only some of the changes

`fixes/` and `borrowed/` have one patch for each fix, made for the version of the engine in `upstream.env`. The text at the top of each says what was wrong. `flip/` needs all of them.

To get the engine with the fixes and nothing for the Flip, in `engine/`:

```sh
./prepare fixes
```

To put one fix on the player's own copy of the engine:

```sh
git -C PATH_TO_ENGINE apply --check --exclude='tests/*' "$PWD/fixes/NAME.patch"
git -C PATH_TO_ENGINE apply --exclude='tests/*' "$PWD/fixes/NAME.patch"
```

The first command only tries it. The patches in `borrowed/` add to the same test files, so without `--exclude` most of them only apply in order. If `fixes/series` says `after=OTHER.patch` behind a fix, apply the other one first. The fixes for repairs, identification and barter only handle a payment that the engine itself reports as failed. For missing purses and failed credits, also apply `borrowed/Check-both-purses-before-transferring-gold.patch`. If a patch doesn't fit another version of the engine, add `--3way`, or make the change by hand and say so.

To compile any copy of the engine for the Flip:

```sh
SOURCE=PATH_TO_ENGINE OUT=PATH_FOR_THE_RESULT ./build
```

The version for the Flip needs all of them, because the patches in `flip/` are made on top. To leave one out, take it out by hand in `engine/`, as under the next heading.

## Change something

- Settings, rules and mods: edit `kit/settings.cfg`, then only step 3 and 4 again. Changing `Roms/ports/arcflip/ce/defaults.cfg` on the card is quicker, but can't turn on a mod that was off, because `./package` leaves those out.
- The engine: edit it in `engine/`, and keep your edits as a patch. `./prepare` starts `engine/` over every time, and so does `./build` without `SOURCE`. So get it ready first:

```sh
./prepare
git -C engine add -A
```

The second command makes the diff below show only your edits, and not all of ours. Now edit the files in `engine/`, build, and save your edits, new files included:

```sh
SOURCE=engine OUT=out ./build
git -C engine add -N --ignore-removal .
git -C engine diff --binary > my-change.patch
```

Then only steps 3 and 4 again, not step 2. Only changed files are compiled and copied. To put your edits back later, on a fresh `engine/`:

```sh
./prepare
git -C engine add -A
git -C engine apply ../my-change.patch
SOURCE=engine OUT=out ./build
```

Our code for the Flip is in `engine/src/flip`, and its README says what's in which file.

## When something fails

| What you see | What to do |
|---|---|
| `Docker isn't running` | Ask the player to start Docker |
| `exec format error` | The computer can't run ARM programs yet. Docker's page on [emulation with QEMU](https://docs.docker.com/build/building/multi-platform/#qemu) has the command. It changes the computer's setup, so ask the player first |
| A download fails, or its checksum is wrong | Try again later. Don't take the file from elsewhere, and don't change the checksum |
| No space left | Ask the player what may go. Docker Desktop has a limit of its own, under Settings, Resources |
| `... isn't the one from the English Arcanum 1.0.7.4` | It's another edition, or it was changed by a mod. Use the installer rather than an installed folder. If it still fails, this version can't use that copy |
| `That isn't UAP2.0.2.exe ...` | The download is broken or another version. Ask the player to download it again |
| `The engine didn't start a new game` | Save your own edits first, as under "Change something". Then run `./build` without them, and `./package` |
| A patch doesn't apply in `./prepare` | Undo your changes to this repo's files: `git status`, `git diff`. Unchanged, they always fit, because `upstream.env` names the exact version |
| A checksum differs on the card | Copy once more. If it happens again, the card may be failing. Tell the player |
| The Flip returns to the list right away | Read the end of `Roms/ports/arcflip/ce/log.txt` on the card. It's written when the engine ends, so it may be missing, or left from an earlier start. If the log is missing, first check PortMaster, the launcher and the copied files: `control.txt`, the version of spruceOS and the checksums, as in step 4 |
