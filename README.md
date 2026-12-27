# Glimmerdeep

16-bit top-down cozy dungeon roguelike built with BlockDS + libnds in C++.

Port for the Nintendo DS based off [the original game build in Phaser](https://github.com/faqro/glimmerdeep).

Besides solo play it has experimental join-only online co-op (CO-OP on the title menu). There is no skin choice on DS: every player is drawn with the Indigo skin, and others see DS players in it. Today's seeded floors are the same as the Phaser version's for the same date. To keep the load on the DS low, it asks other players for a smaller "lite feed" (its own room's state, attacks and shots at a reduced rate, the rest of the floor only when it changes) and prefers not to forward other players' messages. It also leaves out the non-interactive room props (lanterns, mushrooms and their floor-themed versions). While downed you spectate a teammate (left / right switches), your body stays where it fell, and your state names the watched room (`vgx` / `vgy`) so it is fed to you. Puzzle progress, solves and opened secret walls are shared (`puzzle` / `secret` interact events), and only the host spawns a puzzle's reward. Teammates' attacks and item effects are replayed as visuals, so their damage is only applied by their own game. So that states don't queue up behind a stall, the others pause the feed while the DS is silent, and it discards ones more than 5 s old unread. The protocol is in `source/net/lite_feed.hpp`, shared with the other console ports and mirrored by the Phaser version's `LiteFeed.ts`.

## Requirements

- [BlocksDS](https://blocksds.skylyrac.net/docs/) with the [Wonderful Toolchain](https://wonderful.asie.pl/docs/getting-started/) (`arm-none-eabi` GCC, `ndstool`, `grit`, `maxmod`, `libnds`, `libfat`, `dswifi`). Use the BlocksDS release the Wiistero pack was built with (the `toolchain` field in `wiistero/*.pack.json`, currently v1.25.0): newer releases can fail to link it. GitHub Actions picks that release automatically.
  - Linux / macOS: install the Wonderful Toolchain to `/opt/wonderful`, then:
    ```sh
    wf-pacman -Syu
    wf-pacman -S toolchain-gcc-arm-none-eabi
    wf-pacman -S --needed blocksds-toolchain
    ```
  - Windows: build inside WSL (e.g. Ubuntu) using the Linux steps above. Native Windows builds are not set up here.
- `make` (`sudo apt install build-essential` in WSL/Ubuntu) and `python3` (asset conversion and linking; standard library only).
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

The generated sprites (`gfx/`, `gfx_nitro/`), game data (`source/data/`), and audio (`audio/`, `audio_bgm/`) are checked in, so you do not need Node.js or the Phaser project just to build the ROM. Online co-op uses the prebuilt Wiistero DS pack in `wiistero/` (replace the pack there to update it).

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

## Memory: what is loaded when

The DS has 4 MB of RAM, so most of the game is read from the ROM file only when needed (NitroFS):

- **Audio** is packed into one SDAT per context: `common` (menu/UI tones), `menu` (title and credits music), `game` (effects and floor music) and one per floor with ambience (rain, wind, acid rain, boss laugh). Single player loads the game effects and the first floor's rain at boot, so starting a run doesn't wait on the card; other ambiences load when their floor is reached, behind a black screen. Online play uses `_lo` variants: IMA-ADPCM at a quarter of the sample rate.
- **Sprites** share one 256-colour palette. The sheets are copied straight to VRAM at boot; only Nyarlathotep's body is loaded on floor 7.
- **Online code** (Wiistero, WebRTC, TLS, dswifi) is linked as an overlay (`online.ovl`, about 1.3 MB) that is only loaded when CO-OP is first opened. Until then that memory holds audio samples. `tools/link_online.py` writes `build/online_refs.txt`, which lists every reference from the resident program into the overlay.

Text, the bottom-screen UI and scene changes are drawn off screen and shown during VBlank, so a half-drawn frame is never visible.

## Project layout

```
Makefile        BlocksDS ARM9 + ARM7 (maxmod, dswifi) build and NitroFS
source/         C++ game code
  core/         input, audio (maxmod), save, online code overlay, fixed-point math, seeded RNG
  data/         generated from the Phaser data (do not edit by hand)
  game/         floor generation, items, puzzles, shared types
  gfx/          renderer, tile/sprite code, font
  net/          co-op session (Wiistero), Wi-Fi setup, TURN credentials
  scenes/       menu, journal, leaderboard, settings, game over, credits, co-op, gameplay
gfx/            font (generated PNG + .grit)
gfx_nitro/      sprite atlases and splash (generated PNG), converted for NitroFS
audio/          sound effects (generated WAV)
audio_bgm/      music (generated WAV)
nitrofs/        other files embedded in the ROM
tools/          asset / data / audio generators, the build_assets and link_online build steps, and the parity checker
wiistero/       prebuilt Wiistero DS pack
```

## Regenerating assets and data

These scripts read the Phaser project, which they expect at `C:/Users/faraa/OneDrive/Desktop/glimmerdeep`. Edit the paths at the top of each script if it lives elsewhere. They need Node.js 22+, and `ffmpeg` on `PATH` for the audio and splash steps.

```sh
node tools/export_data.mjs       # source/data/*.hpp from the Phaser data files
node tools/export_assets.mjs     # gfx/font.png, gfx_nitro/*.png and source/gfx/asset_ids.hpp (runs PixelArtGenerator)
node tools/export_nyar_art.mjs   # source/gfx/nyar_art.hpp + nitrofs/gfx/nyar_body.bin: Nyarlathotep's baked art
./tools/convert_audio.ps1        # audio/*.wav, audio_bgm/*.wav, tone samples (PowerShell)
```

After regenerating, run `make` again.

## Checking that the dungeon matches Phaser

```powershell
.\tools\parity\verify_parity.ps1                      # today + the next 6 days
.\tools\parity\verify_parity.ps1 2026-12-24 2027-01-01
```

This runs the Phaser generator and the DS generator for each day and floor and diffs every room (layout, enemies, loot, shops, puzzles, and so on). It needs Node.js, WSL and `g++`.
