/*
 * $Id: background.c,v 1.2 2002/12/31 09:34:34 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/**
 * Handle background graphics.
 *
 * @version $Revision: 1.2 $
 */
#include "SDL.h"
#include <srl.hpp>
#include <srl_memory.hpp> // for memory allocation
#include <srl_log.hpp>    // for logging
#include <srl_system.hpp> // for exit

#include "memory_factory.h"
#include "noiz2sa.h"
#include "screen.h"
#include "clrtbl.h"
#include "vector.h"
#include "background.h"

static Board board[BOARD_MAX];
static void *backgroundLayerVram = nullptr;
static int backgroundLayerVramSize = 0;
static bool sBgOutlineOnly = false; // boards drawn as outlines, no fill
static constexpr int BACKGROUND_BITMAP_WIDTH = 512;
static constexpr int BACKGROUND_BITMAP_HEIGHT = 256;

static constexpr int BACKGROUND_SCREEN_X = (SCREEN_WIDTH - LAYER_WIDTH) / 2;

// Double buffer inside the NBG0 bitmap, so the slave draws straight into VRAM with
// no copy. Normal: window 0 sits behind the playfield, window 1 just right of the
// visible area; showing window 1 scrolls NBG0 by the gap, the rest of the line stays
// black.
static constexpr int kBgWindowXNormal[2] = {BACKGROUND_SCREEN_X, SCREEN_WIDTH};
static_assert(kBgWindowXNormal[1] + LAYER_WIDTH <= BACKGROUND_BITMAP_WIDTH, "background window 1 must fit in the NBG0 bitmap");
static_assert(SCREEN_WIDTH + (kBgWindowXNormal[1] - kBgWindowXNormal[0]) - BACKGROUND_BITMAP_WIDTH <= kBgWindowXNormal[0],
              "while window 1 is shown, the line wrapping round the bitmap must not reach window 0");
// Tate: the picture is drawn already turned (the playfield's height x width), and
// VDP2 enlarges NBG0 by TATE_SCALE_NUM / TATE_SCALE_DEN, so one window's width fills
// the screen's. The two windows sit side by side; VDP2 window 0 limits NBG0 to the
// playfield's place, so the rest of the bitmap never shows.
static constexpr int kBgWindowXTate[2] = {0, BACKGROUND_BITMAP_WIDTH / 2};
static_assert(kBgWindowXTate[1] + LAYER_HEIGHT <= BACKGROUND_BITMAP_WIDTH, "background window 1 must fit in the NBG0 bitmap");
static_assert(SCREEN_WIDTH * TATE_SCALE_DEN / TATE_SCALE_NUM == LAYER_HEIGHT, "the screen must show one window's width");

// Picture layout for sBgOrientation; changed only while the slave pipeline is stopped.
static int sBgOrientation = NOIZ2SA_TATE; // set up by applyBackgroundOrientation()
static int sBgWidth = LAYER_WIDTH;
static int sBgHeight = LAYER_HEIGHT;
static const int *sBgWindowX = kBgWindowXNormal;
static constexpr int kBgMaxSide = LAYER_HEIGHT > LAYER_WIDTH ? LAYER_HEIGHT : LAYER_WIDTH;
static int sBgFront = 0; ///< window NBG0 shows

static int bdIdx;
static int boardMx, boardMy;
static int boardRepx, boardRepy;
static int boardRepXn, boardRepYn;

// NBG0 is an 8-bit bitmap with its own palette: each pixel is one of these indices.
static constexpr uint8_t kBgPixelOutside = 0; ///< black, beside the playfield
static constexpr uint8_t kBgPixelBase = 1;
static constexpr uint8_t kBgPixelFill = 2;
static constexpr uint8_t kBgPixelBorder = 3;
static constexpr uint32_t BACKGROUND_HASH_OFFSET = 2166136261u;
static constexpr uint32_t BACKGROUND_HASH_PRIME = 16777619u;

