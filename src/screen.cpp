/*
 * $Id: screen.c,v 1.3 2003/02/09 07:34:16 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 * Copyright 2016 Michal Nowikowski. All rights reserved.
 */

/**
 * SDL screen handler.
 *
 * @version $Revision: 1.3 $
 */
#include <math.h>
#include <srl.hpp>
#include <srl_log.hpp> // for logging
#include <srl_memory.hpp> // for LowWorkRam frame buffer allocation
#include <srl_string.hpp> // for string and memory functions
#include <srl_system.hpp> // for exit
#include <srl_bitmap.hpp> // for TGA loading
#include "SDL.h"

#include "noiz2sa.h"
#include "screen.h"
#include "clrtbl.h"
#include "vector.h"
#include "degutil.h"
#include "letterrender.h"
#include "attractmanager.h"
#include "gamepad.h"
#include "graphics_factory.h"
#include "canvas_palette.h"
#include "background.h"


using namespace SRL::Math::Types;

int brightness = DEFAULT_BRIGHTNESS;

static SRL_Surface *video, *layer, *lpanel, *rpanel;
static SRL_Surface videoSurface;
static SRL_Surface layerSurface;
static SRL_Surface lpanelSurface;
static SRL_Surface rpanelSurface;

// l1buf: the smoke trail layer (HWRAM, else LWRAM); l2buf: unused, LWRAM.
Canvas::Pixel *l1buf = nullptr;
Canvas::Pixel *l2buf = nullptr;
// buf is the playfield sprite layer, written every frame by CPU (memset + draw calls).
// Declared as a static BSS array so it lives in HWRAM (0x06xxxxxx, 32-bit bus) BEFORE
// __heap_start, completely outside the TLSF pool.  This gives ~2× faster memset than
// LWRAM (16-bit bus) without any risk of overwriting TLSF metadata.
// IMPORTANT: keep this array ≤ lyrSize bytes; do NOT resize SCREEN_DIVISOR without
//            updating this declaration.
alignas(4) static Canvas::Pixel gBufStorage[LAYER_WIDTH * LAYER_HEIGHT]; // word-wise fade/clear
Canvas::Pixel *buf   = nullptr;
Canvas::Pixel *lpbuf = nullptr;
Canvas::Pixel *rpbuf = nullptr;
static SDL_Rect layerRect, layerClearRect;
static SDL_Rect lpanelRect, rpanelRect, panelClearRect;

int screenOrientation = NOIZ2SA_TATE;

/** @brief Tate: converts a point of the player's view (SCREEN_HEIGHT wide, SCREEN_WIDTH
 *  tall, as seen on the turned TV) to SRL scene coordinates (screen centre 0,0). */
static inline Vector2D viewToScene(const Fxp vx, const Fxp vy)
{
  if (screenOrientation == TATE_CW)
    return Vector2D(vy - Fxp(SCREEN_WIDTH / 2), Fxp(SCREEN_HEIGHT / 2) - vx);
  return Vector2D(Fxp(SCREEN_WIDTH / 2) - vy, vx - Fxp(SCREEN_HEIGHT / 2));
}

/** @brief Converts playfield pixel coordinates to SRL scene coordinates (screen centre 0,0).
 *  In tate the playfield is turned: see TATE_MARGIN_X in screen.h. */
static inline Vector2D playfieldToScene(const Fxp x, const Fxp y)
{
  if (screenOrientation != SCREEN_NORMAL)
  {
    static constexpr Fxp kScale = Fxp((double)TATE_SCALE_NUM / TATE_SCALE_DEN);
    return viewToScene((x + Fxp::Convert(TATE_MARGIN_X)) * kScale, y * kScale);
  }
  return Vector2D(x + Fxp::Convert(layerRect.x - SCREEN_WIDTH / 2), y + Fxp::Convert(layerRect.y - SCREEN_HEIGHT / 2));
}

/** @brief Corners of a playfield rectangle in scene coordinates, in the order a
 *  4-point sprite takes them: top-left, top-right, bottom-right, bottom-left. */
static void playfieldRectToScene(const int x, const int y, const int width, const int height, Vector2D corners[4])
{
  corners[0] = playfieldToScene(Fxp::Convert(x), Fxp::Convert(y));
  corners[1] = playfieldToScene(Fxp::Convert(x + width), Fxp::Convert(y));
  corners[2] = playfieldToScene(Fxp::Convert(x + width), Fxp::Convert(y + height));
  corners[3] = playfieldToScene(Fxp::Convert(x), Fxp::Convert(y + height));
}
static void *panelLayerVram = nullptr;
static int panelLayerVramSize = 0;
static constexpr int PANEL_LAYER_WIDTH = 512;
static constexpr int PANEL_LAYER_HEIGHT = 256;
static constexpr int PANEL_LAYER_RIGHT_X = SCREEN_WIDTH - PANEL_WIDTH;
static constexpr int PANEL_LAYER_PLAYFIELD_X = (SCREEN_WIDTH - LAYER_WIDTH) / 2;

struct PendingLineCommand
{
  int16_t x1;
  int16_t y1;
  int16_t x2;
  int16_t y2;
  Canvas::Pixel color;
};

static constexpr int MAX_PENDING_LINE_COMMANDS = 512;
static PendingLineCommand pendingLineCommands[MAX_PENDING_LINE_COMMANDS];
static int pendingLineCommandCount = 0;
static ScreenVdpPerfStats gScreenVdpPerfStats{};

// Handle TGA images in ISO 8:3 format
#define SPRITE_NUM 7

static SRL_Surface sprite[SPRITE_NUM];
static Canvas::Pixel titleSprite[SPRITE_NUM][20 * 20];
static const char *spriteFile[SPRITE_NUM] = {
    "TITLEN.TGA",
    "TITLEO.TGA",
    "TITLEI.TGA",
    "TITLEZ.TGA",
    "TITLE2.TGA",
    "TITLES.TGA",
    "TITLEA.TGA",
};

/** @brief Uploads sprite pixels to an RGB555 texture and returns the texture index. */
static int32_t loadSpriteTextureRGB555(SRL::Bitmap::BitmapInfo &info, const uint8_t *srcPixels)
{
  if (srcPixels == nullptr || info.Width == 0 || info.Height == 0)
  {
    return -1;
  }

  int32_t textureIndex = SRL::VDP1::TryAllocateTexture(
      info.Width,
      info.Height,
      SRL::CRAM::TextureColorMode::RGB555,
      0);
  if (textureIndex < 0)
  {
    return -1;
  }

  uint16_t *dstPixels = (uint16_t *)SRL::VDP1::Textures[textureIndex].GetData();
  if (dstPixels == nullptr)
  {
    return -1;
  }

  const uint32_t pixelCount = (uint32_t)info.Width * (uint32_t)info.Height;

  if (info.Palette != nullptr && info.Palette->Colors != nullptr)
  {
    for (uint32_t p = 0; p < pixelCount; p++)
    {
      uint8_t idx = 0;
      if (info.ColorMode == SRL::CRAM::TextureColorMode::Paletted16)
      {
        const uint8_t packed = srcPixels[p >> 1];
        idx = ((p & 1u) == 0u) ? (uint8_t)((packed >> 4) & 0x0f) : (uint8_t)(packed & 0x0f);
      }
      else
      {
        idx = srcPixels[p];
      }

      if (idx >= info.Palette->Count)
      {
        dstPixels[p] = 0;
      }
      else
      {
        dstPixels[p] = (uint16_t)info.Palette->Colors[idx];
      }
    }
  }
  else
  {
    const uint16_t *srcRgb = (const uint16_t *)srcPixels;
    for (uint32_t p = 0; p < pixelCount; p++)
    {
      dstPixels[p] = srcRgb[p];
    }
  }

  return textureIndex;
}

