# Noiz2sa Saturn - Build Guide

This guide covers building the Saturn port of Noiz2sa using the CMake build system.

## Prerequisites

1. **Saturn Cross-Compilation Toolchain**
   - sh-elf-gcc/g++ (recommend version 14.3.0+)
   - newlib 4.4.0+
   - binutils configured for sh-elf target
   - Toolchain configuration file at `/opt/saturn/CMake/sega_saturn.cmake`

2. **Environment Variables**
   The following environment variables should be set (typically configured by the toolchain):
   - `SATURN_ROOT` - Saturn SDK root directory
   - `SATURN_COMMON` - Common Saturn build files
   - `SATURN_CMAKE` - CMake module path
   - `CC`, `CXX`, `AR`, `RANLIB`, `AS`, `OBJCOPY` - Compiler toolchain binaries

3. **SaturnRingLib**
   - Located in `SaturnRingLib/` subdirectory
   - Pre-built libraries must exist:
     - `SaturnRingLib/saturnringlib/libs/LIBCPK.A`
     - `SaturnRingLib/saturnringlib/libs/SEGA_SYS.A`
     - `SaturnRingLib/saturnringlib/libs/LIBCD.A`
     - `SaturnRingLib/saturnringlib/libs/LIBSGL.A`

3. **SDL Libraries**
   - SDL_Saturn (submodule in `SDL/`)
   - SDL_mixer_Saturn (submodule in `SDL_mixer/`)

4. **BulletML Library**
   - Source in `src/bulletml/`
   - Built automatically by CMake

## Quick Start

### Basic Build

The build system automatically uses the Saturn toolchain file at `/opt/saturn/CMake/sega_saturn.cmake`.

```bash
# Configure for Saturn target (toolchain auto-loaded)
cmake -B build

# Or explicitly specify the toolchain (optional)
cmake -B build -DCMAKE_TOOLCHAIN_FILE=/opt/saturn/CMake/sega_saturn.cmake

# Build the project
cmake --build build

# Output: build/noiz2sa.elf
```

**Note**: The toolchain file is automatically included if not already specified. It configures:
- Cross-compiler settings (sh-elf-gcc/g++)
- Saturn-specific paths and environment
- Build type flags (Debug/Release/etc.)
- CMAKE_OBJCOPY for binary conversion

### Common Build Configurations

#### Debug Build
```bash
cmake -B build -DDEBUG=1 -DSRL_LOG_LEVEL=4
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

#### TLSF Memory Allocator
```bash
cmake -B build -DSRL_MALLOC_METHOD=TLSF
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
| `NOIZ2SA_ENABLE_SMOKE` | ON/OFF | OFF | Afterimage trails behind enemies and bonuses, faded by the slave CPU (light version, no smoke drift). Costs ~6 fps in heavy scenes on hardware (stage 12: 34.1 → 28.0) |

### Memory Settings

| Option | Default | Description |
|--------|---------|-------------|
| `SRL_MAX_TEXTURES` | 75 | Maximum texture count |
| `SGL_MAX_VERTICES` | 1800 | Maximum vertices per frame (keep ≥ 1800) |
| `SGL_MAX_POLYGONS` | 1200 | Maximum polygons per frame (keep ≥ 1200: smaller values break SGL) |
| `SGL_MAX_EVENTS` | 1 | Maximum SGL events (unused by the game and SRL) |
| `SGL_MAX_WORKS` | 1 | Maximum SGL work units (unused by the game and SRL) |
| `SRL_MALLOC_METHOD` | (empty) | Set to "TLSF" for TLSF allocator |

### CD Subsystem

| Option | Default | Description |
|--------|---------|-------------|
| `SRL_MAX_CD_BACKGROUND_JOBS` | 1 | Concurrent CD operations |
| `SRL_MAX_CD_FILES` | 255 | Maximum open CD files |
| `SRL_MAX_CD_RETRIES` | 5 | CD read retry attempts |

### Debug Settings

| Option | Values | Default | Description |
|--------|--------|---------|-------------|
| `DEBUG` | ON/OFF | OFF | Enable debug mode |
| `SRL_LOG_LEVEL` | 0-4 or empty | (empty) | Logging verbosity |
| `SRL_LOG_OUTPUT` | (varies) | (empty) | Log output method |
| `SRL_DEBUG_MAX_LOG_LENGTH` | number | 80 | Max log message length |

### Sound Settings

| Option | Default | Description |
|--------|---------|-------------|
| `SRL_ENABLE_FREQ_ANALYSIS` | OFF | Enable frequency analysis |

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
| `HW_DEBUG_ENDLESS_STAGE` | 10-13 | 10 | Endless stage to boot directly (10=Zako, 11=Middle, 12=Boss, 13=Bonus) |

**When HW_DEBUG=ON:**
- BulletML patterns are embedded at compile time (no CD load)
- Sound system is disabled (PCM SFX + CDDA disabled)
- Logs output to DEV_CART (Saturn debug cartridge)
- Game boots directly to specified endless stage
- No CD image required for testing

**Quick Start:**
```bash
# Hardware debug build
cmake -B build_hw_debug -DHW_DEBUG=ON

# Boot to Boss stage instead of default (Zako)
cmake -B build_hw_debug -DHW_DEBUG=ON -DHW_DEBUG_ENDLESS_STAGE=12

# Build
cmake --build build_hw_debug

# Upload to Saturn via USBGamers cartridge
./tools/run_on_saturn.bat
```

**Complete HW_DEBUG documentation**: See [HW_DEBUG_GUIDE.md](HW_DEBUG_GUIDE.md)