/** @brief Mixes one byte into the background bitmap hash. */
static inline uint32_t hashBackgroundByte(uint32_t hash, uint8_t value)
{
  return (hash ^ value) * BACKGROUND_HASH_PRIME;
}

/** @brief Writes a solid horizontal span of 8-bit pixels, four per 32-bit store. */
static void fillBackgroundSpan(uint8_t *dst, int count, uint8_t pixel)
{
  while (count > 0 && ((uintptr_t)dst & 3u) != 0u)
  {
    *dst++ = pixel;
    count--;
  }
  const uint32_t quad = pixel * 0x01010101u;
  uint32_t *dst32 = (uint32_t *)dst;
  uint32_t *const end32 = dst32 + (count >> 2);
  while (dst32 + 4 <= end32)
  {
    dst32[0] = quad;
    dst32[1] = quad;
    dst32[2] = quad;
    dst32[3] = quad;
    dst32 += 4;
  }
  while (dst32 < end32)
    *dst32++ = quad;
  dst = (uint8_t *)dst32;
  for (count &= 3; count > 0; count--)
    *dst++ = pixel;
}

/** @brief One board rectangle, already clipped to the screen. */
struct BackgroundRect
{
  int16_t x, y, width, height;
  bool outline = false; ///< from Board::outline
};
// Largest background: 53 boards repeated 4x4 = 848 rectangles.
static constexpr int kMaxBackgroundRects = 1024;

/** @brief Clips one board rectangle to the screen; false if nothing is left to draw. */
static bool clipBackgroundRect(int centerX, int centerY, int width, int height, BackgroundRect *out)
{
  int x = centerX - (width >> 1);
  int y = centerY - (height >> 1);
  if (x < 0)
  {
    width += x;
    x = 0;
  }
  if (x + width > LAYER_WIDTH)
  {
    width = LAYER_WIDTH - x;
  }
  if (width <= 1)
    return false;
  if (y < 0)
  {
    height += y;
    y = 0;
  }
  if (y + height > LAYER_HEIGHT)
  {
    height = LAYER_HEIGHT - y;
  }
  if (height <= 1)
    return false;
  *out = BackgroundRect{(int16_t)x, (int16_t)y, (int16_t)width, (int16_t)height};
  return true;
}

/** @brief Tate: turns a playfield rectangle into the picture's orientation (as
 *  playfieldToScene() in screen.cpp turns the playfield). */
static inline void turnBackgroundRect(BackgroundRect *rc)
{
  if (sBgOrientation == TATE_CW)
    *rc = BackgroundRect{rc->y, (int16_t)(LAYER_WIDTH - rc->x - rc->width), rc->height, rc->width};
  else if (sBgOrientation == TATE_CCW)
    *rc = BackgroundRect{(int16_t)(LAYER_HEIGHT - rc->y - rc->height), rc->x, rc->height, rc->width};
}

/** @brief Positions and clips every visible board rectangle, in drawing order.
 *  Done once per render: the divisions here used to be repeated for every band. */
static int collectBackgroundRects(
    const Board *srcBoard,
    int srcBoardRepx,
    int srcBoardRepy,
    int srcBoardRepXn,
    int srcBoardRepYn,
    BackgroundRect *rects)
{
  int count = 0;
  const int osx = -srcBoardRepx * (srcBoardRepXn / 2);
  const int osy = -srcBoardRepy * (srcBoardRepYn / 2);

  for (int i = 0; i < BOARD_MAX; i++)
  {
    if (srcBoard[i].width == NOT_EXIST)
    {
      continue;
    }

    const Board *bd = &(srcBoard[i]);
    int ox = osx;
    for (int rx = 0; rx < srcBoardRepXn; rx++, ox += srcBoardRepx)
    {
      int oy = osy;
      for (int ry = 0; ry < srcBoardRepYn; ry++, oy += srcBoardRepy)
      {
        if (count < kMaxBackgroundRects &&
            clipBackgroundRect(
                (bd->x + ox) / bd->z + LAYER_WIDTH / 2,
                (bd->y + oy) / bd->z + LAYER_HEIGHT / 2,
                bd->width,
                bd->height,
                &rects[count]))
        {
          turnBackgroundRect(&rects[count]);
          rects[count].outline = bd->outline;
          count++;
        }
      }
    }
  }
  return count;
}

