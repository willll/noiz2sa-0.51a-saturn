# noiz2sa-saturn — Agent Instructions

Sega Saturn port of Kenta Cho's bullet-hell shooter, cross-compiled for SH-2 using CMake + SaturnRingLib.

## Build

```bash
./build_and_deploy.sh --build-only   # Release CD image: BuildDrop/noiz2sa.cue + .bin
./build_and_deploy.sh --test         # Build + full CTest suite (~8 min)
./build_and_deploy.sh --saturn       # HW_DEBUG build uploaded to a real Saturn
```

Or by hand: `cmake -B build [-DSRL_ROOT=<SaturnRingLib>]` then `cmake --build build`.

Full options documented in [BUILD_GUIDE.md](BUILD_GUIDE.md). Key CMake flags:

| Flag | Default | Notes |
|------|---------|-------|
| `SRL_MODE` | `NTSC` | `PAL` for PAL consoles |
| `NOIZ2SA_SCREEN_DIVISOR` | `2` | Divides the original 640x480 layout: `2` is the shipped 320x240 screen; `1`/`4` are untested |
| `NOIZ2SA_ENABLE_SMOKE` | OFF | Afterimage trails on the slave CPU (~6 fps cost in heavy scenes on hardware); ON turns off the SH-1 smoke (`src/sh1_smoke.h`) |
| `DEBUG` | OFF | Debug logging |
| `HW_DEBUG` | OFF | Hardware debug mode (no CD, embedded patterns) |

### Hardware Debug Mode (HW_DEBUG)

For real Saturn hardware testing with development cartridges:

```bash
cmake -B build_hw_debug -DHW_DEBUG=ON      # Embedded patterns, no audio
cmake --build build_hw_debug               # Compile for cartridge
./tools/run_on_saturn.bat                  # Upload via USBGamers (polyglot bash/batch script)

# With optional ESP-SaturnPSU_Control for automated power control
curl -X POST http://saturnpsu.local/api/v1/on   # Power ON via REST API
./tools/run_on_saturn.bat                      # Upload build
```

See [HW_DEBUG_GUIDE.md](HW_DEBUG_GUIDE.md) for complete instructions and ESP-SaturnPSU_Control REST API reference.

## Testing

```bash
ctest                          # All tests (from build/)
ctest -V                       # Verbose
```

- Nine of the ten tests build small Saturn test CDs and run them under Mednafen (SH-2 emulated). Requires `mednafen` on PATH.
- `bulletml_all_xml_recursive_test` runs in Python on the host.

See [../Tests/BULLETML_PARITY_TEST_README.md](../Tests/BULLETML_PARITY_TEST_README.md) for test details.

## Architecture

```
noiz2sa.cpp      Main loop, initialization
screen.cpp       SDL rendering, screen management
canvas.cpp       SRL::Bitmap::IBitmap abstraction
barragemanager   Enemy wave orchestration
foe / foecommand Enemy entities + BulletML execution
  bulletml_binary/   Binary .blb parser
ship / shot      Player entity + bullets
soundmanager     CDDA BGM + PCM SFX (ponesound/)
```

Detailed drawing pipeline: [DRAWING_SYSTEM.md](DRAWING_SYSTEM.md).

## Conventions

- **C++23** required (`-std=c++23`; `.cc` files are legacy, being migrated to `.cpp`)
- **Naming**: Classes `PascalCase`, structs `snake_case`, functions `camelCase`, globals `g_` prefix or bare, macros `SCREAMING_SNAKE_CASE`
- **Math**: Use `Fxp` (BulletML fixed-point) for bullet/position calculations — no floating-point on Saturn
- **SRL namespaces**: Import via `using namespace SRL::Input/Logger/Types` at file scope
- **Global state**: Extensive use of `extern` globals declared in `noiz2sa.h` — check there before adding new state
- **Memory**: Manual `new`/`delete` on the TLSF heap (`SRL_MALLOC_METHOD=TLSF`, the default); gameplay allocates nothing after loading

## BulletML Binary Format (.blb)

Enemy patterns live in `noiz2sa_share/{boss,middle,zako}/` as BulletML XML, and in `noiz2sa_share/{boss,middle,zako}_blb/` as `.blb` files (binary BulletML) for the game.

Convert XML ↔ binary:
```bash
python3 tools/bulletml_converter.py input.xml output.blb
python3 tools/bulletml_converter.py noiz2sa_share/boss/ out/   # batch
```

Format spec: [BINARY_FORMAT.md](BINARY_FORMAT.md).

## Emulator Testing

```bash
bash tools/run_mednafen.sh    # Launch Mednafen with BuildDrop/noiz2sa.cue
bash tools/run_kronos.sh      # Launch Kronos emulator
```

Build outputs a `.cue` file automatically if `xorrisofs` and `iso2raw` are available.

## Performance Analysis

HW_DEBUG runs (and other builds logging at INFO level) print, once a second, `[HEARTBEAT]` lines with `fps=` and `[PERF]` lines with the average
microseconds per frame over that second (`avg(total= move= rend= sync= ...)`); compare `status=1` (in game)
lines only. Fields: [HW_DEBUG_GUIDE.md](HW_DEBUG_GUIDE.md), "Speed: the Heartbeat Lines".
Measure speed with `HW_DEBUG=OFF`: debug builds are slower.

## Key References

- [../README.md](../README.md) — project overview, upstream history
- [DRAWING_SYSTEM.md](DRAWING_SYSTEM.md) — rendering pipeline detail
- [BINARY_FORMAT.md](BINARY_FORMAT.md) — .blb format spec
- [BUILD_GUIDE.md](BUILD_GUIDE.md) — all CMake options, prerequisites and the CD image
- [../tools/README.md](../tools/README.md) — converter, performance scripts, emulator wrappers