/** @brief Queues a line draw command for later hardware submission. */
static void queueHardwareLineCommand(int x1, int y1, int x2, int y2, Canvas::Pixel lineColor)
{
  if (pendingLineCommandCount >= MAX_PENDING_LINE_COMMANDS)
  {
    gScreenVdpPerfStats.vdp1SubmitFailures++;
    return;
  }

  pendingLineCommands[pendingLineCommandCount].x1 = (int16_t)x1;
  pendingLineCommands[pendingLineCommandCount].y1 = (int16_t)y1;
  pendingLineCommands[pendingLineCommandCount].x2 = (int16_t)x2;
  pendingLineCommands[pendingLineCommandCount].y2 = (int16_t)y2;
  pendingLineCommands[pendingLineCommandCount].color = lineColor;
  pendingLineCommandCount++;
  gScreenVdpPerfStats.lineCommandsSubmitted++;
}

/** @brief Flushes queued line commands to the hardware renderer. */
static void flushHardwareLineCommands()
{
  const int16_t lineSort = 500;

  for (int i = 0; i < pendingLineCommandCount; i++)
  {
    const PendingLineCommand &line = pendingLineCommands[i];

    if (!SRL::Scene2D::DrawLine(
        playfieldToScene(Fxp::Convert(line.x1), Fxp::Convert(line.y1)),
        playfieldToScene(Fxp::Convert(line.x2), Fxp::Convert(line.y2)),
        color[line.color],
        Fxp::Convert(lineSort)))
    {
      gScreenVdpPerfStats.vdp1SubmitFailures++;
    }
  }

  pendingLineCommandCount = 0;
}



/** @brief Draws a polygon with both windings so it remains visible from either side. */
static inline void drawHardwarePolygonDoubleSided(SRL::Math::Types::Vector2D points[4],
                                                  const bool fill,
                                                  const SRL::Types::HighColor &polyColor,
                                                  const SRL::Math::Types::Fxp sort)
{
  SRL::Math::Types::Vector2D reversePoints[4] = {
      points[0],
      points[3],
      points[2],
      points[1]};

  gScreenVdpPerfStats.polygonsSubmitted += 2;
  if (!SRL::Scene2D::DrawPolygon(points, fill, polyColor, sort))
  {
    gScreenVdpPerfStats.vdp1SubmitFailures++;
  }
  if (!SRL::Scene2D::DrawPolygon(reversePoints, fill, polyColor, sort))
  {
    gScreenVdpPerfStats.vdp1SubmitFailures++;
  }
}

/** @brief Draws a thick line using layered quads for hardware rendering. */
static bool drawHardwareThickLine(int x1, int y1, int x2, int y2, int width,
                                  Canvas::Pixel fillColor, Canvas::Pixel borderColor, int16_t sort)
{
  if (width <= 0)
  {
    return false;
  }

  const Fxp dx = Fxp::Convert(x2 - x1);
  const Fxp dy = Fxp::Convert(y2 - y1);
  const Fxp len = (dx * dx + dy * dy).Sqrt();
  if (len <= Fxp::Convert(0.0001f))
  {
    return false;
  }

  const Fxp nx = -dy / len;
  const Fxp ny = dx / len;

  const Fxp outerHalf = Fxp::Convert(width) * 0.5f;
  const Fxp innerHalf = outerHalf - 1.0f;

  const Fxp sx1 = Fxp::Convert(x1);
  const Fxp sy1 = Fxp::Convert(y1);
  const Fxp sx2 = Fxp::Convert(x2);
  const Fxp sy2 = Fxp::Convert(y2);

  SRL::Math::Types::Vector2D outerRect[4] = {
      playfieldToScene(sx1 + (nx * outerHalf), sy1 + (ny * outerHalf)),
      playfieldToScene(sx2 + (nx * outerHalf), sy2 + (ny * outerHalf)),
      playfieldToScene(sx2 - (nx * outerHalf), sy2 - (ny * outerHalf)),
      playfieldToScene(sx1 - (nx * outerHalf), sy1 - (ny * outerHalf))};
  drawHardwarePolygonDoubleSided(outerRect, true, color[borderColor], Fxp::Convert(sort));

  if (innerHalf > Fxp::Convert(0))
  {
    SRL::Math::Types::Vector2D innerRect[4] = {
        playfieldToScene(sx1 + (nx * innerHalf), sy1 + (ny * innerHalf)),
        playfieldToScene(sx2 + (nx * innerHalf), sy2 + (ny * innerHalf)),
        playfieldToScene(sx2 - (nx * innerHalf), sy2 - (ny * innerHalf)),
        playfieldToScene(sx1 - (nx * innerHalf), sy1 - (ny * innerHalf))};
    drawHardwarePolygonDoubleSided(innerRect, true, color[fillColor], Fxp::Convert(sort));
  }

  return true;
}

/** @brief Uploads one dirty panel region to the panel layer. */
static void uploadPanelBitmapRegion(const Canvas::Pixel *src, const SDL_Rect &dirtyRect, int dstX)
{
  if (panelLayerVram == nullptr || src == nullptr)
  {
    return;
  }

  int srcX = dirtyRect.x;
  int srcY = dirtyRect.y;
  int copyW = dirtyRect.w;
  int copyH = dirtyRect.h;

  if (copyW <= 0 || copyH <= 0)
  {
    return;
  }

  if (srcX < 0)
  {
    copyW += srcX;
    srcX = 0;
  }
  if (srcY < 0)
  {
    copyH += srcY;
    srcY = 0;
  }

  if (srcX >= PANEL_WIDTH || srcY >= PANEL_HEIGHT)
  {
    return;
  }

  if (srcX + copyW > PANEL_WIDTH)
  {
    copyW = PANEL_WIDTH - srcX;
  }
  if (srcY + copyH > PANEL_HEIGHT)
  {
    copyH = PANEL_HEIGHT - srcY;
  }

  if (copyW <= 0 || copyH <= 0)
  {
    return;
  }

  int dstStartX = dstX + srcX;
  if (dstStartX < 0 || dstStartX >= PANEL_LAYER_WIDTH)
  {
    return;
  }
  if (dstStartX + copyW > PANEL_LAYER_WIDTH)
  {
    copyW = PANEL_LAYER_WIDTH - dstStartX;
  }

  if (copyW <= 0)
  {
    return;
  }

  const uint8_t *srcRow = src + srcX + (srcY * PANEL_WIDTH);
  uint8_t *dstRow = (uint8_t *)panelLayerVram + dstStartX + (srcY * PANEL_LAYER_WIDTH);
  const uint32_t copyBytes = (uint32_t)copyW * (uint32_t)copyH;
  const uint32_t uploadStartUs = SDL_GetProfileMicros();

  for (int row = 0; row < copyH; row++)
  {
    slDMACopy((void *)srcRow, dstRow, copyW);
    srcRow += PANEL_WIDTH;
    dstRow += PANEL_LAYER_WIDTH;
  }
  slDMAWait();

  gScreenVdpPerfStats.panelUploadUs += SDL_GetProfileMicros() - uploadStartUs;
  gScreenVdpPerfStats.panelUploadBytes += copyBytes;
}