// Row renderer state, in HWRAM (stores to LWRAM cost ~21 cycles, HWRAM ~8, VRAM ~13).
// A row only differs from the one above where a rectangle starts, ends, or passes
// its top or bottom border, so every other row reuses the previous one.
static BackgroundRect sBgRects[kMaxBackgroundRects];
static int sBgRectCount = 0;
static int16_t sBgStartHead[kBgMaxSide];       ///< first rectangle starting on this row, -1 none
static int16_t sBgNext[kMaxBackgroundRects];      ///< next rectangle starting on the same row
static uint8_t sBgRowEvent[kBgMaxSide];        ///< row differs from the row above
static int16_t sBgActive[2][kMaxBackgroundRects]; ///< rectangles covering the row, in drawing order
static int sBgActiveSel = 0;
static int sBgActiveCount = 0;
alignas(4) static uint8_t sBgRow[kBgMaxSide];
static_assert(LAYER_WIDTH % 16 == 0 && LAYER_HEIGHT % 16 == 0, "rows are copied four words at a time");

/** @brief Collects the visible rectangles and indexes them by row for the row renderer. */
static void prepareBackgroundRects(const Board *srcBoard, int srcBoardRepx, int srcBoardRepy,
                                   int srcBoardRepXn, int srcBoardRepYn)
{
  sBgRectCount = collectBackgroundRects(srcBoard, srcBoardRepx, srcBoardRepy, srcBoardRepXn, srcBoardRepYn, sBgRects);
  for (int y = 0; y < sBgHeight; y++)
  {
    sBgStartHead[y] = -1;
    sBgRowEvent[y] = 0;
  }
  // Backwards, so each row's chain lists its rectangles in drawing order.
  for (int i = sBgRectCount - 1; i >= 0; i--)
  {
    const int top = sBgRects[i].y;
    const int bottom = top + sBgRects[i].height - 1; // height >= 2 after clipping
    sBgNext[i] = sBgStartHead[top];
    sBgStartHead[top] = (int16_t)i;
    sBgRowEvent[top] = 1;
    sBgRowEvent[top + 1] = 1; // top border row -> inside rows
    sBgRowEvent[bottom] = 1;
    if (bottom + 1 < sBgHeight)
      sBgRowEvent[bottom + 1] = 1;
  }
  sBgRowEvent[0] = 1;
  sBgActiveCount = 0;
}

/** @brief Updates the rectangles covering row y and draws the row into sBgRow.
 *  outlineOnly leaves board insides empty, so boards underneath stay visible. */
static void buildBackgroundRow(int y, bool outlineOnly)
{
  // Merge the still-open rectangles with those starting here; both lists are in drawing order.
  const int16_t *in = sBgActive[sBgActiveSel];
  int16_t *out = sBgActive[sBgActiveSel ^ 1];
  int n = 0;
  int a = 0;
  int s = sBgStartHead[y];
  while (a < sBgActiveCount || s >= 0)
  {
    int r;
    if (s >= 0 && (a >= sBgActiveCount || s < in[a]))
    {
      r = s;
      s = sBgNext[s];
    }
    else
    {
      r = in[a++];
    }
    if (sBgRects[r].y + sBgRects[r].height > y)
      out[n++] = (int16_t)r;
  }
  sBgActiveSel ^= 1;
  sBgActiveCount = n;

  fillBackgroundSpan(sBgRow, sBgWidth, kBgPixelBase);
  for (int i = 0; i < n; i++)
  {
    const BackgroundRect &rc = sBgRects[out[i]];
    uint8_t *line = sBgRow + rc.x;
    if (y == rc.y || y == rc.y + rc.height - 1)
    {
      fillBackgroundSpan(line, rc.width, kBgPixelBorder);
    }
    else
    {
      line[0] = kBgPixelBorder;
      if (!outlineOnly && !rc.outline)
        fillBackgroundSpan(line + 1, rc.width - 2, kBgPixelFill);
      line[rc.width - 1] = kBgPixelBorder;
    }
  }
}

