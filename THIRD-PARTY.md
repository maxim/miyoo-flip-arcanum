# Where everything comes from

The changes in this repo are made from Arcanum CE: Community Fixes, so they're under its license, the [Sustainable Use License](LICENSE). In short: you may use or modify the engine for personal, non-commercial or your own internal business purposes. You may distribute it only free of charge for non-commercial purposes, and whoever gets a copy also gets the license and a notice that it was modified. That notice is in [NOTICE](NOTICE), and `./prepare` lists every file it changed, with the date and who changed it, in `engine/CHANGED-FILES.txt`.

The full license texts of everything else are in [licenses](licenses). `./build` puts them into `out/`, and `./package` into `Roms/ports/arcflip/licenses` on the card. If you pass on a build, leave them in.

## In this repo

| What | Authors | Version | License | Changed? |
|---|---|---|---|---|
| The engine's code in `flip/patches` | [Arcanum CE: Community Fixes](https://github.com/maxim/arcanum-ce) by Max Chernyak, based on [Arcanum CE Combat](https://github.com/zsogg/arcanum-ce.combat) by zsogg and [Arcanum Community Edition](https://github.com/alexbatalov/arcanum-ce) by Alexander Batalov and contributors | exact commit in [upstream.env](upstream.env) | [Sustainable Use License 1.0](LICENSE) | Yes, that's what the patches are |
| [Community fixes in the desktop engine](https://github.com/maxim/arcanum-ce/tree/main/history) | Artem Sylchuk ([lu4nik/arcanum-ce](https://github.com/lu4nik/arcanum-ce)), Christophe Domergue, ginkokun, adraenor and Vsevolod Lahutin (xojltoh, [Black Root fix](https://github.com/adraenor/arcanum-modern/pull/186)) ([Arcanum Renaissance](https://github.com/adraenor/arcanum-modern)), and annechay ([Corrosion667/arcanum-ce](https://github.com/Corrosion667/arcanum-ce)), all made from Arcanum Community Edition | each one names its commit. Arcanum Renaissance has its license [since commit `9e370473`](https://github.com/adraenor/arcanum-modern/blob/9e370473/source/LICENSE.md), which includes the earlier ones | [Sustainable Use License 1.0](LICENSE) | Yes, adapted to this engine. The checks on purses, restocking and dropped gold are our own, and follow Christophe Domergue's work on payments in Arcanum Renaissance |
| `BesleyNarrow-Medium.ttf`, the font | [The Besley Project Authors](https://github.com/indestructible-type/Besley), Owen Earl, indestructible type* | 4.000, commit `99d5b97f` | [SIL Open Font License 1.1](licenses/Besley-OFL.txt), without a Reserved Font Name | No |
| `stb_truetype.h`, which draws the font | [Sean Barrett](https://github.com/nothings/stb) and contributors | 1.28 | [MIT](licenses/stb_truetype.txt), or public domain | No |
| The first lines of `kit/Arcanum.sh`, adapted from what PortMaster's ports begin with | [PortMaster](https://github.com/PortsMaster/PortMaster-New), christianhaitian and contributors. Its [port of Arcanum](https://github.com/PortsMaster/PortMaster-New/tree/2fba23b658625079b3569827326df7e4396b60ee/ports/arcanumce) is by Cebion | commit [`2fba23b6`](https://github.com/PortsMaster/PortMaster-New/commit/2fba23b658625079b3569827326df7e4396b60ee) | [MIT](licenses/PortMaster.txt) | Yes |

`flip/files/src/flip/subtitles.c` is our own, but reading a text file beside each movie, one for each voice, is Vsevolod Lahutin's idea, from [Arcanum Renaissance `f8a75d7f`](https://github.com/adraenor/arcanum-modern/commit/f8a75d7f) (Sustainable Use License 1.0). None of its texts are here.

The desktop engine preserves the individual portable fixes as commits with authors, sources and reporter credits. The handheld patches here name the people who changed the files for the Flip.

### The screenshots

The pictures in `screenshots` show art and text from *Arcanum: Of Steamworks and Magick Obscura*. Those belong to their owners and aren't covered by the license here. They're only here to show what our changes do. [GOG](https://www.gog.com/game/arcanum_of_steamworks_and_magick_obscura) and [Steam](https://store.steampowered.com/app/500810/) say about the game: "© 2001 Activision Publishing, Inc. Arcanum and Activision are registered trademarks of Activision Publishing, Inc." Don't use them for anything else. Apart from these pictures, nothing from the game is in this repo.

The picture of the engine without our changes, `conversation-before.png`, shows [Arcanum CE Combat](https://github.com/zsogg/arcanum-ce.combat) as it is at commit `fcbec00e`. The Unofficial Arcanum Patch was installed for all of them.

## Built into the engine

These are downloaded while building, and aren't in this repo.

| What | Authors | Version | License | Changed? |
|---|---|---|---|---|
| [SDL_mixer](https://github.com/libsdl-org/SDL_mixer), which plays sound | Sam Lantinga and contributors | 3.2.2 | [zlib](licenses/SDL3_mixer.txt) | No |
| dr_mp3, in SDL_mixer | [David Reid](https://github.com/mackron/dr_libs) | as in SDL_mixer 3.2.2 | Public domain, or MIT No Attribution | No |
| [SDL](https://github.com/libsdl-org/SDL), only its headers | Sam Lantinga and contributors | 3.4.8 | [zlib](licenses/SDL3-PortMaster.txt) | No |
| [zlib](https://github.com/madler/zlib) | Jean-loup Gailly and Mark Adler | 1.3.2 | [zlib](licenses/zlib.txt) | No |
| [fpattern](https://github.com/alexbatalov/fpattern) | David R. Tribble, packaged by Alexander Batalov | 1.9.1, commit `992b9685` | [MIT](licenses/fpattern.txt) | No |

## Beside the engine, as files of their own

| What | Authors | Version | License | Changed? |
|---|---|---|---|---|
| `libSDL3.so.0`, SDL drawing through the SDL2 that's on the Flip | [Brian Degenhardt (bmdhacks)](https://github.com/bmdhacks/SDL/tree/sdl2-backend), from SDL by Sam Lantinga and contributors | commit [`6057d79b`](https://github.com/bmdhacks/SDL/commit/6057d79baf8321bf190479a699655f06cc2a962f), distributed by PortMaster with [Cebion's port of Arcanum](https://github.com/PortsMaster/PortMaster-New/tree/2fba23b658625079b3569827326df7e4396b60ee/ports/arcanumce) | [zlib, and the notices of its parts](licenses/SDL3-PortMaster.txt) | No, it's PortMaster's file |
| SPIRV-Cross, inside `libSDL3.so.0` | [The Khronos Group](https://github.com/KhronosGroup/SPIRV-Cross), Arm Limited and contributors | commit [`9c3c8e2c`](https://github.com/KhronosGroup/SPIRV-Cross/commit/9c3c8e2cefdd8194b193bb8ed2fdff4d5527e382) | [Apache License 2.0](licenses/SPIRV-Cross-Apache-2.0.txt), and [MIT for some of its headers](licenses/SPIRV-Cross-headers.txt) | No |
| GNU libstdc++ and parts of libgcc, the C++ runtime inside `libSDL3.so.0` | [The Free Software Foundation](https://gcc.gnu.org) and contributors | GCC 11.4.0, from Ubuntu 22.04 | [GPL 3](licenses/GPL-3.0.txt) or later, with the [GCC Runtime Library Exception 3.1](licenses/GCC-Runtime-Library-Exception.txt), which lets programs under other licenses include it | No |
| `libavcodec.so.60`, `libavformat.so.60`, `libavutil.so.58`, which play the movies | [FFmpeg](https://ffmpeg.org) | 6.1.4 | [LGPL 2.1 or later](licenses/FFmpeg-LGPL-2.1.txt), and [the notices of its parts](licenses/FFmpeg-parts.txt) | No, but only the parts for Arcanum's movies are compiled |

### If you pass on FFmpeg

This program uses FFmpeg under LGPL 2.1 or later. You may replace the libraries with ABI-compatible modified versions, modify the program for your own use and reverse-engineer it to debug those changes.

The LGPL wants whoever gets the libraries to be able to get their source, and to replace them with their own. So `./build` puts the complete source, `ffmpeg-6.1.4.tar.xz`, into `out/source`, and `./package` puts it into `licenses` on the card. The `Dockerfile` beside it has the exact commands that compile the libraries. Pass both on along with them. The engine opens them while it runs, so another build of the same version can simply take their place in `Roms/ports/arcflip/ce/lib`.

This software is based in part on the work of the Independent JPEG Group.

## From your own copy, never in this repo

| What | From |
|---|---|
| Arcanum: Of Steamworks and Magick Obscura, by Troika Games | Your own copy from GOG or Steam |
| [Unofficial Arcanum Patch 2.0.2](https://terra-arcanum.com/drog/uap.html), by Drog Black Tooth | You download it. It names no license, so don't pass it on |
| [UAP hotfixes 1.2.1](https://github.com/Dergash/arcanum-uap-hotfixes) and [later corrections through `aafea2dc`](https://github.com/Dergash/arcanum-uap-hotfixes/compare/1.2.1...aafea2dc), by Constantine Dergachev (Dergash) | `./package` downloads the CE release, Murgo's dialogue and five map sectors. Only the tile scripts are taken from the edited sectors, leaving the original objects and lights intact. [The Unlicense](https://github.com/Dergash/arcanum-uap-hotfixes/blob/1.2.1/LICENSE) covers Dergash's contributions |
| The mods for [Arcanum CE Combat](https://github.com/zsogg/arcanum-ce.combat), by zsogg | `./package` downloads them from there. The [Sustainable Use License 1.0](LICENSE) covers zsogg's engine changes |

The last two also contain data from the game and from the unofficial patch, such as whole conversations with a line corrected. Neither license grants rights to that data. So don't distribute `downloads/` or `card/`. They're only for yourself.