// SCU DMA channel 0 copies buf to the playfield layer in the background (SGL's vblank
// code uses channels 1 and 2). The CPU copy cost ~5 ms a frame, so it ran every other
// frame. Indirect mode: one table entry per row, as the layer rows are 512 bytes apart
// (in tate the VDP1 texture's rows are contiguous: same table, other row spacing).
struct ScuDmaRow
{
  uint32_t count;
  uint32_t dst;
  uint32_t src; // bit 31 ends the table
};
// Aligned to its size rounded up to a power of two, the safe placement for SCU indirect tables.
alignas(4096) static ScuDmaRow sPlayfieldDmaTable[LAYER_HEIGHT];
static_assert(sizeof(sPlayfieldDmaTable) <= 4096, "the DMA table must fit its alignment");
static bool sPlayfieldDmaQueued = false; ///< flipScreen(): buf holds a frame to copy

static volatile uint32_t *const kScuDma0 = reinterpret_cast<volatile uint32_t *>(0x25FE0000);
static volatile uint32_t *const kScuDmaStatus = reinterpret_cast<volatile uint32_t *>(0x25FE007C);
static constexpr uint32_t kScuDma0Busy = 0x10030u; // what SGL's DMA_ScuMemCopy waits on

/** @brief Waits until the playfield copy has read all of buf (either CPU). */
static void waitPlayfieldDma()
{
  while ((*kScuDmaStatus & kScuDma0Busy) != 0u)
  {
  }
}

/** @brief Starts copying buf to dst (B-bus VRAM), whose rows are rowBytes apart. */
static void startBufDma(const uint32_t dst, const uint32_t rowBytes)
{
  waitPlayfieldDma();

  const uint32_t src = reinterpret_cast<uint32_t>(buf);
  for (int y = 0; y < LAYER_HEIGHT; y++)
  {
    sPlayfieldDmaTable[y].count = LAYER_WIDTH;
    sPlayfieldDmaTable[y].dst = dst + y * rowBytes;
    sPlayfieldDmaTable[y].src = src + y * LAYER_WIDTH;
  }
  sPlayfieldDmaTable[LAYER_HEIGHT - 1].src |= 0x80000000u;

  // Registers as SGL's DMA_ScuMemCopy sets them: read +4, write +2 (B-bus), start now.
  kScuDma0[4] = 0u;                                                      // D0EN
  kScuDma0[1] = reinterpret_cast<uint32_t>(sPlayfieldDmaTable);          // D0W: table
  kScuDma0[3] = 0x101u;                                                  // D0AD
  kScuDma0[5] = 0x01000007u;                                             // D0MD: indirect
  kScuDma0[4] = 0x101u;                                                  // D0EN: go
  gScreenVdpPerfStats.playfieldUploadBytes += LAYER_WIDTH * LAYER_HEIGHT;
}

/** @brief Starts copying the frame in buf to the playfield layer, if flipScreen() queued one. */
static void startPlayfieldDma()
{
  if (!sPlayfieldDmaQueued || panelLayerVram == nullptr)
  {
    return;
  }
  sPlayfieldDmaQueued = false;
  startBufDma(reinterpret_cast<uint32_t>(panelLayerVram) + PANEL_LAYER_PLAYFIELD_X, PANEL_LAYER_WIDTH);
}

/** @brief Refreshes the panel layers if they are marked dirty. */
static bool refreshPanelLayer()
{
  if (panelLayerVram == nullptr)
  {
    return false;
  }

  if (screenOrientation != SCREEN_NORMAL)
  {
    return false; // tate: the playfield and the panels are VDP1 sprites (see flipScreen())
  }

  if (!layer->dirty && !lpanel->dirty && !rpanel->dirty)
  {
    return false;
  }

  // The panels are uploaded every other frame: the score lags at most one frame.
  static uint8_t sPanelUploadParity = 0u;
  const bool panelFrame = ((sPanelUploadParity & 1u) != 0u);
  sPanelUploadParity++;

  bool uploaded = false;

  if (layer->dirty)
  {
    sPlayfieldDmaQueued = true; // copied by SCU DMA after the sync: see startPlayfieldDma()
    uploaded = true;
    SDL_ClearDirtyRect(layer);
  }

  if (lpanel->dirty)
  {
    if (panelFrame)
    {
      SDL_Rect dirtyRect;
      dirtyRect.x = lpanel->dirtyX1;
      dirtyRect.y = lpanel->dirtyY1;
      dirtyRect.w = lpanel->dirtyX2 - lpanel->dirtyX1;
      dirtyRect.h = lpanel->dirtyY2 - lpanel->dirtyY1;
      uploadPanelBitmapRegion(lpbuf, dirtyRect, 0);
      uploaded = true;
      SDL_ClearDirtyRect(lpanel);
    }
  }

  if (rpanel->dirty)
  {
    if (panelFrame)
    {
      SDL_Rect dirtyRect;
      dirtyRect.x = rpanel->dirtyX1;
      dirtyRect.y = rpanel->dirtyY1;
      dirtyRect.w = rpanel->dirtyX2 - rpanel->dirtyX1;
      dirtyRect.h = rpanel->dirtyY2 - rpanel->dirtyY1;
      uploadPanelBitmapRegion(rpbuf, dirtyRect, PANEL_LAYER_RIGHT_X);
      uploaded = true;
      SDL_ClearDirtyRect(rpanel);
    }
  }

  return uploaded;
}

/** @brief Initialises the panel layer for the selected palette bank. */
/** Panel buffers get 15 spare bytes so they can start on a 16-byte boundary. */
static constexpr std::size_t kPanelAllocSize = PANEL_WIDTH * PANEL_HEIGHT + 15;

/** @brief Rounds a panel buffer up to 16 bytes: the row DMA in uploadPanelBitmapRegion()
 *  is faster from aligned rows (4.5 vs 5.3 ms per panel on hardware). Never freed. */
static Canvas::Pixel *alignPanelBuffer(Canvas::Pixel *raw)
{
  return raw ? reinterpret_cast<Canvas::Pixel *>((reinterpret_cast<uintptr_t>(raw) + 15u) & ~uintptr_t(15u)) : nullptr;
}

