# Hardware Debug Mode (HW_DEBUG) Guide

## Overview

**HW_DEBUG** is a specialized build configuration for testing noiz2sa directly on real Sega Saturn hardware using the USBGamers cartridge and the ESP-SaturnPSU_Control device.

### Key Features

- **No CD-backed assets**: All BulletML patterns are embedded at compile time
- **No audio dependencies**: PCM SFX and CDDA BGM are disabled
- **Direct hardware output**: Logs output to DEV_CART (Saturn debug cartridge)
- **Instant boot**: Skips CD loading and jumps directly to an endless stage
- **Test aids**: The ship is invincible and fires on its own; FPS, memory-pool and free-RAM overlays are shown

**Not for measuring speed.** INFO logging, the overlays and auto-fire cost frame time: on
hardware the debug build has shown about 25 fps where the release build runs 39-54 fps in
the same kind of scene. Measure performance with a build that has `HW_DEBUG=OFF`.

### When to Use HW_DEBUG

Use HW_DEBUG mode when:
- Testing on real Saturn hardware with a development cartridge (USBGamers)
- Prototyping new features without CD image dependencies
- Debugging collision, rendering, or game logic issues in hardware context
- Running rapid iteration cycles without CD image build overhead

## Building HW_DEBUG

### Configuration

```bash
cmake -B build_hw_debug -DHW_DEBUG=ON

# Optional: Set which endless mode to boot (10-13)
# Default: 10 (ENDLESS)
cmake -B build_hw_debug -DHW_DEBUG=ON -DHW_DEBUG_ENDLESS_STAGE=11
```

### Compile

```bash
cmake --build build_hw_debug
```