/** @brief Draws rows [y0, y1) into a background window in VRAM, each pixel written once.
 *  Rows must be drawn in order after prepareBackgroundRects(). */
static void renderBackgroundRows(int window, int y0, int y1, bool outlineOnly)
{
  uint8_t *const windowBase = (uint8_t *)backgroundLayerVram + sBgWindowX[window];
  const int words = sBgWidth / 4;
  for (int y = y0; y < y1; y++)
  {
    if (sBgRowEvent[y] != 0)
      buildBackgroundRow(y, outlineOnly);
    uint32_t *dst = (uint32_t *)(windowBase + y * BACKGROUND_BITMAP_WIDTH);
    const uint32_t *src = (const uint32_t *)sBgRow;
    for (int i = 0; i < words; i += 4)
    {
      dst[i] = src[i];
      dst[i + 1] = src[i + 1];
      dst[i + 2] = src[i + 2];
      dst[i + 3] = src[i + 3];
    }
  }
}

/** @brief Draws the whole background into a window (master; the slave must be idle). */
static void renderBackgroundBitmap(int window)
{
  prepareBackgroundRects(board, boardRepx, boardRepy, boardRepXn, boardRepYn);
  renderBackgroundRows(window, 0, sBgHeight, sBgOutlineOnly);
}

/** @brief Makes NBG0 show a window; SGL applies the scroll at the next VBlank. */
static void showBackgroundWindow(int window)
{
  sBgFront = window;
  // In bitmap pixels. Tate: the scroll wraps round the bitmap, so the picture starts
  // TATE_MARGIN_X rows down.
  SRL::Math::Types::Vector2D position = sBgOrientation == SCREEN_NORMAL
      ? SRL::Math::Types::Vector2D(SRL::Math::Types::Fxp::Convert(sBgWindowX[window] - BACKGROUND_SCREEN_X), SRL::Math::Types::Fxp::Convert(0))
      : SRL::Math::Types::Vector2D(SRL::Math::Types::Fxp::Convert(sBgWindowX[window]),
                                   SRL::Math::Types::Fxp::Convert(BACKGROUND_BITMAP_HEIGHT - TATE_MARGIN_X));
  SRL::VDP2::NBG0::SetPosition(position);
}

// SGL's slSynch() waits for the slave, so each slave run must stay short (8 bands fit a
// 60 fps frame beside the playfield clear; 4 held the sync up to 5 ms): one run
// collects the rectangles, then each run draws one band into the hidden window.
// The collect run follows a flip, so the window being drawn is never on screen.
static constexpr int kBgBands = 8;
static constexpr int kBgCollectStep = 0; ///< steps 1..kBgBands draw band step-1
static_assert(LAYER_WIDTH % kBgBands == 0 && LAYER_HEIGHT % kBgBands == 0, "background bands must tile the layer");

class BackgroundRenderTask : public SlaveTask
{
public:
  /** @brief Captures the board state for the next picture, drawn into window. */
  void Prepare(
      const Board *srcBoard,
      int srcBoardRepx,
      int srcBoardRepy,
      int srcBoardRepXn,
      int srcBoardRepYn,
      int window)
  {
    memcpy(snapshotBoard, srcBoard, sizeof(snapshotBoard));
    snapshotBoardRepx = srcBoardRepx;
    snapshotBoardRepy = srcBoardRepy;
    snapshotBoardRepXn = srcBoardRepXn;
    snapshotBoardRepYn = srcBoardRepYn;
    targetWindow = window;
    outlineOnly = sBgOutlineOnly; // per picture, so all bands match
  }