static void initPanelLayer(const int16_t paletteBank)
{
  SRL::Bitmap::BitmapInfo panelInfo(PANEL_LAYER_WIDTH, PANEL_LAYER_HEIGHT);
  panelInfo.ColorMode = SRL::CRAM::TextureColorMode::Paletted256;
  Vector2D panelPosition(0.0, 0.0);

  panelLayerVram = SRL::VDP2::VRAM::Allocate(
      PANEL_LAYER_WIDTH * PANEL_LAYER_HEIGHT,
      32,
      SRL::VDP2::VramBank::A0,
      2);
  panelLayerVramSize = PANEL_LAYER_WIDTH * PANEL_LAYER_HEIGHT;
  if (panelLayerVram == nullptr)
  {
    SRL::Logger::LogFatal("[SCREEN] Failed to allocate VDP2 panel layer");
    SRL::System::Exit(1);
  }

  SRL::VDP2::NBG1::SetCellAddress(panelLayerVram, panelLayerVramSize);
  SRL::VDP2::NBG1::TilePalette = SRL::CRAM::Palette(SRL::CRAM::TextureColorMode::Paletted256, (uint16_t)paletteBank);
  SRL::VDP2::VRAM::Blank(panelLayerVram, panelLayerVramSize);
  SRL::VDP2::NBG1::Init(panelInfo);
  SRL::VDP2::NBG1::SetPosition(panelPosition);
  SRL::VDP2::NBG1::TransparentEnable();
  SRL::VDP2::NBG1::SetPriority(SRL::VDP2::Priority::Layer6);
  if (screenOrientation == SCREEN_NORMAL) // tate shows the panels as VDP1 sprites: see drawTatePanel()
  {
    SRL::VDP2::NBG1::ScrollEnable();
  }
}

Digital *gamepad = nullptr;

/** @brief Loads title sprites into VDP1 textures and cached software sprites. */
static void loadSprites()
{
  SRL::Logger::LogDebug("[SPRITE] Beginning sprite loading sequence");

  int i;
  char name[256];
  SRL::Bitmap::TGA *tga = nullptr;

  // Navigate to IMAGES directory on CD first
  SRL::Logger::LogInfo("[SPRITE_TRACE] ChangeDir root begin");
  SRL::Cd::ChangeDir((char *)nullptr);
  SRL::Logger::LogInfo("[SPRITE_TRACE] ChangeDir root end");
  SRL::Logger::LogInfo("[SPRITE_TRACE] ChangeDir IMAGES begin");
  SRL::Cd::ChangeDir("IMAGES");
  SRL::Logger::LogInfo("[SPRITE_TRACE] ChangeDir IMAGES end");
  SRL::Logger::LogDebug("[SPRITE] Successfully navigated to IMAGES directory");

  for (i = 0; i < SPRITE_NUM; i++)
  {
    char step[64];
    snprintf(step, sizeof(step), "Loading sprite %d/%d", i + 1, SPRITE_NUM);
    updateLoadingProgress(step, LOAD_PERCENT(LOAD_SPRITES, LOAD_SOUND, i + 1, SPRITE_NUM));

    SRL::Logger::LogTrace("[SPRITE] Loading sprite %d: %s", i, spriteFile[i]);

    // Load TGA file directly from IMAGES directory (already changed via ChangeDir above)
    strcpy(name, spriteFile[i]);

    // Load TGA file using SRL bitmap loader
    SRL::Logger::LogInfo("[SPRITE_TRACE] TGA load begin sprite=%d file=%s", i, name);
    tga = createBitmapTga(name);
    SRL::Logger::LogInfo("[SPRITE_TRACE] TGA load end sprite=%d tga=%p", i, (void*)tga);

    if (tga == nullptr || tga->GetData() == nullptr)
    {
      SRL::Logger::LogFatal("Failed to load TGA sprite: %s", name);
      SRL::System::Exit(1);
    }

    // Get bitmap info to check if loaded successfully
    SRL::Bitmap::BitmapInfo info = tga->GetInfo();

    if (info.Width == 0 || tga->GetData() == nullptr)
    {
      SRL::Logger::LogFatal("Unable to load TGA sprite: %s", spriteFile[i]);
      SRL::System::Exit(1);
    }

    int32_t textureIndex = -1;

    // Always convert title TGAs to RGB555 so each image keeps its own palette colors.
    SRL::Logger::LogInfo("[SPRITE_TRACE] texture upload begin sprite=%d w=%d h=%d", i, info.Width, info.Height);
    textureIndex = loadSpriteTextureRGB555(info, (const uint8_t *)tga->GetData());
    SRL::Logger::LogInfo("[SPRITE_TRACE] texture upload end sprite=%d idx=%d", i, textureIndex);

    if (textureIndex < 0)
    {
      SRL::Logger::LogFatal("textureIndex(%d) not loaded", textureIndex);
      SRL::Logger::LogFatal("Texture count =%d", SRL::VDP1::GetTextureCount());
      SRL::Logger::LogFatal("Available memory =%u", SRL::VDP1::GetAvailableMemory());
      SRL::System::Exit(1);
    }

    // Cache a GP32-compatible 20x20 software sprite before releasing TGA data.
    const uint8_t *srcPixels = reinterpret_cast<const uint8_t *>(tga->GetData());
    if (srcPixels != nullptr && info.Width >= 40 && info.Height >= 40)
    {
      for (int sy = 0; sy < 20; sy++)
      {
        for (int sx = 0; sx < 20; sx++)
        {
          const int srcX = sx * 2;
          const int srcY = sy * 2;
          titleSprite[i][sy * 20 + sx] = srcPixels[srcY * info.Width + srcX];
        }
      }
    }
    else
    {
      memset(titleSprite[i], 0, sizeof(titleSprite[i]));
    }

    sprite[i] = SRL_Surface(textureIndex, info.Width, info.Height);
    SRL::Logger::LogTrace("[SPRITE] SDL surface created for sprite %d", i);

    destroyBitmapTga(tga);

    SRL::Logger::LogDebug("[SPRITE] Sprite %d loaded successfully", i);
  }

  color[0].Red = color[0].Green = color[0].Blue = 31;
  SDL_SetColors(video, color, 0, 1);

  SRL::Logger::LogDebug("[SPRITE] Sprite loading complete: %d sprites loaded", SPRITE_NUM);
}

void drawSprite(const uint8_t n, const int16_t x, const int16_t y)
{
  if (n >= SPRITE_NUM)
  {
    return;
  }

  // Software fallback only if texture allocation failed.
  if (sprite[n].textureIndex < 0)
  {
    for (int sy = 0; sy < 20; sy++)
    {
      const int dstY = y + sy;
      if (dstY < 0 || dstY >= LAYER_HEIGHT)
      {
        continue;
      }

      for (int sx = 0; sx < 20; sx++)
      {
        const int dstX = x + sx;
        if (dstX < 0 || dstX >= LAYER_WIDTH)
        {
          continue;
        }

        const Canvas::Pixel pixel = titleSprite[n][sy * 20 + sx];
        if (pixel != 0)
        {
          buf[dstY * pitch + dstX] = pixel;
        }
      }
    }

    SDL_SetSurfaceDirty(layer);
    return;
  }

    const int32_t previousEndCode = SRL::Scene2D::GetEffect(SRL::Scene2D::SpriteEffect::EnableECD);
    SRL::Scene2D::SetEffect(SRL::Scene2D::SpriteEffect::EnableECD, 0);

  // Draw directly from the loaded 40x40 title texture, shown 20x20 on the playfield.
  Vector2D corners[4];
  playfieldRectToScene(x, y, 20, 20, corners);
  const Vector3D pos(Fxp::Convert(layerRect.x + x - (SCREEN_WIDTH / 2)), Fxp::Convert(layerRect.y + y - (SCREEN_HEIGHT / 2)), 100.0);
  if (!(screenOrientation != SCREEN_NORMAL
            ? SRL::Scene2D::DrawSprite((uint16_t)sprite[n].textureIndex, corners, Fxp(100.0))
            : SRL::Scene2D::DrawSprite(
                  (uint16_t)sprite[n].textureIndex,
                  pos,
                  Angle::Zero(),
                  Vector2D(0.5, 0.5),
                  SRL::Scene2D::ZoomPoint::UpperLeft)))
  {
    gScreenVdpPerfStats.vdp1SubmitFailures++;
  }

    SRL::Scene2D::SetEffect(SRL::Scene2D::SpriteEffect::EnableECD, previousEndCode == 1 ? 1 : 0);
}

