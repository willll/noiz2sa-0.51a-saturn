# Noiz2sa Drawing System

How a frame reaches the screen on the Saturn. The PC original drew everything with the
CPU into SDL surfaces and blended them; the port keeps the CPU drawing for the playfield
but hands copying, the background and scaling to the Saturn's video hardware.

Sizes below are for the shipped `NOIZ2SA_SCREEN_DIVISOR=2`: a 320x240 screen with a
160x240 playfield in the middle (`LAYER_WIDTH` x `LAYER_HEIGHT`, `src/screen.h`).

## Screen Layers

| Layer | Holds | Drawn by |
|-------|-------|----------|
| NBG0 (VDP2) | Scrolling background boards, 8-bit bitmap with its own palette | The slave CPU, straight into VRAM, in two windows of one bitmap: one shown, one drawn (`src/background.cpp`) |
| NBG1 (VDP2) | Side panels (score, stage, lives) and, at x=80, the playfield | Panels: `uploadPanelBitmapRegion()` when dirty. Playfield: SCU DMA from `buf` |
| NBG3 (VDP2) | Text: loading screen, debug overlay | SRL debug font (`SRL::Debug::Print`) |
| VDP1 sprites | Title logo glyphs; in tate, the whole playfield | `drawSprite()`; tate: `flipScreen()` |

All playfield and panel pixels are palette indices (`Canvas::Pixel`, 8 bits). The colour
names in `src/clrtbl.h` are the top of 4-entry ramps that blend toward the theme's
background, so changing the colour theme only reloads palettes.

## Buffers

| Buffer | Size | Where | Use |
|--------|------|-------|-----|
| `buf` (`gBufStorage`) | 160x240 | HWRAM, static | The playfield. Every bullet, enemy, shot, fragment and bonus is drawn here by `drawBox()` / `drawLine()` |
| `l1buf` | 160x240 | HWRAM, else LWRAM | Afterimage trail layer, used only with `NOIZ2SA_ENABLE_SMOKE` |
| `lpbuf`, `rpbuf` | 80x240 each | Heap, 16-byte aligned | Side panels |
| `sLayer` (`src/sh1_smoke.cpp`) | 80x120 | LWRAM, only with the SH-1 | The last smoke layer the CD block's SH-1 made |

`buf` sits in HWRAM, on the 32-bit bus, because clearing and drawing it is the hottest
work in a frame.

## One Frame

1. **Slave CPU prepares `buf`** (`startPlayfieldPrep()`, started after the previous
   frame's sync). It waits for the previous DMA copy, then clears `buf`, or fades
   `l1buf` into it when trails are on, or, with the SH-1 smoke, reads the SH-1's
   smoke layer from the CD block's data port and draws it doubled into `buf`, and draws
   the bonus stars. Before starting it the master sends the SH-1 the fragments just
   drawn and starts the get of its last layer (`sh1SmokeBeginFrame()`), and ends that
   get once the slave is done; the smoke shows two frames behind its fragments.
2. **Master waits for it** (`waitPlayfieldPrep()`, bounded: a slave that never answers
   costs one frame without trails, not a hang), then draws the enemies, bullets, ship,
   shots and fragments into `buf`, and the score into the panels. The slave renders the
   next background window a few rows (bands) per frame between its other jobs.
3. **`flipScreen()`** uploads dirty panel rows, queues the playfield copy, and calls
   `SDL_Flip()`, which syncs with SGL.
4. **SCU DMA channel 0 copies `buf` to NBG1** (`startBufDma()`), one table entry per row
   because the layer's rows are 512 bytes apart. It takes about 1.7 ms and runs while
   the CPUs work. SGL uses channels 1 and 2.

In tate (`setScreenOrientation()`), VDP2 cannot turn a layer, so the same DMA copies `buf`
into a VDP1 texture, and VDP1 draws it turned and enlarged by 4/3. The panels are drawn
as half-size VDP1 sprites over the playfield's edges.

## Loading Screen

While data loads, `src/loading_anim.cpp` runs on the slave CPU: it draws rotating cubes
into `buf` at 30 fps and copies them with the same DMA (`startBufCopy()` /
`waitBufCopy()`), behind the NBG3 text. `stopLoadingAnimation()` stops it and clears the
playfield before the title or game takes the slave.

## Rules From Hardware

- **Keep the slave's VDP2 traffic short.** Both SH-2s share one bus. A slave loop that
  polled a VDP2 register non-stop and copied whole frames to VRAM with the CPU froze the
  master on a real Saturn (first loading animation, December 2026); Mednafen does not
  show it. The background's few short bands per frame are fine. For whole frames use
  SCU DMA, and time the slave from a counter bumped by the vblank interrupt in work RAM,
  read past the cache (the `| 0x20000000` mirror).
- **Purge the cache when data crosses CPUs.** Each slave task starts with
  `purgeCpuCache()`, and the master purges after reading the slave's work.
  `SlaveTask::IsDone()` reads uncached for the same reason.
- **Keep `buf` in HWRAM:** the DMA copy reads it, and SCU DMA is not known to reach LWRAM.
- **Keep SGL at 1200 polygons / 1800 vertices or more** (see `BUILD_GUIDE.md`).

## Where to Look

| File | What |
|------|------|
| `src/screen.cpp` | Buffers, `drawBox()`, `drawLine()`, DMA copy, `flipScreen()`, slave playfield job |
| `src/background.cpp` | NBG0 boards, row renderer, window flip |
| `src/clrtbl.cpp` | Colour themes and ramps |
| `src/loading_anim.cpp` | Loading screen animation |
| `src/noiz2sa.cpp` | Draw order per game state (`draw()`) |