  /** @brief Selects what the next run does: kBgCollectStep or a band 1..kBgBands. */
  void SetStep(int nextStep)
  {
    step = nextStep;
  }

protected:
  /** @brief Runs one pipeline step on the slave. */
  void Do() override
  {
    // SRL purges the slave cache only in DEBUG builds. The master rewrites the
    // snapshot and step between runs, so drop any stale cached copy first.
    purgeCpuCache();

    if (step == kBgCollectStep)
    {
      prepareBackgroundRects(snapshotBoard, snapshotBoardRepx, snapshotBoardRepy,
                             snapshotBoardRepXn, snapshotBoardRepYn);
    }
    else if (step >= 1 && step <= kBgBands)
    {
      const int bandRows = sBgHeight / kBgBands;
      renderBackgroundRows(targetWindow, (step - 1) * bandRows, step * bandRows, outlineOnly);
    }
  }

private:
  Board snapshotBoard[BOARD_MAX];
  int snapshotBoardRepx = 0;
  int snapshotBoardRepy = 0;
  int snapshotBoardRepXn = 0;
  int snapshotBoardRepYn = 0;
  int targetWindow = 1;
  int step = -1;
  bool outlineOnly = false;
};

static BackgroundRenderTask backgroundRenderTask;
static int sBgStep = -1; ///< step of the run in flight
static bool sBgTaskInFlight = false;

/** @brief Allocates the VDP2 background layer if it is not already present. */
/** @brief Loads the theme's background colours into NBG0's palette bank. */
static void loadBackgroundPalette()
{
  const BackgroundColors &bg = kBgColors[colorTheme];
  static SRL::Types::HighColor paletteColors[4];
  paletteColors[kBgPixelOutside] = SRL::Types::HighColor(0, 0, 0);
  paletteColors[kBgPixelBase] = SRL::Types::HighColor(bg.base[0], bg.base[1], bg.base[2]);
  paletteColors[kBgPixelFill] = SRL::Types::HighColor(bg.fill[0], bg.fill[1], bg.fill[2]);
  paletteColors[kBgPixelBorder] = SRL::Types::HighColor(bg.border[0], bg.border[1], bg.border[2]);
  SRL::VDP2::NBG0::TilePalette.Load(paletteColors, 4);
}

/** @brief Sets the picture layout, zoom and window for sBgOrientation (pipeline stopped). */
static void applyBackgroundOrientation()
{
  const bool tate = sBgOrientation != SCREEN_NORMAL;
  sBgWidth = tate ? LAYER_HEIGHT : LAYER_WIDTH;
  sBgHeight = tate ? LAYER_WIDTH : LAYER_HEIGHT;
  sBgWindowX = tate ? kBgWindowXTate : kBgWindowXNormal;
  // Coordinate increment below 1 enlarges: TATE_SCALE_NUM / TATE_SCALE_DEN.
  const FIXED zoom = tate ? (FIXED)((TATE_SCALE_DEN << 16) / TATE_SCALE_NUM) : (FIXED)(1 << 16);
  slZoomNbg0(zoom, zoom);
  slScrWindowModeNbg0(tate ? win0_IN : 0);
  // The other layout's pictures would show beside the playfield (normal mode).
  SRL::VDP2::VRAM::Blank(backgroundLayerVram, backgroundLayerVramSize);
}