/** @brief Initialises SDL-backed screen resources and sprite assets. */
void initSDL()
{
  // Initialize SDL timing wrappers so SDL_GetTicks()/profiling APIs advance in-game.
  SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK);

  videoSurface = SRL_Surface(-1, SCREEN_WIDTH, SCREEN_HEIGHT);
  layerSurface = SRL_Surface(-1, LAYER_WIDTH, LAYER_HEIGHT);
  lpanelSurface = SRL_Surface(-1, PANEL_WIDTH, PANEL_HEIGHT);
  rpanelSurface = SRL_Surface(-1, PANEL_WIDTH, PANEL_HEIGHT);

  video = &videoSurface;
  layer = &layerSurface;
  lpanel = &lpanelSurface;
  rpanel = &rpanelSurface;

  // Allocate frame buffers: l1buf/l2buf from LWRAM; buf from static HWRAM BSS array.
  // gBufStorage[] lives in BSS before __heap_start so memset cannot corrupt TLSF metadata.
  const size_t lwrFreeBefore = SRL::Memory::LowWorkRam::GetFreeSpace();
  const size_t hwrFreeBefore = SRL::Memory::HighWorkRam::GetFreeSpace();
  SRL::Logger::LogInfo("[SCREEN] LWRAM free before frame buffers: %lu  HWRAM free: %lu",
                       (unsigned long)lwrFreeBefore, (unsigned long)hwrFreeBefore);

#if NOIZ2SA_ENABLE_SMOKE
  // The slave reads and writes the whole trail layer every frame (see fadeTrailIntoBuf).
  l1buf = allocateHighWorkRamItems<Canvas::Pixel>(lyrSize);
  if (!l1buf) l1buf = allocateLowWorkRamItems<Canvas::Pixel>(lyrSize);
#else
  l1buf = allocateLowWorkRamItems<Canvas::Pixel>(lyrSize); // unused without smoke
#endif
  l2buf = allocateLowWorkRamItems<Canvas::Pixel>(lyrSize);
  buf   = gBufStorage;   // static HWRAM BSS array — never touches TLSF pool
  lpbuf = alignPanelBuffer(allocateLowWorkRamItems<Canvas::Pixel>(kPanelAllocSize));
  rpbuf = alignPanelBuffer(allocateLowWorkRamItems<Canvas::Pixel>(kPanelAllocSize));
  if (!l1buf || !l2buf || !buf || !lpbuf || !rpbuf)
  {
    SRL::Logger::LogWarning(
        "[SCREEN] LWRAM alloc fallback: l1=%p l2=%p b=%p lp=%p rp=%p freeAfter=%lu",
        l1buf,
        l2buf,
        buf,
        lpbuf,
        rpbuf,
        (unsigned long)SRL::Memory::LowWorkRam::GetFreeSpace());

    if (!l1buf) l1buf = allocateHighWorkRamItems<Canvas::Pixel>(lyrSize);
    if (!l2buf) l2buf = allocateHighWorkRamItems<Canvas::Pixel>(lyrSize);
    // buf always set to gBufStorage — no fallback needed
    if (!lpbuf) lpbuf = alignPanelBuffer(allocateHighWorkRamItems<Canvas::Pixel>(kPanelAllocSize));
    if (!rpbuf) rpbuf = alignPanelBuffer(allocateHighWorkRamItems<Canvas::Pixel>(kPanelAllocSize));
  }

  if (!l1buf || !l2buf || !buf || !lpbuf || !rpbuf)
  {
    SRL::Logger::LogFatal("[SCREEN] Failed to allocate frame buffers (LWRAM+HWRAM)");
    SRL::System::Exit(1);
  }

  {
    const bool bufHwram = ((uintptr_t)buf & 0xFF000000u) == 0x06000000u;
    SRL::Logger::LogInfo("[SCREEN] buf=%p %s  HWRAM free after: %lu",
                         buf,
                         bufHwram ? "HWRAM-32bit" : "LWRAM-fallback",
                         (unsigned long)SRL::Memory::HighWorkRam::GetFreeSpace());
  }

  memset(l1buf, 0, lyrSize);
  memset(l2buf, 0, lyrSize);
  memset(buf,   0, lyrSize);
  memset(lpbuf, 0, PANEL_WIDTH * PANEL_HEIGHT);
  memset(rpbuf, 0, PANEL_WIDTH * PANEL_HEIGHT);

  // Bind SDL surface wrappers to software pixel buffers for SDL_BlitSurface uploads.
  layer->pixels = buf;
  lpanel->pixels = lpbuf;
  rpanel->pixels = rpbuf;
  video->pixels = nullptr;
  // Keep software surfaces paletted so VRAM uploads can use DMA directly.
  layer->preferRGB555 = false;
  lpanel->preferRGB555 = false;
  rpanel->preferRGB555 = false;
  SDL_SetSurfaceDirty(layer);
  SDL_SetSurfaceDirty(lpanel);
  SDL_SetSurfaceDirty(rpanel);

  layerRect.x = (SCREEN_WIDTH - LAYER_WIDTH) / 2;
  layerRect.y = (SCREEN_HEIGHT - LAYER_HEIGHT) / 2;
  layerRect.w = LAYER_WIDTH;
  layerRect.h = LAYER_HEIGHT;
  layerClearRect.x = layerClearRect.y = 0;
  layerClearRect.w = LAYER_WIDTH;
  layerClearRect.h = LAYER_HEIGHT;
  lpanelRect.x = 0;
  lpanelRect.y = (SCREEN_HEIGHT - PANEL_HEIGHT) / 2;
  rpanelRect.x = SCREEN_WIDTH - PANEL_WIDTH;
  rpanelRect.y = (SCREEN_HEIGHT - PANEL_HEIGHT) / 2;
  lpanelRect.w = rpanelRect.w = PANEL_WIDTH;
  lpanelRect.h = rpanelRect.h = PANEL_HEIGHT;
  panelClearRect.x = panelClearRect.y = 0;
  panelClearRect.w = PANEL_WIDTH;
  panelClearRect.h = PANEL_HEIGHT;

  const int32_t mainPaletteBank = Palette::initPalette();
  SDL_SetBlitPaletteBank((int16_t)mainPaletteBank);
  SRL::Logger::LogInfo("[INIT_TRACE] initSDL: palette done");

  // The software gameplay layer and title sprites are drawn through VDP1.
  // Raise the default RGB sprite bank above NBG0 so center-layer UI is not hidden by the background.
  SRL::VDP2::SpriteLayer::SetPriority(SRL::VDP2::Priority::Layer7);
  SRL::Logger::LogInfo("[INIT_TRACE] initSDL: SpriteLayer priority set");

  initPanelLayer((int16_t)mainPaletteBank);
  SRL::Logger::LogInfo("[INIT_TRACE] initSDL: initPanelLayer done");
  clearLPanel();
  SRL::Logger::LogInfo("[INIT_TRACE] initSDL: clearLPanel done");
  clearRPanel();
  SRL::Logger::LogInfo("[INIT_TRACE] initSDL: clearRPanel done");
  refreshPanelLayer();
  SRL::Logger::LogInfo("[INIT_TRACE] initSDL: panels/smoke done");

