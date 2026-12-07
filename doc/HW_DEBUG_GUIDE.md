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
INFO : [SCREEN] buf=0x606b05c HWRAM-32bit  HWRAM free after: 255620
INFO : [HW_DEBUG] Skipping CD-backed sprite loading
INFO : [MAIN] Sound disabled
INFO : [INIT] First initialization starting
INFO : [BARRAGE] Type 0: Loaded 18 patterns
INFO : [BARRAGE] Type 1: Loaded 23 patterns
INFO : [BARRAGE] Type 2: Loaded 32 patterns
INFO : [INIT] First initialization complete
INFO : [HW_DEBUG] Skipping title/menu and booting directly into endless stage 10
INFO : [STATE] Entering IN_GAME (stage 10)
INFO : [BACKGROUND] NBG0 VRAM addr=0x25e20000 size=131072 mode=8-bit container=512x256
INFO : [BACKGROUND] NBG0 enabled priority=2 transparent=off palette bank=2
INFO : [STATE] IN_GAME (stage 10) ready - Starting gameplay
INFO : [ALLOC_STRESS] baseline captured bulletml_heap_allocs=1073
[MONITOR] ✓ Game initialization complete — starting alloc-stress window (90s)
INFO : [MAIN] Main game loop starting
INFO : [HEARTBEAT] ms=... tick=... status=1 fps=... (then the other heartbeat lines, once a second)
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

The messages below are the game's own (`src/`), as a HW_DEBUG build prints them at INFO
level, among other progress lines.

### Initialization Sequence

| Log Message | What It Means |
|---|---|
| `[SCREEN] buf=0x... HWRAM-32bit` | Playfield buffer allocated in HWRAM |
| `[HW_DEBUG] Skipping CD-backed sprite loading` | Expected in HW_DEBUG |
| `[INIT] First initialization starting` | Preferences, random seed and patterns load next |
| `[BARRAGE] Type 0: Loaded 18 patterns` (then types 1 and 2: 23 and 32) | All embedded patterns parsed |
| `[INIT] First initialization complete` | Loading done |
| `[STATE] Entering IN_GAME (stage 10)` | The stage is being set up |
| `[STATE] IN_GAME (stage 10) ready - Starting gameplay` | **Ready**: `test_hardware_full.sh` waits for this (`GAME_READY_REGEX`) |
| `[ALLOC_STRESS] baseline captured bulletml_heap_allocs=N` | Allocation count recorded; any later growth is a violation |
| `[MAIN] Main game loop starting` | The game is running |
| `[GAMEPAD] No gamepad detected` (warning) | Normal on a rig without a pad; the game keeps running |

### Failure Messages

| Log Message | What It Means |
|---|---|
| `[ALLOC_STRESS] RUNTIME ALLOC DURING GAMEPLAY: +N (obj ... arr ... robj ... rarr ...) status=... tick=...` | A BulletML pool ran empty during play. `test_hardware_full.sh` counts these as violations |
| `[HW_DEBUG] Failed to parse embedded BulletML file: ...` (fatal) | A pattern is corrupt; the build stops. Reconvert the `.blb` files |
| `[BARRAGE] Failed to parse BulletML file: ...` (fatal, CD builds) | That pattern is skipped |
| `[SCREEN] Failed to allocate frame buffers`, `[FOE] Failed to allocate foe[N] pool`, `[BACKGROUND] Failed to allocate VDP2 background layer` (fatal) | Out of memory at start-up |
| `[BML-PREALLOC] FAILED`, `[BML-POOL] task-buffer pool init FAILED`, `[FOECMD_POOL] Preallocation ... failed` (warnings) | A start-up pool is short; expect `ALLOC_STRESS` violations in play |
| No output at all after the upload | The game froze, or the cartridge link dropped (`usb bulk read failed`): power-cycle and retry |

### Speed: the Heartbeat Lines

Once a second the game prints the heartbeat, then a `[PERF]` report of that second's
frames (SRL cuts a log line at 120 characters, so they are short lines):

```
INFO : [HEARTBEAT] ms=... tick=... status=1 fps=28.26 loops=...
INFO : [PERF] fps=28.26 target=60 avg(total=... move=... rend=... sync=... draw=... flip=...)
INFO : [PERF] budget=16666us use=...% over=...% over2x=...%
INFO : [PERF] worst(total=... move=... draw=... sync=...) rendered=.../...
INFO : [PERF] move_hotspot=moveFoes avg_us=... (window_frames=... sim_frames=...)
INFO : [PERF_DRAW] hotspot=drawBullets avg_us=... wait=... bg=... bon=... foes=... frags=... wake=...
INFO : [PERF_DRAW] trail=... shots=... ship=... bullets=... score=... title=... tmenu=...
INFO : [PERF_FOE] foes=avg/peak bullets=avg/peak nb=avg/peak boss=... capped=... budget=... drawn=... culled=...
...
```

- `status`: 0 title, 1 in game, 2 game over, 3 stage clear, 4 pause. Compare speeds only
  over `status=1` lines.
- `fps`: frames drawn per second.
- `avg(...)`: average time per frame over the last second, in microseconds, split into
  game logic (`move`), drawing (`rend` = `draw` + `flip`) and waiting for the display
  (`sync`); `worst(...)` is the slowest frame of that second.
- `[PERF_FOE]`: enemies, bullets and other enemies (`nb`) as average/peak; `capped`
  counts spawns refused by the caps since boot.
- BulletML allocation failures print `[BML-ALLOC] failed`; any is a problem.
- `move_hotspot`, `[PERF_DRAW] hotspot`: the slowest logic and drawing step; the other
  `[PERF_DRAW]` fields time each drawing step (`wait` is the wait for the slave CPU's
  playfield preparation).
- `tools/perf_campaign.sh` collects the `[PERF] fps=` values over several runs.

Remember that HW_DEBUG builds are slower than release builds (see Performance Notes).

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
- `[HEARTBEAT]` lines keep coming, at most 20 s apart (`REQUIRE_HEARTBEAT=0` makes this a warning)

❌ **FAIL** when:
- `[ALLOC_STRESS] RUNTIME ALLOC DURING GAMEPLAY` appears in console
- The heartbeat stops (crash or freeze during play)

⚠️ **INCONCLUSIVE** (exit 2) when the game does not reach `IN_GAME` within `TIMEOUT`
(180 s), or the console link drops before a quarter of the window was watched.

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

HW_DEBUG builds play the release game's rules (same enemy and bullet caps) but do extra
work: they log at INFO level, draw the FPS and memory overlays, and fire continuously. On
hardware the debug build averaged about 55 fps in endless stage 10, slowest second 34 fps,
up to 151 enemies and bullets at once (2026-12-07). Use them to check that the game works, and an `HW_DEBUG=OFF` build to
measure speed.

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