**Use Cases:**
- Rapid iteration testing on real hardware without CD image overhead
- Debugging collision or rendering issues in hardware context
- Automated test campaigns with optional ESP-SaturnPSU_Control hardware power control
- Verifying hardware compatibility before CD release

## Build Process Details

### 1. Configuration Phase

CMake configures the project with your chosen options:

```bash
cmake -B build [OPTIONS]
```

This phase:
- Validates SaturnRingLib installation
- Checks for required libraries
- Sets up compiler/linker flags
- Generates build files
- Displays configuration summary

### 2. Compilation Phase

CMake builds the project:

```bash
cmake --build build
```

This phase:
- Compiles all source files
- Links against BulletML, SDL, SDL_mixer, SaturnRingLib
- Generates `noiz2sa.elf`

**Automatic Post-Build Steps:**
After successful compilation, the following happens automatically:
- Creates `build/cd/data/` and `build/cd/music/` directories
- Creates required metadata files (`ABS.TXT`, `BIB.TXT`, `CPY.TXT`)
- Converts `noiz2sa.elf` → `build/cd/data/0.bin` (binary format)
- Copies frequency analysis DSP (if `SRL_ENABLE_FREQ_ANALYSIS=ON`)

**Build Outputs:**
- `build/noiz2sa.elf` - Main executable (ELF format)
- `build/cd/data/0.bin` - Binary format for Saturn CD
- `build/cd/data/` - Asset directory with all required files
- `build/cd/music/` - Music asset directory
- `build/noiz2sa.map` - Linker map file

### 3. ISO Image Creation (Automatic)

Saturn ISO image creation is now **automatic** during the default build if `xorrisofs` is available:

```bash
# Install xorrisofs (one-time setup)
apt-get install xorriso      # Linux
brew install xorriso         # macOS

# Build normally - ISO generation happens automatically
cmake -B build
cmake --build build
```

**Output files created automatically:**
- `BuildDrop/noiz2sa.iso` - Saturn CD-ROM image
- `BuildDrop/noiz2sa.cue` - CUE sheet for burning/emulation
- `BuildDrop/noiz2sa.bin` - CD data (if iso2raw available)

**For complete details on CD generation**, see [CD_GENERATION_GUIDE.md](CD_GENERATION_GUIDE.md)
- `IP.BIN` file in `SaturnRingLib/modules/sgl/`

**Testing the ISO:**
- Load in Mednafen: `mednafen build/noiz2sa.cue`
- Load in SSF: Open `build/noiz2sa.iso`
- Load in Yabause/Kronos: Open `build/noiz2sa.cue`
- Burn to CD-R: Use the `.cue` file with burning software

## Source Organization

### Game Sources (`src/`)

All game logic and rendering code:
- `noiz2sa.cpp` - Main game loop
- `ship.cpp` - Player ship
- `shot.cpp` - Projectile system
- `foe.cc` - Enemy entities
- `barragemanager.cc` - Bullet pattern manager
- `screen.cpp` - Display rendering
- `background.cpp` - Background effects
- `soundmanager.cpp` - Audio system
- And more...

### BulletML (`src/bulletml/`)

Bullet pattern library and binary format support:
- Original XML parser
- Binary format parser (`bulletml_binary/`)
- Python converter (`bulletml_binary/bulletml_converter.py`)

### SaturnRingLib Integration

Automatically included sources:
- `SaturnRingLib/modules/sgl/SRC/workarea.c` - SGL workspace
- `SaturnRingLib/modules/sgl/SRC/preloader.cxx` - C++ initialization
- `SaturnRingLib/modules/tlsf/tlsf.c` - Optional TLSF allocator

## Troubleshooting

### CMake Can't Find SaturnRingLib

**Error**: `SaturnRingLib not found at: ...`

**Solution**: Ensure SaturnRingLib is properly initialized:
```bash
git submodule update --init --recursive
```

### Missing Libraries

**Error**: `Could not find LIBSGL.A`

**Solution**: Build SaturnRingLib libraries first:
```bash
cd SaturnRingLib/saturnringlib
make
```

### Linker Errors (undefined references)

**Error**: `undefined reference to '_exit'`, `_sbrk`, etc.

**Solution**: These are Saturn-specific syscalls. Ensure your toolchain includes:
- Proper `crt0.s` startup file
- `Saturn.lnk` linker script
- Newlib syscall stubs

### Configuration Summary Not Showing

**Issue**: Build works but no "SaturnRingLib Configuration" output

**Solution**: This is normal - the summary only appears during CMake configuration:
```bash
cmake -B build  # Summary appears here
```

## Advanced Usage

### Changing Options Without Reconfiguring

```bash
# Use ccmake for interactive configuration
ccmake build

# Or cmake-gui
cmake-gui build
```

### Parallel Builds

```bash
# Use all CPU cores
cmake --build build -j$(nproc)
```

### Verbose Build Output

```bash
cmake --build build --verbose
```

### Clean Build

```bash
rm -rf build
cmake -B build
cmake --build build
```

### Build with Specific Generator

```bash
# Use Ninja instead of Make
cmake -B build -G Ninja
cmake --build build
```

## Related Documentation

- [BUILD_SYSTEM_SUMMARY.md](BUILD_SYSTEM_SUMMARY.md) - CMake and build system summary
- [src/bulletml_binary/BINARY_PARSER_README.md](src/bulletml_binary/BINARY_PARSER_README.md) - Binary BulletML format
- SaturnRingLib docs: [../SaturnRingLib/readme.md](../SaturnRingLib/readme.md)
- [README.md](README.md) - Project overview

## Support

For build issues specific to:
- **SaturnRingLib**: See `../SaturnRingLib/Documentation/`
- **BulletML**: See `src/bulletml/`
- **Saturn toolchain**: Consult your toolchain documentation