#if HW_DEBUG || NOIZ2SA_EMBED_BULLETML
  // NOIZ2SA_EMBED_BULLETML also covers title-sprite loading here, despite
  // its name: both are CD-backed reads that can't work on this rig's
  // disc-less test setup, so "no real CD" is what actually gates this.
  SRL::Logger::LogInfo("[HW_DEBUG] Skipping CD-backed sprite loading");
#else
  loadSprites();
#endif
}

/** @brief Marks the entire playfield as dirty. */
void markPlayfieldDirty()
{
  SDL_SetSurfaceDirty(layer);
}

/** @brief Marks a playfield rectangle as dirty. */
void markPlayfieldDirtyRect(int x, int y, int width, int height)
{
  SDL_MarkDirtyRect(layer, x, y, width, height);
}

/** @brief Draws a side panel turned like the playfield, at half size, at the top of the
 *  player's view at view x (see viewToScene()), over the playfield's edge: it looks as
 *  in normal mode, and only its digits cover the playfield. */
static void drawTatePanel(SRL_Surface *panel, int x)
{
  const Fxp left = Fxp::Convert(x);
  const Fxp right = left + Fxp::Convert(PANEL_WIDTH / 2);
  const Fxp top = Fxp::Convert(0);
  const Fxp bottom = Fxp::Convert(PANEL_HEIGHT / 2);
  const Vector2D corners[4] = {viewToScene(left, top), viewToScene(right, top), viewToScene(right, bottom), viewToScene(left, bottom)};
  SDL_Rect rect = {(int16_t)x, 0, PANEL_WIDTH / 2, PANEL_HEIGHT / 2};
  SDL_BlitSurface(panel, nullptr, video, &rect, corners, Fxp(100.0));
}

void setScreenOrientation(int orientation)
{
  screenOrientation = orientation;
  if (orientation == SCREEN_NORMAL)
    SRL::VDP2::NBG1::ScrollEnable();
  else
    SRL::VDP2::NBG1::ScrollDisable();
  // The layer that shows them changes: upload everything again.
  SDL_SetSurfaceDirty(layer);
  SDL_SetSurfaceDirty(lpanel);
  SDL_SetSurfaceDirty(rpanel);
  setBackgroundOrientation(orientation);
}

bool startBufCopy()
{
  if (panelLayerVram == nullptr || screenOrientation != SCREEN_NORMAL)
  {
    return false;
  }
  startBufDma(reinterpret_cast<uint32_t>(panelLayerVram) + PANEL_LAYER_PLAYFIELD_X, PANEL_LAYER_WIDTH);
  return true;
}

void waitBufCopy()
{
  waitPlayfieldDma();
}

/** @brief Presents the current frame to the display. */
void flipScreen()
{
  static uint32_t flipCounter = 0;

  const uint32_t panelStartUs = SDL_GetProfileMicros();
  const bool panelUploaded = refreshPanelLayer();
  const uint32_t timePanelUs = SDL_GetProfileMicros() - panelStartUs;
  (void)panelUploaded;
  (void)timePanelUs;

  uint32_t timeLayerUs = 0;
  if (screenOrientation != SCREEN_NORMAL)
  {
    // VDP1 can turn and enlarge a sprite, VDP2 cannot turn a layer: in tate the playfield
    // is uploaded as a VDP1 texture (when dirty) and drawn every frame, turned.
    const uint32_t blitStartUs = SDL_GetProfileMicros();
    if (layer->dirty && layer->textureIndex >= 0)
    {
      // By SCU DMA instead of SDL_BlitSurface()'s CPU copy; done by the end of this
      // function, as VDP1 draws from the texture after the sync.
      startBufDma(reinterpret_cast<uint32_t>(SRL::VDP1::Textures[layer->textureIndex].GetData()), LAYER_WIDTH);
      SDL_ClearDirtyRect(layer);
    }
    Vector2D corners[4];
    playfieldRectToScene(0, 0, LAYER_WIDTH, LAYER_HEIGHT, corners);
    SDL_BlitSurface(layer, nullptr, video, &layerRect, corners);
    timeLayerUs = SDL_GetProfileMicros() - blitStartUs;
    drawTatePanel(lpanel, 0);
    drawTatePanel(rpanel, SCREEN_HEIGHT - PANEL_WIDTH / 2);
  }
  else if (layer->dirty)
  {
    const uint32_t blitStartUs = SDL_GetProfileMicros();
    SDL_BlitSurface(layer, nullptr, video, &layerRect);
    timeLayerUs = SDL_GetProfileMicros() - blitStartUs;
  }
  (void)timeLayerUs;

  uint32_t timeHwLineUs = 0;
  if (pendingLineCommandCount > 0)
  {
    const uint32_t hwLineStartUs = SDL_GetProfileMicros();
    flushHardwareLineCommands();
    timeHwLineUs = SDL_GetProfileMicros() - hwLineStartUs;
  }

  const uint32_t flipPresentStartUs = SDL_GetProfileMicros();
  
  SDL_Flip(video);

  gScreenVdpPerfStats.flipPresentUs += SDL_GetProfileMicros() - flipPresentStartUs;
  gScreenVdpPerfStats.hwLineUs += timeHwLineUs;

  flipCounter++;
  waitPlayfieldDma(); // tate: the texture copy must be done before the sync
  // buf is cleared (or faded) for the next frame by the slave: see startPlayfieldPrep().
}

/** @brief Fades the trail layer (l1buf) one colorDfs step and copies it into buf: the
 *  light version of the original smokeScreen()/blendScreen() afterimage, without the
 *  smoke drift or the colorAlp blend. A word at a time; most of the layer is 0, which
 *  colorDfs keeps at 0. */
static void fadeTrailIntoBuf()
{
  uint32_t *trail = reinterpret_cast<uint32_t *>(l1buf);
  uint32_t *dst = reinterpret_cast<uint32_t *>(buf);
  for (int i = 0; i < lyrSize / 4; i++)
  {
    const uint32_t w = trail[i];
    if (w == 0u)
    {
      dst[i] = 0u;
      continue;
    }
    const uint32_t f = ((uint32_t)colorDfs[w >> 24] << 24) | ((uint32_t)colorDfs[(w >> 16) & 0xffu] << 16) |
                       ((uint32_t)colorDfs[(w >> 8) & 0xffu] << 8) | (uint32_t)colorDfs[w & 0xffu];
    trail[i] = f;
    dst[i] = f;
  }
}

/** @brief Gives buf its start-of-frame contents: the faded trails, or nothing. */
static void preparePlayfield()
{
  waitPlayfieldDma(); // the last frame is still being copied out of buf
#if NOIZ2SA_ENABLE_SMOKE
  fadeTrailIntoBuf();
#else
  memset(buf, 0, lyrSize);
#endif
}

static void (*sPlayfieldJobPrepare)() = nullptr; ///< master, before each dispatch (slave idle)
static void (*sPlayfieldJobRun)() = nullptr;     ///< slave, after preparePlayfield()

