# Super Shot Soccer: static recompilation for Symbian S60v3

Super Shot Soccer (PlayStation, Tecmo, USA) running **natively on Symbian S60 3rd Edition phones** such as the Nokia E72 and E63. This is not an emulator, and there is no decompilation of this game either: a tool translates the game's MIPS program into C on your computer, the C is compiled for the phone's ARM11 processor, and the PlayStation's graphics, geometry, sound, film, disc and memory card parts are replaced by code written for the phone.

**No game data is included**, no translated game code and no ready-made .sisx. You need your own disc: USA version, SLUS-01464, as 7 `.bin` tracks of 2352 byte sectors.

## Features
- Software renderer in whole-number and ARM assembler code: no graphics chip or float unit needed
- All films, music from the disc's audio tracks, sound effects
- The whole disc in one packed `.cdz` file: 117 MB instead of 424 MB, with the same pictures and the same sound
- Three keys for the super shots
- Save states, 3 slots, and the game's own SAVE / LOAD
- 3D resolution FULL, 320x240, 256x192 or 192x144: only field and players get smaller, score, radar and text stay sharp
- Launcher: 3D resolution, frame skip, dithering, volume, FPS display, key settings

## State
Version 1.0. Earlier versions ran smoothly on a Nokia E72 and E63. Version 1.0 is new in reading the `.cdz`: tested on a PC, where pictures, memory and sound are equal to the version before, but not yet on a phone.

Not tested: penalties, extra time, two players, the end films, winning a tournament, and the Nokia E6 build.

## Install
1. Pack your disc: `python3 tools/cdz/pack.py "Track 1.bin" "Track 2.bin" ... "Track 7.bin" SuperShotSoccer.cdz` (all 7 tracks in order, needs gcc)
2. Make the folder `Data\sss` on the memory card (`E:\Data\sss`) and copy the `.cdz` into it. The 7 `.bin` tracks work too when there is no `.cdz`; their names must end with the track's number, such as `Super Shot Soccer (Track 1).bin`
3. Install the .sisx, open "Super Shot Soccer" and choose PLAY GAME

Keep your `.bin` files: of the music the `.cdz` holds only every second frame, which is all the 22050 Hz mixer uses, so it does not give the disc back.

A save state only fits the program version that made it. The game's own saves lie in `Data\sss\card` and stay valid. If something goes wrong, `log.txt` and `crash.txt` in `Data\sss` tell where.

## Keys (all can be changed in the launcher)
| Key | Action |
|---|---|
| D-pad | direction, menus |
| OK, D or 7 | Circle |
| S or 5 | X |
| A or 0 | Square |
| E or 9 | Triangle |
| Left soft key, P or Enter | Start |
| Right soft key or C | Select |
| R / T / W / Q | R1 / R2 / L1 / L2 |
| Z / X / V | super shot 1 / 2 / 3 (L1 + Triangle / Square / X), hold until it starts |
| Space, # or F | save / load state |
| Call or H | FPS display |
| Backspace | leave the game |

On the E63 use 3D resolution 192x144 (the default there) and Dithering OFF.

## Build
1. `tools/prepare.sh <folder with the .bin tracks>` takes the game's files from your disc and translates the program into `build/gen`
2. `bash pc/mk.sh` builds the PC test program, `bash pc/run.sh art pc/art.txt` takes a picture of the title with it, and `python3 tools/art.py` makes the icon and launcher pictures from it (they are the game's art: do not publish them)
3. Put `SIGNKEY=<path of your .cer/.key without extension>` in `local.env`
4. `./build_symbian.sh` makes `dist/SuperShotSoccer_S60v3.sisx`, `./build_symbian.sh e6` a build for the Nokia E6 (untested)

Tools: Linux, GnuPoc with GCCE and the S60 3.2 SDK (`~/symbian/env.sh` sets the paths, or `SYMBIAN_ENV` in `local.env`), clang of the Android NDK in `~/Android/Sdk/ndk`, Python 3 with Pillow, and the Unicorn library for the emulator in `pc/run.c` (its path is in `pc/arm.sh`).

## How it fits together
| Path | Contents |
|---|---|
| `tools/rec.py` | the translator: MIPS program and its 2 overlays to C |
| `tools/funcs.txt`, `tools/hot.txt` | the program's functions; those a phone's profile found busy |
| `src/rec.h` | registers and memory of the translated code |
| `src/rt.c` | the console around it: clock, disc, pads, memory card, tasks, frame skip. `H(name)` or `HA(address)` stands in for a function, `HW(address)` wraps one |
| `src/disc.h`, `src/cdz.c`, `src/cda.c` | the disc: `.bin` tracks or the packed `.cdz`, and its music |
| `tools/cdz/` | packs the disc and checks the result |
| `src/gpu.c` | graphics: display lists, triangles, low-resolution 3D |
| `src/gte.c` | geometry unit, and native versions of the busiest routines |
| `src/spu.c` | sound: voices, echo, music |
| `src/film.c` | films |
| `src/state.c`, `src/popup.c` | save states and their window |
| `src/show.c` | picture to the screen |
| `symbian/src/main.cpp` | launcher, screen, sound output, keys, log |
| `pc/` | test program for Linux and an ARM11 emulator with a time estimate |

Tests: `pc/run.sh NAME SCRIPT` plays a key script and collects pictures. `pc/cdzcmp.sh OLDPROGRAM SCRIPT...` plays scripts with an older test program on the `.bin` tracks and with the new one on the `.cdz` (`CDZ=<full path>`), and compares pictures, memory and sound. `pc/arn.sh NAME SCRIPT BLANK PICTURES` runs the phone's code in the emulator and tells the cost of each function. A file `prof.on` in `Data\sss` switches on a profiler that writes `prof.bin`; `tools/prof2.py prof.bin <symbols>` shows where the time went.

## License
GPL-3.0, see `LICENSE`; other people's parts are listed in `THIRD_PARTY_NOTICES.md`. Super Shot Soccer belongs to its owners; this is an unofficial project without any game files.