static void ensureBackgroundLayer()
{
  if (backgroundLayerVram != nullptr)
  {
    return;
  }

  SRL::Bitmap::BitmapInfo backgroundInfo(BACKGROUND_BITMAP_WIDTH, BACKGROUND_BITMAP_HEIGHT);
  backgroundInfo.ColorMode = SRL::CRAM::TextureColorMode::Paletted256;

  // 512x256 8-bit = one 128 KB bank, 2 VRAM access cycles.
  backgroundLayerVramSize = BACKGROUND_BITMAP_WIDTH * BACKGROUND_BITMAP_HEIGHT;
  backgroundLayerVram = SRL::VDP2::VRAM::Allocate(backgroundLayerVramSize, 32, SRL::VDP2::VramBank::A1, 2);
  if (backgroundLayerVram == nullptr)
  {
    SRL::Logger::LogFatal("[BACKGROUND] Failed to allocate VDP2 background layer");
    SRL::System::Exit(1);
  }

  const int32_t paletteBank = SRL::CRAM::GetFreeBank(SRL::CRAM::TextureColorMode::Paletted256);
  if (paletteBank < 0)
  {
    SRL::Logger::LogFatal("[BACKGROUND] No free CRAM bank for the background palette");
    SRL::System::Exit(1);
  }
  SRL::CRAM::SetBankUsedState((uint16_t)paletteBank, SRL::CRAM::TextureColorMode::Paletted256, true);
  SRL::VDP2::NBG0::TilePalette = SRL::CRAM::Palette(SRL::CRAM::TextureColorMode::Paletted256, (uint16_t)paletteBank);
  loadBackgroundPalette();

  SRL::Logger::LogInfo(
      "[BACKGROUND] NBG0 VRAM addr=%p size=%d mode=8-bit container=%dx%d",
      backgroundLayerVram,
      backgroundLayerVramSize,
      BACKGROUND_BITMAP_WIDTH,
      BACKGROUND_BITMAP_HEIGHT);

  SRL::VDP2::NBG0::SetCellAddress(backgroundLayerVram, backgroundLayerVramSize);
  SRL::VDP2::NBG0::Init(backgroundInfo);
  // NBG0 shows only where the tate playfield is (screen pixels, inclusive corners);
  // the window is only switched on in tate, see applyBackgroundOrientation().
  slScrWindow0(0, TATE_MARGIN_X * TATE_SCALE_NUM / TATE_SCALE_DEN, SCREEN_WIDTH - 1,
               (TATE_MARGIN_X + LAYER_WIDTH) * TATE_SCALE_NUM / TATE_SCALE_DEN);
  applyBackgroundOrientation();
  showBackgroundWindow(0);
  SRL::VDP2::NBG0::TransparentDisable();
  SRL::VDP2::NBG0::SetPriority(SRL::VDP2::Priority::Layer2);
  SRL::VDP2::NBG0::ScrollEnable();
  SRL::Logger::LogInfo("[BACKGROUND] NBG0 enabled priority=2 transparent=off palette bank=%d", (int)paletteBank);
}

/** @brief Dispatches one slave run per frame; never waits for the slave. */
static void stepBackgroundPipeline()
{
  ensureBackgroundLayer();

  int nextStep = kBgCollectStep;
  if (sBgTaskInFlight)
  {
    if (!backgroundRenderTask.IsDone())
    {
      return; // the slave is still on the previous run
    }
    sBgTaskInFlight = false;
    if (sBgStep == kBgBands)
    {
      showBackgroundWindow(sBgFront ^ 1); // finished picture
    }
    else
    {
      nextStep = sBgStep + 1;
    }
  }

  if (nextStep == kBgCollectStep)
  {
    backgroundRenderTask.Prepare(board, boardRepx, boardRepy, boardRepXn, boardRepYn, sBgFront ^ 1);
  }
  sBgStep = nextStep;
  backgroundRenderTask.SetStep(sBgStep);
  SRL::Slave::ExecuteOnSlave(backgroundRenderTask);
  sBgTaskInFlight = true;
}

/** @brief Waits for any slave run and restarts the pipeline, so the master can use
 *  the shared renderer state. */
static void stopBackgroundPipeline()
{
  if (sBgTaskInFlight)
  {
    while (!backgroundRenderTask.IsDone())
    {
    }
    sBgTaskInFlight = false;
  }
  sBgStep = -1;
}

/** @brief Redraws the background immediately (stage start). */
static void refreshBackgroundBitmap()
{
  ensureBackgroundLayer();
  stopBackgroundPipeline();
  renderBackgroundBitmap(sBgFront ^ 1);
  showBackgroundWindow(sBgFront ^ 1);
}

void setBackgroundOrientation(int orientation)
{
  sBgOrientation = orientation;
  if (backgroundLayerVram == nullptr)
  {
    return; // ensureBackgroundLayer() applies it
  }
  stopBackgroundPipeline();
  applyBackgroundOrientation();
  renderBackgroundBitmap(sBgFront ^ 1);
  showBackgroundWindow(sBgFront ^ 1);
}

