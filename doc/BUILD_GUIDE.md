# Noiz2sa Saturn - Build Guide

This guide covers building the Saturn port of Noiz2sa with CMake.

## Prerequisites

- **Saturn toolchain:** sh-elf-gcc/g++ and binutils. CMake loads the toolchain file `sega_saturn.cmake`: from `CMAKE_MODULE_PATH` if set, else `/opt/saturn/CMake/sega_saturn.cmake`. The [saturn-docker](https://github.com/willll/saturn-docker) image has everything.
- **SaturnRingLib (SRL):** found from `-DSRL_ROOT=<path>`, else the `SRL_INSTALL_ROOT` environment variable, else `./SaturnRingLib`. The choice is cached in the build folder. If the environment points at an older SRL copy, pass `-DSRL_ROOT` on the first configure.
- **CD tools:** `IPMaker` (boot sector), `xorrisofs` (package `xorriso`, for the ISO), `iso2raw` (from SRL's `tools/bin`, for BIN/CUE) and `sox` (converts sound effects and music).

SDL (`src/SDL/`) and the BulletML pattern code (`src/bulletml_binary/`) are in this repository and built with the game.

### Required SaturnRingLib

- **Branch:** [SaturnRingLib](https://github.com/ReyeMe/SaturnRingLib) `features/UTs` (built and tested at `b7ca056`, December 2026).
- **SaturnMathPP with the shift fix:** SRL pins its `modules/SaturnMathPP` submodule at `32e61f4`, whose `SaturnMath::Hardware::ArithmeticShiftRight` rounds negative values toward zero for shifts above 2. The game needs it to round down, as the SH-2's `shar` does; without that, some title and menu letters are drawn broken. The fix is upstream ([SaturnMathPP](https://github.com/robertoduarte/SaturnMathPP) PR #15, commit `0da06f0` on `main`). The tested setup is that fix on top of the `fix/standalone-header-includes` branch:

  ```bash
  cd SaturnRingLib/modules/SaturnMathPP
  git fetch origin
  git checkout -b noiz2sa 89b910d   # origin/fix/standalone-header-includes
  git cherry-pick 0da06f0           # the ArithmeticShiftRight fix from origin/main
  ```

  Newer SaturnMathPP `main` also has the fix but hasn't been tested with the game. The build does not detect a missing fix: check the letters on the title screen.
- **CPU profiler:** the `profiler` preset needs SRL's `feature/profiling` branch instead, which has `srl_profiler.hpp` and the `srl_prof*.py` scripts (see the README).

## Everyday Commands

`build_and_deploy.sh` wraps the CMake steps below:

```bash
./build_and_deploy.sh --build-only   # release build: BuildDrop/noiz2sa.cue + .bin, nothing launched
./build_and_deploy.sh                # release build, then run it in Mednafen
./build_and_deploy.sh --test         # build and run the CTest suite (10 tests, ~8 min)
./build_and_deploy.sh --saturn       # HW_DEBUG build, uploaded to a real Saturn (see HW_DEBUG_GUIDE.md)
./build_and_deploy.sh --clean ...    # wipe the build folders first
```

The HW_DEBUG builds (`--saturn`, `--hw-debug-only`) also write `cd/data/0.bin`, the program the CD boots, and the test campaigns change `Tests/cd_bulletml/data/0.bin`. Run `--build-only` again before using the release CD image, and `git checkout Tests/cd_bulletml/data/0.bin` after tests.

## Building with CMake

```bash
cmake -B build -DSRL_ROOT=/path/to/SaturnRingLib   # SRL_ROOT only if the default is wrong
cmake --build build
```

One build produces everything:

| File | What it is |
|------|------------|
| `BuildDrop/noiz2sa.elf` | The game, with symbols (and `noiz2sa.map`) |
| `cd/data/0.bin` | The game as a raw binary, the CD's boot program |
| `cd/data/IP.BIN` | CD boot sector, made by IPMaker |
| `BuildDrop/noiz2sa.iso` | Data track (needs `xorrisofs`) |
| `BuildDrop/noiz2sa.bin` + `noiz2sa.cue` | Full CD image with the music tracks (needs `iso2raw` and `sox`) |

Run the `.cue` file, not the `.iso`: the ISO has no music. For example `mednafen BuildDrop/noiz2sa.cue`, or burn the `.cue` to a CD-R.

### CD Image Steps

The default build runs these targets in order; each can also be run on its own:

| Target | Does |
|--------|------|
| `create_iso` | Packs `cd/data/` into `BuildDrop/noiz2sa.iso` with IP.BIN |
| `create_bin_cue` | Turns the ISO into `noiz2sa.bin` + `noiz2sa.cue` (`tools/create_cue_header.sh`) |
| `add_audio_to_bin_cue` | Appends the music as CD audio tracks (`tools/add_audio_tracks.sh`) |

```bash
cmake --build build --target create_iso
```

### Music

The music tracks are in `cd/music/`. `cd/music/tracklist` sets their order: track 1 is data, then one line per audio track. Its order must match `musicTrackMap` in `src/soundmanager.cpp`. `tools/add_audio_tracks.sh` converts each file with sox to 44.1 kHz 16-bit stereo and keeps the result next to it as `<name>.raw`. Authors and licences are in `cd/music/CREDITS.md`.

### Common Build Configurations

#### Debug Build
```bash
cmake -B build -DDEBUG=ON -DSRL_LOG_LEVEL=INFO -DSRL_LOG_OUTPUT=EMULATOR   # logs in the Mednafen console
cmake --build build
```

#### PAL Mode (50Hz)
```bash
cmake -B build -DSRL_MODE=PAL
cmake --build build
```

#### Extra compiler flags
```bash
cmake -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DSRL_CUSTOM_CCFLAGS="-O3 -ffast-math -funroll-loops"
cmake --build build
```

#### Custom Texture/Polygon Limits
Do not go below 1200 polygons / 1800 vertices: SGL breaks with smaller values
(256 crashed after picking a stage, 512 dropped the title logo).
```bash
cmake -B build \
    -DSRL_MAX_TEXTURES=4096 \
    -DSGL_MAX_VERTICES=4000 \
    -DSGL_MAX_POLYGONS=2000
cmake --build build
```

## Configuration Options

### Display Settings

| Option | Values | Default | Description |
|--------|--------|---------|-------------|
| `SRL_MODE` | NTSC/PAL | NTSC | Video standard |
| `SRL_FRAMERATE` | N / -N / 0 | -1 | VBlanks per frame: N = exactly N (1 = 60 fps, 2 = 30 fps), -N = at least N (a slow frame is not held to the next multiple), 0 = every vblank. -1 caps the game at 60 fps, -2 at 30. Each frame runs one game tick per vblank of the cap and is held for the tick time due (60 ticks per second, fewer with many bullets, as on PC/GP32), so a slow frame slows the game instead of making bullets jump |
| `SRL_HIGH_RES` | ON/OFF | OFF | Enable high resolution mode |
| `NOIZ2SA_SCREEN_DIVISOR` | 1/2/4 | 2 | Divides the original 640x480 layout: 2 gives the shipped 320x240 screen with a 160x240 playfield |
| `NOIZ2SA_TATE` | 0/1/2 | 0 | Orientation when no options are saved: 0 normal, 1 TV turned clockwise, 2 anticlockwise |
| `NOIZ2SA_ENABLE_SMOKE` | ON/OFF | OFF | Afterimage trails behind enemies and bonuses, faded by the slave CPU (light version, no smoke drift). Costs ~6 fps in heavy scenes on hardware (stage 12: 34.1 → 28.0). ON also turns off the SH-1 smoke, which is otherwise on wherever the CD block runs the disc's SH-1 firmware (a Fenrir: see the README) |

### Memory Settings

| Option | Default | Description |
|--------|---------|-------------|
| `SRL_MAX_TEXTURES` | 75 | Maximum texture count |
| `SGL_MAX_VERTICES` | 1800 | Maximum vertices per frame (keep ≥ 1800) |
| `SGL_MAX_POLYGONS` | 1200 | Maximum polygons per frame (keep ≥ 1200: smaller values break SGL) |
| `SGL_MAX_EVENTS` | 1 | Maximum SGL events (unused by the game and SRL) |
| `SGL_MAX_WORKS` | 1 | Maximum SGL work units (unused by the game and SRL) |
| `SRL_MALLOC_METHOD` | TLSF | Heap allocator. Any other value selects SRL's simple first-fit allocator, which made pattern loading about 4x slower (47 s against 11 s in Mednafen) |

### CD Subsystem

| Option | Default | Description |
|--------|---------|-------------|
| `SRL_MAX_CD_BACKGROUND_JOBS` | 1 | Concurrent CD operations |
| `SRL_MAX_CD_FILES` | 100 | Maximum open CD files. Fixed: `CMakeLists.txt` forces it, so `-D` has no effect |
| `SRL_MAX_CD_RETRIES` | 5 | CD read retry attempts |

### Debug Settings

| Option | Values | Default | Description |
|--------|--------|---------|-------------|
| `DEBUG` | ON/OFF | OFF | Enable debug mode |
| `SRL_LOG_LEVEL` | TRACE, TESTING, INFO, WARNING, FATAL, NONE | WARNING | Lowest level that is printed (a name, not a number) |
| `SRL_LOG_OUTPUT` | NONE, EMULATOR, DEV_CART | NONE | Where logs go: nowhere, the Mednafen console, or the USB cartridge |
| `SRL_DEBUG_MAX_LOG_LENGTH` | number | 120 | Max log message length |

### Custom Flags

| Option | Type | Description |
|--------|------|-------------|
| `SRL_CUSTOM_CCFLAGS` | string | Additional compiler flags |
| `SRL_CUSTOM_LDFLAGS` | string | Additional linker flags |

### Hardware Debug Mode (HW_DEBUG)

The `HW_DEBUG` option enables a special build configuration for testing on real Saturn hardware using development cartridges (USBGamers) and optional remote power control via ESP-SaturnPSU_Control.

| Option | Type | Default | Description |
|--------|------|---------|-------------|
| `HW_DEBUG` | ON/OFF | OFF | Enable hardware debug mode (no CD assets) |
| `HW_DEBUG_ENDLESS_STAGE` | 10-13 | 10 | Endless mode to boot directly (10=ENDLESS, 11=HARD, 12=EXTREME, 13=INSANE) |

**When HW_DEBUG=ON:**
- BulletML patterns are embedded at compile time (no CD load)
- Sound system is disabled (PCM SFX + CDDA disabled)
- Logs output to DEV_CART (Saturn debug cartridge)
- Game boots directly to specified endless stage
- The ship is invincible and fires on its own; FPS and memory overlays are shown
- Slower than a release build (INFO logging, overlays): measure speed with `HW_DEBUG=OFF`
- No CD image required for testing

**Quick Start:**
```bash
# Hardware debug build
cmake -B build_hw_debug -DHW_DEBUG=ON

# Boot to EXTREME instead of the default (ENDLESS)
cmake -B build_hw_debug -DHW_DEBUG=ON -DHW_DEBUG_ENDLESS_STAGE=12

# Build
cmake --build build_hw_debug

# Upload to Saturn via USBGamers cartridge
./tools/run_on_saturn.bat
```

**Complete HW_DEBUG documentation**: See [HW_DEBUG_GUIDE.md](HW_DEBUG_GUIDE.md)

## Troubleshooting

- **`SaturnRingLib not found`:** pass `-DSRL_ROOT=<path>`, or fix `SRL_INSTALL_ROOT`.
- **A changed default in `CMakeLists.txt` has no effect:** cached values win over new defaults. Reconfigure with `cmake --fresh -B build` (`build_and_deploy.sh` does this for release builds).
- **No `.bin`/`.cue`, only the `.iso`:** `iso2raw` is missing; the configure step prints where it looked.
- **The CD image has no music:** `sox` is missing.
- **Configuration summary:** printed by the configure step (`cmake -B build`), not by the build.

## Related Documentation

- [HW_DEBUG_GUIDE.md](HW_DEBUG_GUIDE.md) - Building for and running on a real Saturn
- [../src/bulletml_binary/BINARY_PARSER_README.md](../src/bulletml_binary/BINARY_PARSER_README.md) - Binary BulletML parser
- [BINARY_FORMAT.md](BINARY_FORMAT.md) - Binary BulletML format
- [../README.md](../README.md) - Project overview
- SaturnRingLib: its own `readme.md` and `Documentation/` folder