void setPlayfieldSlaveJob(void (*prepareOnMaster)(), void (*runOnSlave)())
{
  sPlayfieldJobPrepare = prepareOnMaster;
  sPlayfieldJobRun = runOnSlave;
}

class PlayfieldPrepTask : public SlaveTask
{
protected:
  void Do() override
  {
    // SRL purges the slave cache only in DEBUG builds; the master rewrote l1buf and the
    // star boxes since the last run, so drop any stale cached copy first.
    purgeCpuCache();
    preparePlayfield();
    if (sPlayfieldJobRun != nullptr)
    {
      sPlayfieldJobRun();
    }
  }
};

static PlayfieldPrepTask sPlayfieldPrepTask;
static bool sPlayfieldPrepPending = false;

void startPlayfieldPrep()
{
  startPlayfieldDma(); // before the slave clears buf: it waits for the copy
  if (sPlayfieldPrepPending || buf == nullptr || l1buf == nullptr)
  {
    return;
  }
  if (sPlayfieldJobPrepare != nullptr)
  {
    sPlayfieldJobPrepare();
  }
  SRL::Slave::ExecuteOnSlave(sPlayfieldPrepTask);
  sPlayfieldPrepPending = true;
}

void waitPlayfieldPrep()
{
  if (!sPlayfieldPrepPending)
  {
    preparePlayfield(); // first frame, or no slave run since the last draw
    return;
  }
  sPlayfieldPrepPending = false;
  // Bounded so a slave that never answers costs a frame without trails, not a hang.
  for (uint32_t spin = 0; !sPlayfieldPrepTask.IsDone(); spin++)
  {
    if (spin > 4000000u)
    {
      memset(buf, 0, lyrSize);
      break;
    }
  }
  // The slave wrote buf and l1buf: drop this CPU's cached copies.
  purgeCpuCache();
}

void saveTrailLayer()
{
#if NOIZ2SA_ENABLE_SMOKE
  memcpy(l1buf, buf, lyrSize);
#endif
}

/** @brief Copies the latest screen VDP performance statistics. */
void consumeScreenVdpPerfStats(ScreenVdpPerfStats *outStats)
{
  if (outStats == nullptr)
  {
    gScreenVdpPerfStats = ScreenVdpPerfStats{};
    SDL_ResetBlitStats();
    return;
  }

  *outStats = gScreenVdpPerfStats;
  gScreenVdpPerfStats = ScreenVdpPerfStats{};

  SDL_GetBlitStats(nullptr, nullptr, nullptr, &outStats->vdp1BlitUploadUs, &outStats->vdp1BlitDrawUs);
  SDL_ResetBlitStats();
}

/** @brief Clears the main playfield buffer. */
void clearScreen()
{
  memset(buf, 0, LAYER_WIDTH * LAYER_HEIGHT);
  SDL_SetSurfaceDirty(layer);
}

/** @brief Clears the left panel buffer. */
void clearLPanel()
{
  memset(lpbuf, 0, PANEL_WIDTH * PANEL_HEIGHT);
  SDL_SetSurfaceDirty(lpanel);
}

/** @brief Clears the right panel buffer. */
void clearRPanel()
{
  memset(rpbuf, 0, PANEL_WIDTH * PANEL_HEIGHT);
  SDL_SetSurfaceDirty(rpanel);
}

/** @brief Draws the smoke transition effect. */
void smokeScreen()
{
  // The previous CPU decay pass was immediately cleared before drawing each frame.
  // Keep smoke disabled here and rely on hardware compositing plus palette fades instead.
}

/** @brief Fills count pixels. Box and line spans are mostly 2-8 pixels, where
 *  newlib memset's per-call setup cost more than the fill (profiled 2026-10-30:
 *  ~16% of a heavy frame, mostly from the 4x4 bonus boxes). */
static inline void fillSpan(Canvas::Pixel *dst, Canvas::Pixel color, int count)
{
  if (count > 8)
  {
    memset(dst, color, count);
    return;
  }
  switch (count)
  {
  case 8: dst[7] = color; [[fallthrough]];
  case 7: dst[6] = color; [[fallthrough]];
  case 6: dst[5] = color; [[fallthrough]];
  case 5: dst[4] = color; [[fallthrough]];
  case 4: dst[3] = color; [[fallthrough]];
  case 3: dst[2] = color; [[fallthrough]];
  case 2: dst[1] = color; [[fallthrough]];
  case 1: dst[0] = color; [[fallthrough]];
  default: break;
  }
}

/** @brief Draws a line into the supplied pixel buffer. */
void drawLine(int x1, int y1, int x2, int y2, Canvas::Pixel color, int width, Canvas::Pixel *buf)
{
  int lx, ly, ax, ay, x, y, ptr, i, j;
  int xMax, yMax;

  lx = absN(x2 - x1);
  ly = absN(y2 - y1);
  if (lx < ly)
  {
    x1 -= width >> 1;
    x2 -= width >> 1;
  }
  else
  {
    y1 -= width >> 1;
    y2 -= width >> 1;
  }
  xMax = LAYER_WIDTH - width - 1;
  yMax = LAYER_HEIGHT - width - 1;

  if (x1 < 0)
  {
    if (x2 < 0)
      return;
    y1 = (y1 - y2) * x2 / (x2 - x1) + y2;
    x1 = 0;
  }
  else if (x2 < 0)
  {
    y2 = (y2 - y1) * x1 / (x1 - x2) + y1;
    x2 = 0;
  }
  if (x1 > xMax)
  {
    if (x2 > xMax)
      return;
    y1 = (y1 - y2) * (x2 - xMax) / (x2 - x1) + y2;
    x1 = xMax;
  }
  else if (x2 > xMax)
  {
    y2 = (y2 - y1) * (x1 - xMax) / (x1 - x2) + y1;
    x2 = xMax;
  }
  if (y1 < 0)
  {
    if (y2 < 0)
      return;
    x1 = (x1 - x2) * y2 / (y2 - y1) + x2;
    y1 = 0;
  }
  else if (y2 < 0)
  {
    x2 = (x2 - x1) * y1 / (y1 - y2) + x1;
    y2 = 0;
  }
  if (y1 > yMax)
  {
    if (y2 > yMax)
      return;
    x1 = (x1 - x2) * (y2 - yMax) / (y2 - y1) + x2;
    y1 = yMax;
  }
  else if (y2 > yMax)
  {
    x2 = (x2 - x1) * (y1 - yMax) / (y1 - y2) + x1;
    y2 = yMax;
  }

  lx = abs(x2 - x1);
  ly = abs(y2 - y1);


  // Iter E: drawBulletsWake now passes ::buf instead of l1buf, so match both.
  // Iter F: also allow hardware lines in GAMEOVER state (wake drawing is equally expensive).
  if ((buf == l1buf || buf == ::buf) && (status == IN_GAME || status == GAMEOVER))
  {
    if (width == 1)
    {
      queueHardwareLineCommand(x1, y1, x2, y2, color);
      return;
    }
    else
    {
      drawHardwareThickLine(
          x1,
          y1,
          x2,
          y2,
          width,
          color,
          color,
          500);
      return;
    }
  }

  if (lx < ly)
  {
    if (ly == 0)
      ly++;
    ax = ((x2 - x1) << 8) / ly;
    ay = ((y2 - y1) >> 8) | 1;
    x = x1 << 8;
    y = y1;
    for (i = ly; i > 0; i--, x += ax, y += ay)
    {
      ptr = y * pitch + (x >> 8);
      for (j = width; j > 0; j--, ptr++)
      {
        buf[ptr] = color;
      }
    }
  }
  else
  {
    if (lx == 0)
      lx++;
    ay = ((y2 - y1) << 8) / lx;
    ax = ((x2 - x1) >> 8) | 1;
    x = x1;
    y = y1 << 8;
    for (i = lx; i > 0; i--, x += ax, y += ay)
    {
      ptr = (y >> 8) * pitch + x;
      for (j = width; j > 0; j--, ptr += pitch)
      {
        buf[ptr] = color;
      }
    }
  }
}