/** @brief Initialises the background system. */
void initBackground()
{
  int i;
  for (i = 0; i < BOARD_MAX; i++)
  {
    board[i].width = NOT_EXIST;
  }
}

/** @brief Adds one board element to the background layout. */
static void addBoard(int x, int y, int z, int width, int height)
{
  if (bdIdx >= BOARD_MAX)
    return;
  board[bdIdx].x = x;
  board[bdIdx].y = y;
  z *= SCREEN_DIVISOR;
  board[bdIdx].z = z;
  board[bdIdx].width = width / z;
  board[bdIdx].height = height / z;
  board[bdIdx].outline = false;
  bdIdx++;
}

/** @brief Selects the stage background for the given stage number. */
void setStageBackground(int bn)
{
  int i, j, k;
  ensureBackgroundLayer();
  bdIdx = 0;

  switch (bn)
  {
  case 0:
  case 6:
    addBoard(9000, 9000, 500, 25000, 25000);
    for (i = 0; i < 4; i++)
    {
      for (j = 0; j < 4; j++)
      {
        if (i > 1 || j > 1)
        {
          addBoard(i * 16384, j * 16384, 500, 10000 + (i * 12345) % 3000, 10000 + (j * 54321) % 3000);
        }
      }
    }
    for (j = 0; j < 8; j++)
    {
      for (i = 0; i < 4; i++)
      {
        addBoard(0, i * 16384, 500 - j * 50, 20000 - j * 1000, 12000 - j * 500);
      }
    }
    for (i = 0; i < 8; i++)
    {
      addBoard(0, i * 8192, 100, 20000, 6400);
    }
    if (bn == 0)
    {
      boardMx = 40;
      boardMy = 300;
    }
    else
    {
      boardMx = -40;
      boardMy = 480;
    }
    boardRepx = boardRepy = 65536;
    boardRepXn = boardRepYn = 4;
    break;
  case 1:
    addBoard(12000, 12000, 400, 48000, 48000);
    addBoard(12000, 44000, 400, 48000, 8000);
    addBoard(44000, 12000, 400, 8000, 48000);
    for (i = 0; i < 16; i++)
    {
      addBoard(0, 0, 400 - i * 10, 16000, 16000);
      if (i < 6)
      {
        addBoard(9600, 16000, 400 - i * 10, 40000, 16000);
      }
    }
    boardMx = 128;
    boardMy = 512;
    boardRepx = boardRepy = 65536;
    boardRepXn = boardRepYn = 4;
    break;
  case 2:
    for (i = 0; i < 16; i++)
    {
      addBoard(7000 + i * 3000, 0, 1600 - i * 100, 24000, 5000);
      addBoard(7000 + i * 3000, 50000, 1600 - i * 100, 4000, 10000);
      addBoard(-7000 - i * 3000, 0, 1600 - i * 100, 24000, 5000);
      addBoard(-7000 - i * 3000, 50000, 1600 - i * 100, 4000, 10000);
    }
    boardMx = 0;
    boardMy = 1200;
    boardRepx = 0;
    boardRepy = 65536;
    boardRepXn = 1;
    boardRepYn = 10;
    break;
  case 3:
    addBoard(9000, 9000, 500, 30000, 30000);
    for (i = 0; i < 4; i++)
    {
      for (j = 0; j < 4; j++)
      {
        if (i > 1 || j > 1)
        {
          addBoard(i * 16384, j * 16384, 500, 12000 + (i * 12345) % 3000, 12000 + (j * 54321) % 3000);
        }
      }
    }
    for (i = 0; i < 4; i++)
    {
      for (j = 0; j < 4; j++)
      {
        if ((i > 1 || j > 1) && (i + j) % 3 == 0)
        {
          addBoard(i * 16384, j * 16384, 480, 9000 + (i * 12345) % 3000, 9000 + (j * 54321) % 3000);
        }
      }
    }
    addBoard(9000, 9000, 480, 20000, 20000);
    addBoard(9000, 9000, 450, 20000, 20000);
    addBoard(32768, 40000, 420, 65536, 5000);
    addBoard(30000, 32768, 370, 4800, 65536);
    addBoard(32768, 0, 8, 65536, 10000);
    // So close (depth 8) that it covers the whole playfield for about a second every
    // 11 s, in one flat colour: drawn as an outline here, so the sweep still shows.
    board[bdIdx - 1].outline = true;
    boardMx = 10;
    boardMy = 100;
    boardRepx = boardRepy = 65536;
    boardRepXn = boardRepYn = 4;
    break;
  case 4:
    addBoard(32000, 12000, 160, 48000, 48000);
    addBoard(32000, 44000, 160, 48000, 8000);
    addBoard(64000, 12000, 160, 8000, 48000);
    for (i = 0; i < 16; i++)
    {
      addBoard(20000, 0, 160 - i * 10, 16000, 16000);
      if (i < 6)
      {
        addBoard(29600, 16000, 160 - i * 10, 40000, 16000);
      }
    }
    boardMx = 0;
    boardMy = 128;
    boardRepx = boardRepy = 65536;
    boardRepXn = 2;
    boardRepYn = 2;
    break;
  case 5:
    for (k = 0; k < 5; k++)
    {
      j = 0;
      for (i = 0; i < 16; i++)
      {
        addBoard(j, i * 4096, 200 - k * 10, 16000, 4096);
        addBoard(j + 16000 - j * 2, i * 4096, 200 - k * 10, 16000, 4096);
        if (i < 4)
          j += 2000;
        else if (i < 6)
          j -= 3500;
        else if (i < 12)
          j += 1500;
        else
          j -= 2000;
      }
    }
    boardMx = -10;
    boardMy = 25;
    boardRepx = boardRepy = 65536;
    boardRepXn = boardRepYn = 2;
    break;
  }

  refreshBackgroundBitmap();
}

