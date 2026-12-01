# Glimmerdeep

16-bit top-down cozy dungeon roguelike built with BlockDS + libnds in C++.

Port for the Nintendo DS based off [the original game build in Phaser](https://github.com/faqro/glimmerdeep).

This is the solo-mode game only (no multiplayer, skins or pets). Today's seeded floors are the same as the Phaser version's for the same date.

## Requirements

- [BlocksDS](https://blocksds.skylyrac.net/docs/) with the [Wonderful Toolchain](https://wonderful.asie.pl/docs/getting-started/) (`arm-none-eabi` GCC, `ndstool`, `grit`, `mmutil`, `maxmod`, `libnds`, `libfat`).
  - Linux / macOS: install the Wonderful Toolchain to `/opt/wonderful`, then:
    ```sh
    wf-pacman -Syu
    wf-pacman -S toolchain-gcc-arm-none-eabi
    wf-pacman -S --needed blocksds-toolchain
    ```
  - Windows: build inside WSL (e.g. Ubuntu) using the Linux steps above. Native Windows builds are not set up here.
- `make` (`sudo apt install build-essential` in WSL/Ubuntu).
- An emulator or a flashcart to run the ROM: [melonDS](https://melonds.kuribo64.net/) is recommended.

The `Makefile` defaults to `BLOCKSDS=/opt/wonderful/thirdparty/blocksds/core`. If BlocksDS is installed elsewhere, override it:

```sh
make BLOCKSDS=/path/to/blocksds/core BLOCKSDSEXT=/path/to/blocksds/external
```

## Build

From the project folder (in WSL on Windows, e.g. `cd /mnt/c/Users/<you>/OneDrive/Desktop/glimmerdeep-ds`):

```sh
make -j8          # produces glimmerdeep.nds
make clean        # remove build output
```

The generated sprites (`gfx/`), game data (`source/data/`), and audio (`audio/`, `nitrofs/bgm/`) are checked in, so you do not need Node.js or the Phaser project just to build the ROM.

## Run

- **melonDS:** open `glimmerdeep.nds`.
- **Flashcart / DSi / 3DS (TWiLight Menu++):** copy `glimmerdeep.nds` to the SD card and launch it. The ROM is DLDI-patched by the loader.

### Controls

| Button | Action |
| :-- | :-- |
| D-Pad | Move / navigate menus |
| L / R | Rotate aim counter-clockwise / clockwise |
| B | Attack / use active item (hold to auto-fire) |
| A | Interact / confirm |
| Y | Dodge |
| X | Next inventory slot |
| START | Pause |
| SELECT | Drop held item |
| Touch (bottom screen) | Pick an inventory slot, open the map, shop and menu buttons |

### Saving

Settings, journal discoveries, run stats and the local leaderboard are saved automatically. Progress is written to both:

- the SD card (`glimmerdeep.sav`) when a FAT card is available, and
- the cartridge's backup memory. In melonDS this is `glimmerdeep.sav` next to the ROM, created the first time something is saved (it appears once the emulator is closed normally).

To also have an SD card in melonDS, enable *DLDI* in its emulator settings.

### Daily seed

PLAY SOLO starts today's seeded run, exactly like the Phaser game. The date comes from the console's clock, so a wrong DS clock gives a different dungeon. The first run plays the tutorial.

## Project layout

```
Makefile        BlocksDS ARM9 + ARM7 (maxmod) build, NitroFS and soundbank
source/         C++ game code
  core/         input, audio (maxmod), save, fixed-point math, seeded RNG
  data/         generated from the Phaser data (do not edit by hand)
  game/         floor generation, items, puzzles, shared types
  gfx/          renderer, tile/sprite code, font
  scenes/       menu, journal, leaderboard, settings, game over, credits, gameplay
gfx/            sprite atlases and splash (generated PNG + .grit files)
audio/          sound effects (generated WAV) packed into the maxmod soundbank
nitrofs/        files embedded in the ROM (streamed music)
tools/          asset / data / audio generators and the parity checker
```

## Regenerating assets and data

These scripts read the Phaser project, which they expect at `C:/Users/faraa/OneDrive/Desktop/glimmerdeep`. Edit the paths at the top of each script if it lives elsewhere. They need Node.js 22+, and `ffmpeg` on `PATH` for the audio and splash steps.

```sh
node tools/export_data.mjs       # source/data/*.hpp from the Phaser data files
node tools/export_assets.mjs     # gfx/*.png, gfx/*.grit and source/gfx/asset_ids.hpp (runs PixelArtGenerator)
node tools/export_nyar_art.mjs   # source/gfx/nyar_art.hpp: Nyarlathotep's baked body frames and tentacle blobs
./tools/convert_audio.ps1        # audio/*.wav, nitrofs/bgm/*.wav, tone samples (PowerShell)
```

After regenerating, run `make` again.

## Checking that the dungeon matches Phaser

```powershell
.\tools\parity\verify_parity.ps1                      # today + the next 6 days
.\tools\parity\verify_parity.ps1 2026-12-24 2027-01-01
```

This runs the Phaser generator and the DS generator for each day and floor and diffs every room (layout, enemies, loot, shops, puzzles, and so on). It needs Node.js, WSL and `g++`.