/** @brief Draws a box (border color2, inside color1) centred on x,y into a
 *  bufWidth x bufHeight buffer, clipped to it.
 *  @return false when the box was clipped away. */
static bool drawClippedBox(int x, int y, int width, int height,
                           Canvas::Pixel color1, Canvas::Pixel color2, Canvas::Pixel *buf,
                           int bufWidth, int bufHeight)
{
  int i;
  int ptr;

  x -= width >> 1;
  y -= height >> 1;
  if (x < 0) { width += x; x = 0; }
  if (x + width >= bufWidth) { width = bufWidth - x; }
  if (width <= 1) return false;
  if (y < 0) { height += y; y = 0; }
  if (y + height > bufHeight) { height = bufHeight - y; }
  if (height <= 1) return false;

  ptr = x + y * bufWidth;
  fillSpan(&(buf[ptr]), color2, width);
  y++;
  for (i = 0; i < height - 2; i++, y++)
  {
    ptr = x + y * bufWidth;
    buf[ptr] = color2; ptr++;
    fillSpan(&(buf[ptr]), color1, width - 2);
    ptr += width - 2;
    buf[ptr] = color2;
  }
  ptr = x + y * bufWidth;
  fillSpan(&(buf[ptr]), color2, width);
  return true;
}

/** @brief Draws a box into the playfield buffer. */
void drawBox(int x, int y, int width, int height,
             Canvas::Pixel color1, Canvas::Pixel color2, Canvas::Pixel *buf)
{
  if (drawClippedBox(x, y, width, height, color1, color2, buf, LAYER_WIDTH, LAYER_HEIGHT))
  {
    SDL_SetSurfaceDirty(layer);
  }
}

/** @brief Draws a box into a panel buffer (lpbuf or rpbuf). */
void drawBoxPanel(int x, int y, int width, int height,
                  Canvas::Pixel color1, Canvas::Pixel color2, Canvas::Pixel *buf)
{
  if (!drawClippedBox(x, y, width, height, color1, color2, buf, PANEL_WIDTH, PANEL_HEIGHT))
  {
    return;
  }
  if (buf == lpbuf)
  {
    SDL_SetSurfaceDirty(lpanel);
  }
  else if (buf == rpbuf)
  {
    SDL_SetSurfaceDirty(rpanel);
  }
}

// Draw the numbers.
/** @brief Draws an integer at the specified location. */
int drawNum(int n, int x, int y, int s, int c1, int c2)
{
  for (;;)
  {
    drawLetter(n % 10, x, y, s, 1, c1, c2, lpbuf);
    // y += (s*1.8f) / (Fxp)SCREEN_DIVISOR;
    y += s; // (s*480) >> 9;
    n /= 10;
    if (n <= 0)
      break;
  }
  return y;
}

/** @brief Draws an integer aligned to the right. */
int drawNumRight(int n, int x, int y, int s, int c1, int c2)
{
  int d, nd, drawn = 0;
  for (d = 100000000; d > 0; d /= 10)
  {
    nd = (int)(n / d);
    if (nd > 0 || drawn)
    {
      n -= d * nd;
      drawLetter(nd % 10, x, y, s, 3, c1, c2, rpbuf);
      y += ((Fxp::Convert(s) * 1.7f) / Fxp::Convert(SCREEN_DIVISOR)).As<int>();
      drawn = 1;
    }
  }
  if (!drawn)
  {
    drawLetter(0, x, y, s, 3, c1, c2, rpbuf);
    y += ((Fxp::Convert(s) * 1.7f) / Fxp::Convert(SCREEN_DIVISOR)).As<int>();
  }
  return y;
}

/** @brief Draws an integer on the playfield, its last digit at x, spaced as the title menu (its only user). */
int drawNumCenter(int n, int x, int y, int s, int c1, int c2)
{
  for (;;)
  {
    drawLetterBuf(n % 10, x, y, s, 2, c1, c2, buf, 0);
    x -= letterAdvance(s, true);
    n /= 10;
    if (n <= 0)
      break;
  }
  return y;
}

/** @brief Switches to the next colour theme (palette and background). */
void toggleColorTheme()
{
  setColorTheme((colorTheme + 1) % COLOR_THEME_COUNT);
}

/** @brief Switches to colour theme theme (palette and background). */
void setColorTheme(int theme)
{
  colorTheme = theme;
  initColorTable();
  // GetData() is the CRAM bank itself. Entry 0 is left alone: loadSprites() sets it.
  if (Palette::palette != nullptr)
  {
    SRL::Types::HighColor *cram = Palette::palette->GetData();
    for (int i = 1; i < 256; i++)
      cram[i] = color[i];
  }
  reloadBackgroundColors();
}

/** @brief Returns the current pad state bitmask. */
int getPadState()
{
#if HW_DEBUG
  return 0;
#else
  int pad = 0;

  if (gamepad && gamepad->IsConnected())
  {
    if (gamepad->IsHeld(SRL::Input::Digital::Button::Right))
      pad |= PAD_RIGHT;
    if (gamepad->IsHeld(SRL::Input::Digital::Button::Left))
      pad |= PAD_LEFT;
    if (gamepad->IsHeld(SRL::Input::Digital::Button::Down))
      pad |= PAD_DOWN;
    if (gamepad->IsHeld(SRL::Input::Digital::Button::Up))
      pad |= PAD_UP;
  }

  return pad;
#endif
}

int buttonReversed = 0;

/** @brief Returns the current button state bitmask. */
int getButtonState()
{
#if HW_DEBUG
  return 0;
#else
  int btn = 0;
  int fireBtn1 = 0, fireBtn2 = 0, slowBtn1 = 0, slowBtn2 = 0;
  if (gamepad && gamepad->IsConnected())
  {
    fireBtn1 = gamepad->IsHeld(Digital::Button::A);
    fireBtn2 = gamepad->IsHeld(Digital::Button::B);
    slowBtn1 = gamepad->IsHeld(Digital::Button::R);
    slowBtn2 = gamepad->IsHeld(Digital::Button::L);
  }
  if (fireBtn1 || fireBtn2)
  {
    if (!buttonReversed)
    {
      btn |= PAD_BUTTON1;
    }
    else
    {
      btn |= PAD_BUTTON2;
    }
  }
  if (slowBtn1 || slowBtn2)
  {
    if (!buttonReversed)
    {
      btn |= PAD_BUTTON2;
    }
    else
    {
      btn |= PAD_BUTTON1;
    }
  }
  return btn;
#endif
}
