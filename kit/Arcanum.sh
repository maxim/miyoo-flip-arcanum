#!/bin/bash
# spruceOS 4.7, Miyoo Flip. No key mapper or background input helpers.
controlfolder="${XDG_DATA_HOME:-/mnt/SDCARD/Persistent/portmaster}/PortMaster"
source "$controlfolder/control.txt" || exit 1
[ ! -f "$controlfolder/mod_${CFW_NAME}.txt" ] || source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls

set -e
port="/$directory/ports/arcflip"
ce="$port/ce"
game="$port/gamedata"
module="$game/modules/Arcanum"
scratch=$(mktemp -d /tmp/arcflip.XXXXXX)
trap 'rm -rf "$scratch"' EXIT
cd "$scratch"

# No symlinks on FAT. Build the search path on tmpfs instead, so even
# the old game's generated objects, map caches and settings stay separate.
mkdir -p data modules/Arcanum
ln -s "$game"/*.dat "$game/HighRes" .
# Thousands of short reads, all from the same 1.5 MB.
cp "$ce/ArcanumZFlip.dat" .
ln -s "$game/data/sound" data/
ln -s "$game/modules"/*.dat "$game/modules"/*.PATCH* modules/
ln -s "$module/movies" modules/Arcanum/
set -o pipefail
gzip -dc "$ce/mods.tar.gz" | tar -xf -

# Explicit presets start fresh. The package names the exact selection, not
# the preset: a later version can never apply new rules to these saves.
# The original packages have no such header and keep their one-time import.
saves="$module/SaveCE"
IFS= read -r first < "$ce/defaults.cfg"
if [[ -d arcanum-ce.cfg || $first = '# rules: '* ]]; then
    # An old launcher cannot append settings to this directory. Move it
    # aside only after verifying the preset, before touching any saves.
    if ! cmp -s arcanum-ce.cfg/rules.cfg "$ce/defaults.cfg" ||
        ! (cd "$ce" && sha256sum -c "$scratch/arcanum-ce.cfg/engine.sha256" >/dev/null) ||
        [[ ! $first =~ ^#\ rules:\ ([a-z0-9+-]+)$ ]]; then
        echo 'Rule files differ. Copy the complete package again.' > "$ce/log.txt"
        exit 1
    fi
    rules=${BASH_REMATCH[1]}
    # Preserve every name that fits on FAT. Longer selections use the
    # entire list, not a truncated prefix; @ cannot occur in a rule name.
    fat_name_limit=255
    if (( ${#rules} > fat_name_limit )); then
        digest=$(printf '%s' "$rules" | sha256sum)
        [[ $digest =~ ^([a-f0-9]{64})[[:space:]] ]] || exit 1
        rules="@${BASH_REMATCH[1]}"
    fi
    mv arcanum-ce.cfg verified
    if grep -qx 'uap race mod=1' "$ce/defaults.cfg"; then
        [ -f "$ce/ArcanumXRaces.dat" ] || exit 1
        ln -s "$ce/ArcanumXRaces.dat" .
    fi
    saves="$module/Rules/$rules/SaveCE"
    mkdir -p "$saves"
else
    # Legacy settings are editable and the engine parses the race switch.
    ln -s "$ce/ArcanumXRaces.dat" .
fi
if [ ! -d "$saves" ]; then
    # Verify every copy before publishing the folder. Never give the engine
    # a path to the original saves.
    stage=$(mktemp -d "$module/import.XXXXXX")
    shopt -s nocaseglob
    # A .bak doesn't say which generation won. Leave the whole slot
    # for inspection; importing the backup would block every other save.
    declare -A skipped=()
    for file in "$module/Save"/Slot*.bak; do
        [ -f "$file" ] || continue
        name=${file##*/}
        slot=${name:0:8}
        skipped[${slot,,}]=1
        echo "Skipping $slot: original and backup left in $module/Save/ ($name)" | tee -a import.log >&2
    done
    for file in "$module/Save"/Slot*.*; do
        [ -f "$file" ] || continue
        name=${file##*/}
        slot=${name:0:8}
        [ -z "${skipped[${slot,,}]:-}" ] || continue
        cp -p "$file" "$stage/" # a slot can have two names, and the newer one counts
        cmp "$file" "$stage/${file##*/}"
    done
    sync # a power cut must not leave a finished folder with unfinished files
    mv "$stage" "$saves"
fi
ln -s "$saves" modules/Arcanum/

# Options persist, but the build's switches (including SaveCE) always win.
options="$saves/options.cfg"
if [ -f "$options" ]; then
    cp "$options" arcanum-ce.cfg
    printf '\n' >> arcanum-ce.cfg
fi
cat "$ce/defaults.cfg" >> arcanum-ce.cfg
cp arcanum-ce.cfg start.cfg

# The SDL3 shim opens SDL2 by SONAME. Keep spruce's /usr/lib before muOS:
# only the Flip's SDL2 can open this screen.
export LD_LIBRARY_PATH="$ce/lib:$port/libs.aarch64:$LD_LIBRARY_PATH"
export SDL_VIDEODRIVER=sdl2 SDL3SHIM_SDL2_VIDEODRIVER=KMSDRM
export SDL_AUDIODRIVER=sdl2 SDL3SHIM_SDL2_AUDIODRIVER=alsa
# The engine reads the raw joystick. Keep spruce's mapping; don't scan
# PortMaster's entire controller database twice.
unset SDL_GAMECONTROLLERCONFIG_FILE
export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig" SDL_JOYSTICK_HIDAPI=0
export ARC_FLIP_PAD=1
# It writes them here itself, because usually the Flip is just switched off.
# The full selection name can push options.cfg.tmp past the engine's
# path limit. The short link above reaches the same card directory.
export ARC_FLIP_OPTIONS="$scratch/modules/Arcanum/SaveCE/options.cfg"
ulimit -c 0

# Drain even a noisy crash. Keep only the final 64 KiB, written once on exit.
set +e
"$ce/arcanum" 2>&1 | tail -c 65536 > last.log
status=${PIPESTATUS[0]}
[ ! -f import.log ] || cat import.log >> last.log
echo "Arcanum exit: $status" >> last.log
tail -c 65536 last.log > "$ce/log.txt"
if [ "$status" = 0 ] && ! cmp -s start.cfg arcanum-ce.cfg; then
    cp arcanum-ce.cfg "$options.new" && mv "$options.new" "$options"
fi
exit "$status"