/** @brief Switches between filled and outline-only boards; the next background cycle shows it. */
void toggleBackgroundOutlines()
{
  sBgOutlineOnly = !sBgOutlineOnly;
}

void reloadBackgroundColors()
{
  if (backgroundLayerVram != nullptr)
    loadBackgroundPalette();
}

/** @brief Advances the background animation and update cadence. */
void moveBackground()
{
  int i;
  Board *bd;
  // Always update scroll positions — cheap integer math, needed every tick
  // for correct game-speed scrolling regardless of render rate.
  for (i = 0; i < bdIdx; i++)
  {
    bd = &(board[i]);
    bd->x += boardMx;
    bd->y += boardMy;
    bd->x &= (boardRepx - 1);
    bd->y &= (boardRepy - 1);
  }
}

/** @brief Draws the current background state to the screen. */
void drawBackground()
{
  // Once per drawn frame (a frame can run several ticks): the slave renders and
  // copies finished bitmaps to VRAM.
  stepBackgroundPipeline();
}

/** @brief Returns a hash of the current background bitmap for debugging. */
unsigned int getBackgroundDebugBitmapHash()
{
  // Render the current board state now, regardless of the slave pipeline's progress.
  refreshBackgroundBitmap();

  uint32_t hash = BACKGROUND_HASH_OFFSET;
  // Uncached: the slave also writes this VRAM.
  const uintptr_t windowBase = ((uintptr_t)backgroundLayerVram | 0x20000000u) + sBgWindowX[sBgFront];
  for (int y = 0; y < sBgHeight; y++)
  {
    const volatile uint8_t *row = (const volatile uint8_t *)(windowBase + y * BACKGROUND_BITMAP_WIDTH);
    for (int x = 0; x < sBgWidth; x++)
    {
      hash = hashBackgroundByte(hash, row[x]);
    }
  }

  return hash;
}

/** @brief Returns the number of active boards in the background layout. */
int getBackgroundDebugBoardCount()
{
  return bdIdx;
}
