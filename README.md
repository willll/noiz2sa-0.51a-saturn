# noiz2sa-0.51a-saturn

Sega Saturn-focused port and modernization of Kenta Cho's abstract shoot-em-up **Noiz2sa**.

## Download

**[Noiz2sa for Saturn v1.0](https://github.com/willll/noiz2sa-0.51a-saturn/releases/tag/v1.0)**:
the CD image, `noiz2sa.cue` + `noiz2sa.bin`. Keep both files in the same folder and open
the `.cue` in an emulator or an optical drive emulator, or burn it to a CD-R. Newer
versions will be on the [releases page](https://github.com/willll/noiz2sa-0.51a-saturn/releases).

## Screenshots

[![Noiz2sa gameplay on Saturn (click for the 40 s video with sound)](doc/media/gameplay.gif)](doc/media/gameplay.mp4)

[Gameplay video, 40 s with sound (MP4)](doc/media/gameplay.mp4)

| Title screen | Stage 7 | Stage 7 boss |
|---|---|---|
| ![Title screen with the stage select and attract demo](doc/media/title.png) | ![Stage 7 bullet patterns](doc/media/gameplay-1.png) | ![Stage 7 boss barrage](doc/media/gameplay-2.png) |

Captured in Mednafen from the CD image. The gameplay clips use a capture build that auto-fires and keeps the ship
alive, so the ship stays still.

## Project Description

This repository contains the Saturn build of Noiz2sa with platform integrations for:

- SDL and SDL_mixer Saturn integration
- SaturnRingLib integration
- BulletML-based barrage pattern system
- CMake-based cross-build flow for Saturn toolchains

Recent maintenance in this fork includes:

- migration of the top-level game sources in `src/` from C to C++
- a documented BulletML binary format (`.blb`)
- XML-to-binary conversion tooling in `tools/`
- Complete SaturnRingLib CMake integration with shared.mk feature parity

The Saturn title screen uses sprite-based title glyphs loaded from the original title image assets (`TITLE*.TGA`), following the layout conventions used by the Windows 0.52 release and the GP32 codebase.

### Historical Context

Noiz2sa is one of Kenta Cho's early ABA Games freeware shooters, first released for Windows in 2002 and listed on the official ABA Games page as version 0.52. Contemporary descriptions characterize it as an abstract top-down shooter focused on dense projectile patterns, precision movement with a slowdown key, and score optimization through chained green-star collection rather than weapon-upgrade progression. Community-maintained game catalogs also record later ports to additional platforms.

Sources:

- [Official Noiz2sa page (ABA Games)](https://www.asahi-net.or.jp/~cs8k-cyu/windows/noiz2sa_e.html)
- [ABA Games catalog](https://www.asahi-net.or.jp/~cs8k-cyu/)
- [MobyGames: Noiz2sa](https://www.mobygames.com/game/noiz2sa)

### Sega Saturn Controls

- D-Pad: Move ship (in game), navigate stage select (title)
- A or B: Fire (in game), confirm/start stage (title), skip the game-over and stage-clear screens
- L or R: Slow down the ship (hold)
- X / Y: Sound-effect volume down / up (kept at the next save of the options or hi-scores)
- Z: Colours: cycles the original colours, the blue theme of the NOIZ2SA PSP port and COLORBLIND, a high-contrast theme (kept at the next save of the options or hi-scores)
- C: Background boards filled or outlines only (not saved)
- START: Pause / resume during gameplay

Notes:

- Pause is toggled with START only while in-game.
- The OP box on the title menu (right of QUIT) opens the options: colours (PSP,
  original, or COLORBLIND: high contrast on a black background, bullets white and yellow,
  ship blue, enemies orange and purple, safe for red-green colour blindness), screen orientation (normal, tate clockwise, tate anticlockwise),
  MUSIC and SFX volume (0 silent to 7 loudest; SFX plays a sample at the new level) and
  CREDITS. Up / down picks an option, left / right or A / B changes it, BACK returns.
  CREDITS scrolls the authors, libraries, music and licences; A or B returns. When an
  option changed, BACK saves the options to backup memory with the hi-scores, and they
  are used again at the next boot. Saves from older versions keep their hi-scores and
  start with the default options (original colours, normal screen, full volume).
- X, Y, Z and C work on every screen, including the title and pause.
- The legacy PC controls listed later in this README are kept for historical reference.

## Building

### Everyday Commands

`build_and_deploy.sh` wraps the build, the tests and the hardware upload:

```bash
./build_and_deploy.sh --build-only   # release CD image: BuildDrop/noiz2sa.cue + .bin
./build_and_deploy.sh                # release build, then run it in Mednafen
./build_and_deploy.sh --test         # build and run the 10 CTest suites (~8 min)
./build_and_deploy.sh --saturn       # HW_DEBUG build uploaded to a real Saturn
```

The HW_DEBUG build replaces `cd/data/0.bin`: run `--build-only` again before using the
release CD image.

### With CMake

The build loads the toolchain file `sega_saturn.cmake` (default
`/opt/saturn/CMake/sega_saturn.cmake`) and finds SaturnRingLib from `-DSRL_ROOT=<path>`,
else `SRL_INSTALL_ROOT`. Pass `-DSRL_ROOT` on the first configure if the environment
points at an older SaturnRingLib.

Prerequisites on PATH for the default full CD image flow:

- `IPMaker` (from Saturn toolchain)
- `xorrisofs` (package: `xorriso`)
- `iso2raw` (from SaturnRingLib tool setup)

```bash
# Configure (toolchain auto-loaded)
cmake -B build

# Build (automatically creates .bin file and asset directories)
cmake --build build
```

**Build Outputs:**
- `BuildDrop/noiz2sa.elf` - Main executable
- `cd/data/0.bin` - The game as the CD's boot program
- `cd/data/IP.BIN` - CD boot sector
- `BuildDrop/noiz2sa.iso` - Data track only (no music)
- `BuildDrop/noiz2sa.bin` + `BuildDrop/noiz2sa.cue` - Full CD image with the music tracks: run or burn the `.cue`

See [doc/BUILD_GUIDE.md](doc/BUILD_GUIDE.md) for the CD image steps and the music track list.

### Tate Mode (TV on its side)

Like the PSP port, the game can be played on a TV turned on its side: pick SCREEN
TATE CW (TV turned clockwise) or TATE CCW (anticlockwise) in the title menu's options
(OP). The playfield is then turned and enlarged by 4/3 to fill the screen's height,
and the side panels (score, stage, lives) are shown at half size over its edges, as
in normal mode.

A build can also start in tate when no options are saved yet:

```bash
cmake -B build -DNOIZ2SA_TATE=1   # default orientation: 1 = TV turned clockwise, 2 = anticlockwise, 0 = normal
cmake --build build
```

The D-pad is not turned: up still moves the ship up the playfield. The loading screen
is not turned.

### Smoke on the CD block's SH-1 (Fenrir)

Every Saturn has a third CPU, the SH-1 in the CD block. On a console whose drive is a
Fenrir, the disc's header makes the CD block load the SH-1 firmware of
[Sega-Saturn-CDblock-SH1-Demo](https://github.com/LysergicWarp/Sega-Saturn-CDblock-SH1-Demo)
(`cd/data/SH1EXT.BIN`), and the game hands it the original game's smoke: the trails that
drift and fade behind explosion fragments, at half resolution (`sh1/smoke-module.c`,
`src/sh1_smoke.h`). Elsewhere (an optical drive, an emulator, the dev cart) the game
finds no SH-1 firmware at boot and runs without smoke, as before.

The two disc files are committed. After changing the module, rebuild `cd/data/SMOKE.BIN`
with the demo's module kit, copied into `sh1/module-kit/` (Docker and an SH-1 GCC image
needed, by default the demo's; `SH1_IMAGE` names another):

```bash
tools/build_sh1_smoke.sh
```

To test without a console, run the disc in that demo's Beetle Saturn build with the
CD-block emulator (`docker/check.py --cd-block ...`).

### Documentation

- [doc/README.md](doc/README.md) - Index of all documentation
- [doc/BUILD_GUIDE.md](doc/BUILD_GUIDE.md) - Build instructions, configuration options and the CD image
- [doc/HW_DEBUG_GUIDE.md](doc/HW_DEBUG_GUIDE.md) - Hardware debug mode for real Saturn testing with development cartridges
- [doc/DRAWING_SYSTEM.md](doc/DRAWING_SYSTEM.md) - How a frame reaches the screen, and rules learned on hardware
- [src/bulletml_binary/BINARY_PARSER_README.md](src/bulletml_binary/BINARY_PARSER_README.md) - BulletML binary parser integration guide
- [doc/BINARY_FORMAT.md](doc/BINARY_FORMAT.md) - BulletML binary format specification

## Testing

Nine of the ten tests run Saturn SH2 code under Mednafen; the XML parser test runs in Python on the host.

### Run All Registered CTest Suites

```bash
cmake -B build
cmake --build build
cd build
ctest -V
```

### Run Specific CTest Suites

```bash
# SH2 collision campaign (emulator-backed)
ctest -R sh2_collision_campaign -V

# SH2 background animation campaign (emulator-backed)
ctest -R sh2_background_animation_campaign -V

# SH2 factory campaign (emulator-backed)
ctest -R sh2_factory_campaign -V

# BulletML parity test (SH2, emulator-backed)
ctest -R bulletml_parity_test -V

# BulletML latch recovery test (SH2, emulator-backed)
ctest -R bulletml_latch_recovery_test -V

# Hi-score persistence test (SH2, emulator-backed)
ctest -R hiscore_persistence_test -V

# Memory pressure policy test (SH2, emulator-backed)
ctest -R memory_pressure_policy_test -V

# Title menu smoke test (emulator-backed)
ctest -R title_menu_smoke_test -V

# Frame tick test (SH2, emulator-backed)
ctest -R frame_ticks_test -V

# Recursive XML parser test (python)
ctest -R bulletml_all_xml_recursive_test -V
```

### Run Campaign Scripts Directly

```bash
# Collision campaign
bash Tests/test_campaign.sh --emulator mednafen --strict

# Collision campaign on USBGamers with PSU-assisted power-cycle preflight
bash Tests/test_campaign.sh --emulator USBGamers --psu-ip saturnpsu.local --strict

# Background campaign
bash Tests/test_background_campaign.sh --emulator mednafen --strict

# BulletML SH2 campaign
bash Tests/test_bulletml_campaign.sh --emulator mednafen --strict

# Factory SH2 campaign
bash Tests/test_factory_campaign.sh --emulator mednafen --strict
```

Supported emulator argument values for campaign scripts:

- `mednafen` (default)
- `kronos`
- `USBGamers`

Notes:

- Emulator-backed campaign scripts reconfigure CMake with `SRL_LOG_OUTPUT=EMULATOR` before building so runtime traces and UT completion markers are visible in the emulator log.
- `ctest -V` does not currently register a dedicated SH2 BulletML campaign entry. Use `Tests/test_bulletml_campaign.sh` directly.
- The SH2 BulletML campaign is currently built with `BULLETML_SKIP_CD_TESTS` (CD-file-dependent manifest parity test is skipped in campaign runs).
- For real hardware (`USBGamers`), the campaign scripts now run a required preflight before upload. Use `--psu-ip` to include automatic PSU power-cycle:

```bash
# Manual power-cycle preflight
bash Tests/test_campaign.sh --emulator USBGamers --strict

# PSU-assisted preflight (recommended for hardware automation)
bash Tests/test_campaign.sh --emulator USBGamers --psu-ip saturnpsu.local --strict
```

- If preflight reports `device not found`, campaign run is aborted before upload. Repeat power-cycle + `usbreset` and retry.

Additional test implementation details and historical status are documented in:

- [Tests/BULLETML_PARITY_TEST_README.md](Tests/BULLETML_PARITY_TEST_README.md)

## Hardware Testing

For testing on real Sega Saturn hardware with development cartridges (USBGamers) and optional remote power control:

```bash
# Build in HW_DEBUG mode (no CD assets, embedded patterns)
cmake -B build_hw_debug -DHW_DEBUG=ON
cmake --build build_hw_debug

# Upload to Saturn hardware
./tools/run_on_saturn.bat
```

See [doc/HW_DEBUG_GUIDE.md](doc/HW_DEBUG_GUIDE.md) for complete instructions, including optional ESP-SaturnPSU_Control device integration for automated hardware control via REST API.

### CPU Profiler Build

The `profiler` preset builds the normal game with SaturnRingLib's CPU profiler (`srl_profiler.hpp`). The profiler is only on SaturnRingLib's `feature/profiling` branch: build with `-DSRL_ROOT` pointing at a checkout of that branch (see [doc/BUILD_GUIDE.md](doc/BUILD_GUIDE.md#required-saturnringlib)). Functions in the gameplay hot path (`foe.cc`, `foecommand.cc`, `barragemanager.cc`, `screen.cpp`, `background.cpp`) are timed on both SH-2s, and a report is streamed over the DevCart every 60 frames. Time spent in files that aren't instrumented counts toward the instrumented function that called them.

```bash
cmake --preset profiler
cmake --build --preset profiler

# On the rig: start the DevCart relay, record, then read the result.
# SRL = the profiling checkout the build used (SRL_ROOT in build-profiler/CMakeCache.txt),
# not $SRL_INSTALL_ROOT, which can point at another copy.
SRL=/path/to/SaturnRingLib-profiling
ftx -g 1234 &
python3 $SRL/tools/scripts/srl_prof_capture.py capture.bin --seconds 30
python3 $SRL/tools/scripts/srl_prof.py BuildDrop/noiz2sa.elf capture.bin
# Frame timeline for ui.perfetto.dev
python3 $SRL/tools/scripts/srl_prof.py BuildDrop/noiz2sa.elf capture.bin --format perfetto -o trace.json
```

- Read the capture with the same `BuildDrop/noiz2sa.elf` that recorded it. Every preset writes to `BuildDrop/`, so rebuilding another preset replaces it.
- `-DSRL_PROFILER_SAMPLE_HZ=16000` adds a PC sampler that also sees SGL and other code built without hooks. Its interrupt time is charged to whatever it interrupts, so leave it off when timing functions exactly.
- `-DSRL_PROFILER_REPORT_FRAMES=0` turns streaming off; read the tables with GDB instead (`DEBUG=ON`, then `srl-prof-dump` from SRL's `tools/scripts/srl_prof.gdb`).
- Choose which files to time with `-DSRL_PROFILE_SOURCES="src/foe.cc;src/screen.cpp"`. Empty means all game sources, but that costs about 120 KB more HWRAM and doesn't fit beside the game.
- Cost with the preset: about 108 KB of HWRAM (41 KB of tables plus profiler code compiled into every file) and 32 KB of LWRAM, and every instrumented call gets slower. Use the numbers to compare functions with each other, not as real frame times. Shrink the tables with `-DSRL_CUSTOM_CCFLAGS="-DSRL_PROFILER_MAX_FUNCS=256 -DSRL_PROFILER_MAX_ARCS=512"`.
- Known issue (2026-10-30): under mednafen, streaming reports crash the game about 46 s after boot, inside `SRL::Core::VblankHandling()`. With `-DSRL_PROFILER_REPORT_FRAMES=0` it runs normally. It hasn't been tried on hardware yet.

## Development Environment

Recommended external tooling used in this project workflow:

- [Saturn-SDK-GCC-SH2](https://github.com/willll/Saturn-SDK-GCC-SH2): GCC SH-2 toolchain for Sega Saturn development.
- [saturn-docker](https://github.com/willll/saturn-docker): Containerized build environment for reproducible Saturn builds.
- [ftx](https://github.com/willll/ftx): Development cartridge interface/tooling for upload and debug workflows.
- [ESP-SaturnPSU_Control](https://github.com/willll/ESP-SaturnPSU_Control): Hardware power-control integration used for real-Saturn automated testing.

- [Jump to Upstream / Legacy Readme](#sym:Upstream)

<a id="sym:Upstream"></a>
## Credits

The same as the title menu's CREDITS page (`kCredits` in `src/attractmanager.cpp`).

| | |
|---|---|
| Original game | Kenta Cho, ABA Games, (c) 2002 |
| Saturn port | willll |
| BulletML | Kenta Cho |
| libBulletML | shinichiro.h |
| Based on | noiz2sa PC 0.51, the GP32 port and the colours of the noiz2sa PSP port |
| SaturnRingLib | ReyeMe, Roberto Duarte, 7shades, willll, nemesis-saturn, jae686 (MIT licence) |
| SGL | SEGA |
| SaturnMathPP | Roberto Duarte (MIT licence) |
| TLSF allocator | Matthew Conte (BSD licence) |
| Ponesound driver | ponut64 |
| Ponesound-SRL, SMPC backup, decompression | Maschine (MIT licence) |
| SH-1 firmware | [Sega-Saturn-CDblock-SH1-Demo](https://github.com/LysergicWarp/Sega-Saturn-CDblock-SH1-Demo), LysergicWarp (BSD 3-Clause licence, see `sh1/LICENSE`): `cd/data/SH1EXT.BIN` is its disc extension and card firmware |
| Music | Stages 1-5: noiz2sa original. Stages 6-10: Neon Techno (Drozerix), absolute xtc (m0d), wild perspective (m0d), Bassline Techno (Katie Cadet), Mecanum Overdrive (Drozerix), Spectrum (peak & Drozerix), Technological (Messup, Centurion_of_war), ZenoStar (Centurion_of_war); public domain and CC0, see `cd/music/CREDITS.md` |
| Tools | GCC SH-2, CMake, Mednafen, libopenmpt |
| With the help of | Vbt, Claude (Anthropic) |

## Upstream / Legacy Readme

Upstream (original author site): http://www.asahi-net.or.jp/~cs8k-cyu/

The original README content from the classic PC release is preserved below for historical reference.

Noiz2sa  readme_e.txt
for Windows98/2000/XP
ver. 0.60
(C) Kenta Cho

Abstract shootem up game, 'Noiz2sa'.


- How to install.

Unpack noiz2sa0_51.zip, and execute 'noiz2sa.exe'.


- How to play.

Select the stage by a keyboard or a joystick.

 - Movement  Arrow key / Joystick
 - Fire      [Z]       / Trigger 1, Trigger 4
 - Slowdown  [X]       / Trigger 2, Trigger 3
 - Pause     [P]

Press a fire key to start the game.

Control your ship and avoid the barrage.
A ship is not destroyed even if it contacts an enemy main body.
A ship becomes slow while holding the slowdown key.

A green star is the bonus item.
A score of the item(displayed at the left-up corner) increases 
if you get items continuously.

When all ships are destroyed, the game is over.
The ship extends 200,000 and every 500,000 points.

These command line options are available:
 -nosound       Stop the sound.
 -window        Launch the game in the window, not use the full-screen.
 -reverse       Reverse the fire key and the slowdown key.
 -brightness n  Set the brightness of the sceen(n=0-256).
 -accframe      Use the alternative framerate management algorithm.
                (If you have a problem with framerate, try this option.)

- Add your original barrage patterns.

You can add your own barrage patterns to Noiz2sa.
In the 'noiz2sa' directory, there are 3 directories named
'zako', 'middle' and 'boss'.
In these directories, the barrage pattern files are placed.

The barrage pattern files are written by BulletML.
About BulletML, see the page:

BulletML
http://www.asahi-net.or.jp/~cs8k-cyu/bulletml/index_e.html

A 'zako' directory is for the small enemies.
A 'middle' directory is for the middle class enemies.
A 'boss' directory is for the boss type enemies.

You should adjust the difficulty of the barrage
by using a $rank variable properly.
A $rank variable is used to control the difficulty
of each scene in Noiz2sa.


- Comments

If you have any comments, please mail to cs8k-cyu@asahi-net.or.jp.


- Acknowledgement

libBulletML is used to parse BulletML files.
 libBulletML
 http://user.ecc.u-tokyo.ac.jp/~s31552/wp/libbulletml/
 
Simple DirectMedia Layer is used for the display handling. 
 Simple DirectMedia Layer
 http://www.libsdl.org/

SDL_mixer and Ogg Vorbis CODEC to play BGM/SE. 
 SDL_mixer 1.2
 http://www.libsdl.org/projects/SDL_mixer/
 Vorbis.com
 http://www.vorbis.com/


- History

2003  8/10  ver. 0.51
            Update libBulletML.
2003  2/12  ver. 0.5
            Add the accframe option.
            Add new barrages.
2003  1/ 3  ver. 0.42
            Adjust barrages.
2003  1/ 3  ver. 0.41
            Adjust barrages.
2002 12/31  ver. 0.4
            Add an endless insane mode.
            Add new barrages.
2002 11/23  ver. 0.32
            Adjust an invincible time.
2002 11/ 9  ver. 0.31
            Adjust the limits of movement of the ship.
            Add the brightness option.
2002 11/ 3  ver. 0.3


-- Music

Stages 6-10 of the Saturn port play free tracks (public domain and CC0), and the
title screen plays any track at random; their authors and sources are listed in cd/music/CREDITS.md.


-- License

License
-------

Copyright 2002 Kenta Cho. All rights reserved. 

Redistribution and use in source and binary forms, 
with or without modification, are permitted provided that 
the following conditions are met: 

 1. Redistributions of source code must retain the above copyright notice, 
    this list of conditions and the following disclaimer. 

 2. Redistributions in binary form must reproduce the above copyright notice, 
    this list of conditions and the following disclaimer in the documentation 
    and/or other materials provided with the distribution. 

THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, 
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND 
FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL 
THE REGENTS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, 
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, 
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; 
OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, 
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR 
OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF 
ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
