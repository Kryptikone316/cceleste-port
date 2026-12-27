# Celeste Classic for the Datafrog SF3500

An unofficial port of *Celeste Classic* (the 2015 PICO-8 game by Maddy Thorson and Noel Berry) to the Datafrog SF3500 and the
other TreeFrogUI handhelds. It runs [ccleste](https://github.com/lemon32767/ccleste) 1.4.0 (lemon32767's C translation of the
game) on the device's own display, audio and gamepad interfaces.

**The game's graphics, sounds and music are not part of this repository or of the packaged port.** You bring them: they are the
`data` folder of the ccleste release. See [Getting the game's files](#getting-the-games-files) and `NOTICE.md`.

## Getting the game's files

The port needs the game's data (graphics, sound, music), which is not in this repository. It is the `data` folder of the ccleste
release; the card-side steps, with troubleshooting, are in the
[setup guide](https://github.com/tzubertowski/TreeFrogUI_PortsCollection/blob/main/docs/setup/celesteclassic.md). In short:

1. Download `ccleste-win.zip` from the [ccleste v1.4.0 release](https://github.com/lemon32767/ccleste/releases/tag/v1.4.0)
   (under Assets).
2. Copy it, **without unzipping it**, into `roms/ports/celesteclassic/gamedata/` on the card.
3. Start **Celeste Classic** under Games → Ports and press A.

A "Download ZIP" of the ccleste repository works too, and so does an unpacked `data` folder placed in `gamedata/`. The port finds
the files inside the zip itself, whatever the zip is called; nothing is unpacked. If the files are missing, the launcher's shared
check writes TreeFrogUI's missing-files page request and the program goes back to the menu; `log.txt` says what it did not find.

## Controls

| Button | Action |
|--|--|
| D-pad | Move; look up / down |
| A | Jump |
| B | Dash |
| Start | Pause |
| X | Screenshake on / off |
| L1 + R1 (hold about a second) | Back to the start of the game |
| Select + Start (hold) | Leave the game |

## What is in this repository

| Path | What |
|--|--|
| `src/frontend.cpp` | The game's front end: drawing, input, sound, menus, main loop |
| `src/scores.cpp`, `src/settings.cpp` | The high score (stage, strawberries) and the sound options, and their files |
| `src/gamefs.cpp` | Finds the player's data files, in a folder or inside a zip (own small zip reader, deflate from stb_image) |
| `src/sf3500/` | Display (HCGE through the device driver), audio mixer and driver output, gamepad (`/tmp/joy_key`), device settings (`tfenv.h`) |
| `upstream/` | ccleste 1.4.0's game logic, unchanged (`upstream/UPSTREAM.md`) |
| `patches/gcc6-fixedp.patch` | Applied to a temporary copy of `celeste.c` at build time, see below |
| `tests/` | Logic test, loader test, QEMU run |

### Menu, high score and options

The game's own title screen is the backdrop of a main menu (Play Celeste Classic, High Score, Options, Exit Game), drawn with the
game's font, strawberry sprite and sounds, so the port adds no assets of its own. Start opens a pause menu (Continue, Options, Main
Menu). `src/scores.cpp` keeps the best run, stage first and then strawberries; since the game has no score, it reads what the game
says through the print and sound callbacks (the room titles, the strawberry sound, the summit screen), so `celeste.c` stays
untouched. `src/settings.cpp` keeps the sound options (effects and music: on/off and volume 0-10, plus mute). Both are saved in
`save/` next to the game folder.

### Fixed point

The game's numbers are PICO-8's 16.16 fixed point. The port builds the logic with ccleste's `CELESTE_P8_FIXEDP` option, which is
exact to the original and uses only integer arithmetic, so the device's rare wrong results from `sinf`, `floorf` and `fmodf`
cannot touch the physics. (The Ogg Vorbis decoder, which sets up its tables once when the game starts, still calls libm.)
That option needs `celeste.c` compiled as C++, and the Codescape GCC 6.3 toolchain cannot compile three of its designated
initializers, so `build_sf3500.sh` builds a copy with `patches/gcc6-fixedp.patch`, which writes the same assignments out in
the same order. `upstream/celeste.c` stays as published.

## Building

Needs the Codescape MIPS MTI toolchain (GCC 6.3) and an SDL 1.2 sysroot, as for the other SF3500 ports:

```
SF3500_TC=/path/to/toolchain ./build_sf3500.sh        # -> build-sf3500/ccleste.stripped.mipsel
```

## Tests

- `tests/run_logic_test.sh fixed|float` plays ccleste's own test input (3020 frames) through the game logic on the host and
  under `qemu-mipsel-static` and requires identical results at every 100-frame checkpoint.
- `tests/gamefs_test.cpp` builds for the host and checks the data lookup against a zip, a repository zip, an unpacked folder
  (any case), and incomplete or wrong input.
- `tests/run_scores_test.sh` checks `src/scores.cpp` on the host and under QEMU against the game's real drawing code (real rooms,
  a real strawberry pickup, the real summit screen): 52 checks.
- `tests/run_menu_test.sh <pad script> <gamedata> <seed save folder> <frames> <frames to save>` runs the real binary under QEMU
  with a scripted pad (`tests/pad-walkthrough.txt` walks through every screen) and saves screenshots; with saved options it also
  reports the audio that reached the driver (mute, music off, volume 5 and so on).
- `tests/run_qemu_test.sh <gamedata folder> [frames]` runs the real binary under QEMU with a stand-in driver and writes frames
  as PPM files and reports the audio it was given.

## Other ways to play it

The PICO-8 cores that come with TreeFrogUI (fake08, picante8, retro8) can play the original `Celeste.p8.png` cartridge from
`roms/pico8`; that is the way to play the cartridge exactly as published, and the rest of the PICO-8 library. This port is the
dedicated version: it runs the game's code natively, needs no cartridge, starts from its own entry under Games → Ports, and adds
the menu, high score (stage and strawberries), pause menu and separate effect and music volumes with a mute.

## Licence

See `NOTICE.md`. In short: the port's own code is GPL-3.0-or-later; the game logic in `upstream/` and the game's data are not
ours and carry no licence.