**Output**: `BuildDrop/noiz2sa.elf` + `cd/data/0.bin` (the binary uploaded to the cartridge; it replaces the release build's, so rebuild the release before making a CD image)

### Configuration Details

When `HW_DEBUG=ON`, CMake automatically:
1. Disables sound subsystem (`NOIZ2SA_ENABLE_SOUND=OFF`)
2. Disables PCM SFX loading (`NOIZ2SA_ENABLE_PCM_SFX=OFF`)
3. Embeds all BulletML patterns (zako, middle, boss) at compile time
4. Sets log output to `DEV_CART` (hardware debug cartridge), at INFO level: the test
   scripts look for INFO markers such as `IN_GAME (stage N) ready`
5. Turns on invincibility (`NOIZ2SA_ENABLE_INVINCIBLE`) and auto-fire (`NOIZ2SA_ENABLE_AUTO_SHOT`)
6. Shows the FPS, memory-pool and free HWRAM/LWRAM overlays
7. Caps non-bullet enemies at 18 (`NOIZ2SA_MAX_NONBULLET_FOES`)

### Available Endless Stages

The `HW_DEBUG_ENDLESS_STAGE` option sets which stage to boot directly:

| Value | Stage |
|-------|-------|
| 10 | ENDLESS |
| 11 | HARD |
| 12 | EXTREME |
| 13 | INSANE |

Example: Boot directly to EXTREME
```bash
cmake -B build_hw_debug -DHW_DEBUG=ON -DHW_DEBUG_ENDLESS_STAGE=12
cmake --build build_hw_debug
```

## Running on Real Hardware

### Prerequisites

1. **Saturn Hardware**: Sega Saturn console (NTSC or PAL)
2. **Development Cartridge**: USBGamers cartridge with USB connection
3. **ESP-SaturnPSU_Control Device**: Optional, for automated hardware control (reset/power)
4. **Host Tools**: 
   - SRL_INSTALL_ROOT properly configured
   - `ftx` on the PATH (USBGamers uploader and console; the cartridge is an FTDI FT245R, USB id `0403:6001`)
   - ESP device on local network (for REST API control)

### Launch on Hardware

The usual way builds, uploads and follows the log in one step:

```bash
./build_and_deploy.sh --saturn                              # HW_DEBUG build + upload with ftx
SATURN_PSU_IP=<psu-ip> ./build_and_deploy.sh --saturn       # also power-cycles through the PSU
ENDLESS_STAGE=12 ./build_and_deploy.sh --saturn             # boot EXTREME
```

Or upload an existing build with SRL's launcher:

```bash
./tools/run_on_saturn.bat
```

This runs SRL's `tools/scripts/run.sh USBGamers`, which:
1. Uploads `cd/data/0.bin` to `0x06004000` with `ftx -x` and boots it
2. Attaches the debug console with `ftx -c` (Ctrl-C to detach)

### USBGamers Recovery Preflight (Required Before Campaign Runs)

Before running any `--emulator USBGamers` campaign, execute this sequence:

```bash
# 1) Power-cycle Saturn (manual toggle or PSU API)

# 2) Reset FT245R endpoint on host
usbreset "FT245R USB FIFO"

# 3) Short settle delay
sleep 2

# 4) Verify cartridge link is present
ftx -c
```

If `ftx -c` returns `device not found`, the hardware link is not ready; repeat the sequence before retrying uploads.

All SH2 campaign wrappers in `Tests/` (`test_campaign.sh`, `test_background_campaign.sh`, `test_bulletml_campaign.sh`, `test_factory_campaign.sh`) enforce this preflight automatically when `--emulator USBGamers` is selected.

To include PSU automation in campaign runs, pass `--psu-ip`:

```bash
bash Tests/test_campaign.sh --emulator USBGamers --psu-ip saturnpsu.local --strict
```

Campaign preflight behavior with `--psu-ip`:
1. `POST /api/v1/off`
2. wait 2 seconds
3. `POST /api/v1/on`
4. wait 10 seconds
5. `usbreset "FT245R USB FIFO"`
6. wait `${USB_SETTLE_SECONDS:-2}` seconds
7. `ftx -c` probe; abort if probe fails

**Expected Output**:
```
Using USBGamers cartridge
[upload progress]
[device logs appear here]
```

### Monitor Hardware Output

Hardware debug output goes to the DEV_CART debug cartridge. `./build_and_deploy.sh --saturn`
and `./tools/run_on_saturn.bat` attach the console after the upload. To attach it on its own:

```bash
ftx -c
```

## Hardware Full-Test Script

For automated end-to-end testing on real hardware with power control, use the provided test script:

```bash
./tools/test_hardware_full.sh <PSU_IP_ADDRESS>
```

For the PSU controller currently used in this workspace, the IP is:

```text
http://saturnpsu.local/
```

See [REAL_HARDWARE_TESTING.md](REAL_HARDWARE_TESTING.md) for the REST API details and the full power-cycle workflow.

### What the Test Script Does

The `test_hardware_full.sh` script orchestrates a complete hardware test cycle:

1. **Power OFF Phase** - Safely power down the Saturn via REST API (allows capacitor discharge)
2. **Power ON Phase** - Restore power to the console
3. **Binary Upload Phase** - Upload the HW_DEBUG build via USB-GamersCartridge
4. **Initialization Monitoring** - Captures DEV_CART console output during startup
5. **Allocation Stress Window** - Runs 90 seconds of gameplay (`GAMEPLAY_MONITOR_SECONDS`), monitoring for allocation violations
6. **Test Results** - Reports pass/fail verdict for Init, Alloc, and Runtime violations

### Usage

```bash
# Build HW_DEBUG first
cmake -B build_hw_debug -DHW_DEBUG=ON
cmake --build build_hw_debug

# Run full hardware test (requires ESP-SaturnPSU_Control at saturnpsu.local)
./tools/test_hardware_full.sh saturnpsu.local

# Run manual-power mode (no PSU REST API)
./tools/test_hardware_full.sh

# Run a 10-minute hardware window with extended monitoring
TIMEOUT=600 GAMEPLAY_MONITOR_SECONDS=600 ./tools/test_hardware_full.sh saturnpsu.local

# Optional outer timeout wrapper for CI-style control
timeout 600 ./tools/test_hardware_full.sh saturnpsu.local
```

Important:
- The script does not accept `-e`. The only positional argument is `REST_API_IP`.

The script will:
- Power cycle the Saturn automatically
- Upload `cd/data/0.bin` via USB
- Monitor console output and check for startup errors
- Run a 90-second gameplay window (`GAMEPLAY_MONITOR_SECONDS`) to verify stable allocation behavior
- Display final test verdict (PASS or FAIL)

### PSU Endpoint Configuration

The script expects the ESP-SaturnPSU_Control device to be reachable at the provided IP:

```bash
curl -sS http://saturnpsu.local/api/v1/status  # Should return {"relay_status":"...", "latch":...}
```

If the device is unreachable, ensure:
- Device is powered on and on the same network
- Network cable is connected
- Firewall allows HTTP on port 80
- Check device IP via router or device web UI (typically at `http://<ip>/`)

### Example Output

Successful test run:

```
========== PHASE 1: POWER OFF ==========
Relay status after OFF command: OFF
Waiting 12s for capacitors to discharge...

========== PHASE 2: POWER ON ==========
Relay status after ON command: ON

========== PHASE 3: UPLOAD BINARY ==========
Waiting 30s for hardware to stabilize after power-on...
USB device reset successfully
[attempt 1] Upload complete.

========== PHASE 4: MONITOR INITIALIZATION ==========
[InitComms] FTDI device initialized successfully.
[DoConsole] Entering debug console mode...
INFO : [TRACE] initSDL: surfaces bound
INFO : [TRACE] initSDL: palette done
INFO : [TRACE] initSDL: panel/smoke done
INFO : [TRACE] initSDL: complete
INFO : [HW_DEBUG] Skipping CD-backed sprite loading
INFO : [MAIN] Sound disabled for startup
INFO : [TRACE] main: initFirst begin
INFO : [INIT] First initialization starting
INFO : [BARRAGE] Type 0: Loaded 18 patterns
INFO : [BARRAGE] Type 1: Loaded 23 patterns
INFO : [BARRAGE] Type 2: Loaded 32 patterns
INFO : [INIT] First initialization complete
INFO : [HW_DEBUG] Skipping title/menu and booting directly into endless stage 10
INFO : [STATE] Entering IN_GAME (stage 10)
INFO : [BACKGROUND] NBG0 VRAM addr=0x25e20000 size=262144
INFO : [BACKGROUND] Allocating CPU background buffers (minimal mode)
INFO : [BACKGROUND] bg buffers allocated OK
INFO : [BACKGROUND] NBG0 enabled priority=2 transparent=off base=0xffff
INFO : [STATE] IN_GAME (stage 10) ready - Starting gameplay
[MONITOR] ✓ Game initialization complete — starting alloc-stress window (90s)
INFO : [GAMEPAD] Gamepad initialized successfully
INFO : [MAIN] Main game loop starting
[MONITOR] Alloc-stress window complete

========================================
TEST RESULTS
========================================
Init:     PASS (game reached IN_GAME)
Alloc:    PASS — 0 runtime allocation violations in 90s gameplay window

✓ HARDWARE STRESS TEST PASSED
========================================
```

## DEV_CART Console Output Interpretation

When running on real hardware, DEV_CART console output provides detailed startup traces. Key markers to watch:

### Initialization Sequence

| Log Message | What It Means | Status |
|---|---|---|
| `[TRACE] initSDL: SDL_Init(video) done` | SDL video subsystem initialized | ✅ Normal |
| `[TRACE] initSDL: surfaces bound` | Frame buffer surfaces created | ✅ Normal |
| `[TRACE] initSDL: palette done` | Color palette initialized | ✅ Normal |
| `[TRACE] initSDL: panel/smoke done` | UI panels and effects loaded | ✅ Normal |
| `[HW_DEBUG] Skipping CD-backed sprite loading` | CD sprites not loaded (expected in HW_DEBUG) | ✅ Normal |
| `[TRACE] main: initFirst begin` | Game state initialization started | ✅ Normal |
| `[BARRAGE] Type 0: Loaded N patterns` | Enemy patterns embedded in binary | ✅ Normal |
| `[STATE] Entering IN_GAME (stage 10)` | Game reached playable state | ✅ **Success** |
| `[STATE] IN_GAME (stage 10) ready - Starting gameplay` | Game loop active, ready for input | ✅ **Success** |
| `[GAMEPAD] Gamepad initialized successfully` | Controller detected and ready | ✅ Normal |
| `[MAIN] Main game loop starting` | Main loop ticking (game is running) | ✅ **Success** |

### Error/Warning Messages

| Log Message | What It Means | Action |
|---|---|---|
| `ERROR: HighWorkRam allocation failed` | Out of work RAM | 🔴 **FAIL** — Insufficient VRAM or work RAM |
| `ERROR: Allocation violation detected` | Heap corruption or double-free | 🔴 **FAIL** — Memory management bug |
| `[WARN] Pattern load failed: boss/pattern_01.blb` | Embedded pattern missing/corrupted | 🔴 **FAIL** — Rebuild with correct BulletML |
| `[SYNC_HANG]` or no output for >10s | Synchronization stall (emulator-only issue) | ⚠️ **Skip on hardware** — Use test script instead |

### Performance Indicators

Watch for these in the gameplay window:

```
INFO : [PERF_US] Frame: 16.5ms (60 FPS target)
INFO : [BLIT_US] Render: 14.3ms
INFO : [ALLOC] HighWorkRam: 2048 KB free
```

- **Frame time < 20ms**: Good performance (60 FPS)
- **Render time < 15ms**: Rendering efficient
- **Free VRAM decreasing over time**: Check for leaks

## Allocation Stress Testing

The hardware test script runs a **90-second gameplay window** by default (`GAMEPLAY_MONITOR_SECONDS`) to validate allocation stability. This tests:

1. **Enemy spawning** under high pressure (allocates/deallocates bullets and patterns)
2. **Background updates** (VRAM reallocation for scrolling)
3. **Particle effects** (smoke, explosions if enabled)
4. **Score and bonus systems** (runtime memory churn)

### Pass Criteria

✅ **PASS** when:
- Game reaches `IN_GAME` state without crashes
- No allocation violations logged in the gameplay window
- Main loop continues ticking throughout
- Render performance stays consistent (no frame glitches)

❌ **FAIL** when:
- Hang/stall during initialization (no output for >10s)
- `ERROR: Allocation violation` appears in console
- Crash (console stops outputting mid-gameplay)
- Gameplay loop stops before the window ends

### Manual Stress Test (Without Script)

If you want to manually monitor during gameplay:

1. Upload build via USB: `./tools/run_on_saturn.bat` (it attaches the console afterwards)
2. Play continuously for 90+ seconds
3. Read the console
4. Watch for allocation warnings or crashes

```bash
# Terminal 1: Upload
# Optional but recommended before upload
usbreset "FT245R USB FIFO"
sleep 2
ftx -c

# Then upload; the console follows in the same terminal
./tools/run_on_saturn.bat

# Play for 90 seconds or more, then check for violations
```

## Hardware Control via ESP-SaturnPSU_Control

The optional **ESP-SaturnPSU_Control** device allows automated hardware control through a REST API. This is useful for automated test campaigns.

### Device Setup

See: https://github.com/willll/ESP-SaturnPSU_Control

The device provides:
- **GPIO5 (D1)**: Relay output to control Saturn power/reset
- **GPIO4 (D2)**: Physical button for manual control
- **REST API**: HTTP endpoints for remote control
- **Web UI**: Browser-based control panel

### REST API Endpoints

Assuming the device is at `saturnpsu.local`:

#### Power Control

```bash
# Turn ON
curl -X POST http://saturnpsu.local/api/v1/on
# Response: {"relay_status":"ON"}

# Turn OFF
curl -X POST http://saturnpsu.local/api/v1/off
# Response: {"relay_status":"OFF"}

# Toggle
curl -X POST http://saturnpsu.local/api/v1/toggle
# Response: {"relay_status":"ON"} or {"relay_status":"OFF"}
```

#### Check Status

```bash
curl http://saturnpsu.local/api/v1/status
# Response: {"relay_status":"ON", "latch":0}
```

#### Latch Control (Prevent Rapid Toggles)

```bash
# Set 10-second latch (prevents toggles for 10s)
curl -X POST http://saturnpsu.local/api/v1/latch -H "Content-Type: application/json" \
  -d '{"latch":10}'
# Response: {"latch":10}

# Get current latch period
curl http://saturnpsu.local/api/v1/latch
# Response: {"latch":10}
```

#### Reset (Test Setup)

```bash
# Clear latch and set relay OFF
curl -X POST http://saturnpsu.local/api/v1/reset
# Response: {"reset":true}
```

### Hardware-Assisted Test Campaign Example

A typical automated test flow:

```bash
#!/bin/bash
DEVICE_IP="saturnpsu.local"  # Your ESP-SaturnPSU_Control IP

# Power ON Saturn
curl -X POST http://${DEVICE_IP}/api/v1/on
sleep 2

# Upload and boot HW_DEBUG build
./tools/run_on_saturn.bat

# Wait for test to complete (via log monitoring)
sleep 30

# Power OFF Saturn for next iteration
curl -X POST http://${DEVICE_IP}/api/v1/off
sleep 1
```

Or simply use the provided test script:

```bash
./tools/test_hardware_full.sh saturnpsu.local  # Orchestrates entire cycle
```

### Latch Behavior

The device supports a **latch period** to prevent rapid toggling (useful for relay protection):

- **Latch Period**: Number of seconds during which toggle commands are rejected
- **Range**: 1-3600 seconds (0 = disabled)
- **Response when locked**: HTTP 423 with `{"error":"Latch active"}`

Example: Set 5-second latch to protect relay:
```bash
curl -X POST http://saturnpsu.local/api/v1/latch -H "Content-Type: application/json" \
  -d '{"latch":5}'
```

## Debugging HW_DEBUG Builds

### Common Issues

#### "BuildDrop does not exist"
```bash
# Ensure build completed successfully
cmake --build build_hw_debug
```

#### "SRL_INSTALL_ROOT not set"
```bash
# Set environment variable
export SRL_INSTALL_ROOT=/saturn/SaturnRingLib
```

#### Device upload fails (USB connection)
1. Check USBGamers cartridge is properly connected
2. Check the host sees it: `lsusb | grep 0403:6001` (FTDI FT245R)
3. Reset it: power-cycle the Saturn, `usbreset "FT245R USB FIFO"`, wait 2 s, then `ftx -c`
4. Try a manual upload:
   ```bash
   ftx -x cd/data/0.bin 0x06004000
   ```

### Debug Output

HW_DEBUG builds log to DEV_CART by default. To see logs:

1. **On hardware:** `ftx -c` (attached automatically by `build_and_deploy.sh --saturn` and `run_on_saturn.bat`)
2. **In Mednafen:** build with `-DSRL_LOG_OUTPUT=EMULATOR` instead; DEV_CART output only reaches the cartridge

## Performance Notes

HW_DEBUG builds are **slower** than release builds. They log at INFO level, draw the FPS
and memory overlays, and fire continuously; on hardware the debug build has shown about
25 fps where the release build runs 39-54 fps. Use them to check that the game works, and
an `HW_DEBUG=OFF` build to measure speed.

## Configuration Comparison

| Aspect | Normal Build | HW_DEBUG Build |
|--------|-------------|----------------|
| CD Image | Required | Not needed |
| Audio | Enabled | Disabled |
| Ship | Normal | Invincible, fires on its own |
| Overlays | None | FPS, memory pools, free RAM |
| Speed | Release | Slower (logging, overlays) |
| BulletML | Loaded from CD | Embedded |
| Boot Time | ~17 s of loading from CD | ~1.3 s |
| Log Output | Emulator/Serial | DEV_CART |
| Testing | CD emulators | Real hardware |

## Related Documentation

- [BUILD_GUIDE.md](BUILD_GUIDE.md) — All CMake configuration options
- [AGENTS.md](AGENTS.md) — Development environment setup
- [DRAWING_SYSTEM.md](DRAWING_SYSTEM.md) — Rendering pipeline
- https://github.com/willll/ESP-SaturnPSU_Control — Hardware control device
