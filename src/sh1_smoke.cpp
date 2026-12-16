/**
 * The SH-1 smoke's host side (see sh1_smoke.h). The CD-block command sequence follows
 * Sega-Saturn-CDblock-SH1-Demo's src/sh1-client (BSD 3-Clause, (c) 2026 LysergicWarp), whose
 * header documents the commands, the card firmware's AB/AC/AD and the module packages.
 */
#include <srl.hpp>
#include <srl_cd.hpp>
#include <srl_log.hpp>
#include "SDL.h"

#include "sh1_smoke.h"
#include "screen.h"
#include "clrtbl.h"
#include "degutil.h"
#include "frag.h"
#include "memory_factory.h"

// The CD block's host registers and data port, through the cache-through area.
#define CD_HIRQ (*(volatile uint16_t *)0x25890008UL)
#define CD_CR(n) (*(volatile uint16_t *)(0x25890018UL + 4 * (n)))
#define CD_DATA ((volatile uint32_t *)0x25818000UL)

static constexpr uint16_t kCmok = 0x0001, kDrdy = 0x0002, kEhst = 0x0080, kMped = 0x0800, kEfls = 0x0200;
static constexpr uint8_t kReject = 0xFF, kWait = 0x80;
static constexpr uint8_t kJobDone = 3, kJobFailed = 4;
static constexpr uint8_t kOpLoad = 1;
static constexpr uint8_t kProtocol = 4;     // the assembly firmware, with the module kit's services
static constexpr uint8_t kExtensionRevision = 0xB0; // 01's revision once the disc extension ran
static constexpr uint8_t kInput = 20;       // filter and partition of the draw list and the package
static constexpr uint8_t kOutput = 21;      // the module files the layer through this filter, or the
                                            // next: jobs alternate, so none files where a get reads

// The layer and the draw list sector: keep in step with sh1/smoke-module.c.
static constexpr int kSmokeW = LAYER_WIDTH / 2;
static constexpr int kSmokeH = LAYER_HEIGHT / 2;
static_assert(kSmokeW == 80 && kSmokeH == 120, "sh1/smoke-module.c is built for an 80x120 layer");
static constexpr int kSector = 2048;
static constexpr int kSmokeBytes = kSmokeW * kSmokeH;
static constexpr int kRowsASector = kSector / kSmokeW; // whole rows a sector, 2000 of its 2048 bytes
static constexpr int kOutSectors = (kSmokeH + kRowsASector - 1) / kRowsASector;
static constexpr int kInDx = 0, kInDy = kInDx + kSmokeW, kInCount = kInDy + kSmokeH;
static constexpr int kInBoxes = kInCount + 4, kBoxBytes = 5, kBoxMax = (kSector - kInBoxes) / kBoxBytes;

// Long waits, at boot: E0's disc check may take some seconds. Short ones, in play: the CD block
// answers a command in well under a millisecond, so one that takes 50 ms has failed.
static constexpr uint32_t kBootWaitMs = 25000;
static constexpr uint32_t kPlayWaitMs = 50;
// Jobs with no fragment before the layer is surely faded out (colorDfs fades in kColorRampSize).
static constexpr int kIdleJobs = 4 * kColorRampSize;

static uint16_t sAnswer[4];
static bool sActive = false;
static uint8_t sHandle = 0;
static uint16_t sJobId = 0;
static bool sJobOut = false;
static uint8_t sJobOutput = kOutput;   // the partition the job out files into
static int sIdle = kIdleJobs;          // jobs since the last fragment; the layer is empty from kIdleJobs
static bool sDriftFrame = false;
static uint8_t *sList = nullptr;       // the draw list sector, LWRAM
static uint32_t *sLayer = nullptr;     // the last layer got, LWRAM
static int8_t sDx[kSmokeW], sDy[kSmokeH];

// Written by the master before the prep, read by the slave (which purges its cache first).
static volatile bool sGetOpen = false;
static volatile bool sHaveLayer = false;

static bool waitFlags(uint16_t flags, uint32_t ms)
{
  const uint32_t start = SDL_GetTicks();
  while ((CD_HIRQ & flags) == 0)
  {
    if (SDL_GetTicks() - start > ms)
      return false;
  }
  return true;
}

static bool accepted()
{
  const uint8_t status = sAnswer[0] >> 8;
  return status != kReject && (status & kWait) == 0;
}

/** @brief One command and its answer; with wait, also its end flag. */
static bool command(uint16_t cr1, uint16_t cr2, uint16_t cr3, uint16_t cr4, uint16_t wait, uint32_t ms = kPlayWaitMs)
{
  CD_HIRQ = (uint16_t)~(kCmok | wait);
  CD_CR(0) = cr1;
  CD_CR(1) = cr2;
  CD_CR(2) = cr3;
  CD_CR(3) = cr4;
  if (!waitFlags(kCmok, ms))
    return false;
  for (int i = 0; i < 4; i++)
    sAnswer[i] = CD_CR(i);
  return wait == 0 || (accepted() && waitFlags(wait, ms));
}

/** @brief 06: ends the open transfer. True when it counted words longwords' worth. */
static bool endTransfer(uint32_t words)
{
  CD_HIRQ = (uint16_t)~(kCmok | kEhst);
  const bool ended = command(0x0600, 0, 0, 0, 0) && waitFlags(kEhst, kPlayWaitMs);
  CD_HIRQ = (uint16_t)~(kDrdy | kEhst);
  return ended && ((((uint32_t)sAnswer[0] & 0xFF) << 16) | sAnswer[1]) == words;
}

/** @brief 64 then 06: one sector from data through filter into its partition. */
static bool putSector(uint8_t filter, const void *data)
{
  if (!command(0x6400, 0, (uint16_t)(filter << 8), 1, kDrdy | kEhst) || (CD_HIRQ & kDrdy) == 0)
  {
    endTransfer(0);
    return false;
  }
  const uint32_t *src = static_cast<const uint32_t *>(data);
  for (int i = 0; i < kSector / 4; i++)
    *CD_DATA = src[i];
  return endTransfer(kSector / 2);
}

/** @brief AC: the job record, false when it is not job id's. */
static bool jobStatus(uint8_t *state, uint32_t *result)
{
  if (!command(0xAC00, 0, 0, 0, 0) || !accepted() || sAnswer[1] != sJobId)
    return false;
  *state = sAnswer[0] & 0xFF;
  *result = ((uint32_t)sAnswer[2] << 16) | sAnswer[3];
  return true;
}

static bool submit(uint8_t operation, uint32_t argument)
{
  sJobId++;
  CD_HIRQ = (uint16_t)~kMped; // an MPED from before belongs to another request
  return command((uint16_t)(0xAB00 | operation), sJobId, (uint16_t)(argument >> 16), (uint16_t)argument, 0) && accepted();
}

static void disable(const char *why)
{
  if (sActive)
    SRL::Logger::LogWarning("[SH1] smoke off: %s", why);
  sActive = false;
  sHaveLayer = false;
}

/** @brief The SH-1's drift of a row or column, the original's sctbl[(i * 8) & (DIV - 1)] / 128 at a
 *  quarter of its 320x480 layer: a whole pixel where the sine passes 1/2, else none. */
static int8_t drift(int i)
{
  const int s = sctbl[(i * 32) & (DIV - 1)];
  return (int8_t)((s >= 128) - (s <= -128));
}

/** @brief SMOKE.BIN, the module's package, padded to whole sectors in an LWRAM buffer. */
static uint8_t *readPackage(int *sectors)
{
  SRL::Cd::ChangeDir((char *)nullptr);
  SRL::Cd::File file("SMOKE.BIN");
  if (!file.Open())
    return nullptr;
  const int32_t size = file.Size.Bytes;
  *sectors = (size + kSector - 1) / kSector;
  uint8_t *package = allocateLowWorkRamItems<uint8_t>(*sectors * kSector);
  if (package != nullptr)
  {
    memset(package, 0, *sectors * kSector);
    if (file.LoadBytes(0, size, package) != size)
      package = nullptr; // shortcut: leaks a few KB of LWRAM on a bad disc read, at boot only
  }
  file.Close();
  return package;
}

/** @brief Whether colorDfs is the module's fade, v & 3 ? v - 1 : 0, for every colour a fragment
 *  can leave (ramp slot 0, entries 0..3, is never drawn). */
static bool fadeMatches()
{
  if (kColorRampSize != 4)
    return false;
  for (int v = 4; v < COLOR_SLOT_COUNT * kColorRampSize; v++)
  {
    if (colorDfs[v] != ((v & 3) ? v - 1 : 0))
      return false;
  }
  return true;
}

bool sh1SmokeStart()
{
  if (!fadeMatches())
  {
    SRL::Logger::LogWarning("[SH1] colorDfs is not the module's fade: no smoke");
    return false;
  }
  int sectors = 0;
  uint8_t *package = readPackage(&sectors);
  if (package == nullptr)
  {
    SRL::Logger::LogInfo("[SH1] no SMOKE.BIN: no smoke");
    return false;
  }

  // E0, the disc check again, so the disc's extension runs whatever was booted before, and after
  // GFS_Init's CD-block reset. Then 01 shows its revision and the card bit it sets.
  CD_HIRQ = (uint16_t)~kEfls;
  const bool checked = command(0xE000, 0, 0, 0, 0, kBootWaitMs) && (sAnswer[0] >> 8) != kReject &&
                       waitFlags(kEfls, kBootWaitMs);
  const bool extension = checked && command(0x0100, 0, 0, 0, 0) && accepted() &&
                         (sAnswer[3] & 0xFF) == kExtensionRevision && (sAnswer[1] & 0x0200) != 0;
  // 93 turns the firmware on, AD names it, 48 clears the selectors as GFS_Init leaves them.
  const bool on = extension && command(0x9300, 0x0001, 0, 0, kMped, kBootWaitMs) &&
                  command((uint16_t)(0xAD00 | kProtocol), 0, 0, 0, 0) && accepted() &&
                  sAnswer[2] == 0x444F && sAnswer[3] == 0x5345 && (sAnswer[0] & 0xFF) == kProtocol &&
                  command(0x48FC, 0, 0, 0, 0x0040 /* ESEL */);
  if (!on)
  {
    SRL::Logger::LogInfo("[SH1] no SH-1 firmware (E0 %d, extension %d): no smoke", checked, extension);
    return false;
  }

  // The load: the package put, AB operation 1, MPED at its end, then its sectors deleted.
  uint8_t state = 0;
  uint32_t result = 0;
  bool loaded = true;
  for (int i = 0; i < sectors && loaded; i++)
    loaded = putSector(kInput, package + i * kSector);
  loaded = loaded && submit(kOpLoad, (uint32_t)kInput << 24) && waitFlags(kMped, kBootWaitMs) &&
           jobStatus(&state, &result) && state == kJobDone;
  command(0x6200, 0, (uint16_t)(kInput << 8), 0xFFFF, kEhst);
  if (!loaded)
  {
    SRL::Logger::LogWarning("[SH1] module load failed (state %u result %08lx)", state, (unsigned long)result);
    return false;
  }
  sHandle = (uint8_t)result;

  sList = allocateLowWorkRamItems<uint8_t>(kSector);
  sLayer = allocateLowWorkRamItems<uint32_t>(kSmokeBytes / 4);
  if (sList == nullptr || sLayer == nullptr)
    return false;
  memset(sList, 0, kSector);
  for (int x = 0; x < kSmokeW; x++)
    sDx[x] = drift(x & ~3); // the module drifts 4 columns at a time
  for (int y = 0; y < kSmokeH; y++)
    sDy[y] = drift(y);

  sActive = true;
  SRL::Logger::LogInfo("[SH1] smoke on the SH-1, module handle %u", sHandle);
  return true;
}

/** @brief Puts the draw list and starts the next job, unless the smoke has faded out. */
static void submitNext()
{
  const int count = collectSmokeBoxes(sList + kInBoxes, kBoxMax, kSmokeW, kSmokeH);
  sIdle = (count > 0) ? 0 : sIdle + 1;
  if (sIdle >= kIdleJobs)
  {
    // Faded out: no job and no smoke until the next fragment.
    sHaveLayer = false;
    return;
  }

  // The drift every other job: a pixel a job would be twice the original's.
  sDriftFrame = !sDriftFrame;
  if (sDriftFrame)
  {
    memcpy(sList + kInDx, sDx, kSmokeW);
    memcpy(sList + kInDy, sDy, kSmokeH);
  }
  else
  {
    memset(sList + kInDx, 0, kSmokeW + kSmokeH);
  }
  sList[kInCount] = (uint8_t)(count >> 8);
  sList[kInCount + 1] = (uint8_t)count;

  sJobOutput = (sJobOutput == kOutput) ? kOutput + 1 : kOutput;
  if (!putSector(kInput, sList))
    return disable("put");
  if (!submit(sHandle, ((uint32_t)kInput << 8) | sJobOutput))
    return disable("AB");
  sJobOut = true;
}

void sh1SmokeBeginFrame()
{
  if (!sActive)
    return;

  // A job runs from one frame's sync to the next: its fragments are those just drawn, and its
  // layer shows the frame after, two frames behind them.
  uint8_t ready = 0;
  if (sJobOut)
  {
    uint8_t state;
    uint32_t result;
    if (!jobStatus(&state, &result))
      return disable("AC");
    if (state == kJobFailed)
      return disable("job failed");
    if (state != kJobDone)
      return; // the SH-1 is slower than this frame: the slave draws the last layer again
    sJobOut = false;
    ready = sJobOutput;
  }

  submitNext();

  // 63: the finished layer's sectors, deleted once the transfer ends. The slave reads them.
  if (ready != 0 && sActive)
  {
    if (!command(0x6300, 0, (uint16_t)(ready << 8), kOutSectors, kDrdy))
    {
      endTransfer(0);
      return disable("get");
    }
    sGetOpen = true;
  }
}

bool sh1SmokeFill(uint8_t *buf)
{
  if (sGetOpen)
  {
    uint32_t *dst = sLayer;
    for (int y = 0; y < kSmokeH; y += kRowsASector)
    {
      const int words = ((kSmokeH - y < kRowsASector) ? kSmokeH - y : kRowsASector) * kSmokeW / 4;
      for (int i = 0; i < words; i++)
        *dst++ = *CD_DATA;
      for (int i = words; i < kSector / 4; i++)
        (void)*CD_DATA;
    }
    sHaveLayer = true;
  }
  if (!sHaveLayer)
    return false;

  // Each smoke pixel becomes 2x2 playfield pixels, a longword of four in two longwords of eight.
  const uint32_t *src = sLayer;
  uint32_t *row = reinterpret_cast<uint32_t *>(buf);
  for (int y = 0; y < kSmokeH; y++, row += LAYER_WIDTH / 2)
  {
    uint32_t *row2 = row + LAYER_WIDTH / 4;
    for (int i = 0; i < kSmokeW / 4; i++)
    {
      const uint32_t w = *src++;
      const uint32_t a = w & 0xFF000000u, b = w & 0x00FF0000u, c = w & 0x0000FF00u, d = w & 0x000000FFu;
      const uint32_t hi = a | (a >> 8) | (b >> 8) | (b >> 16);
      const uint32_t lo = (c << 16) | (c << 8) | (d << 8) | d;
      row[2 * i] = row2[2 * i] = hi;
      row[2 * i + 1] = row2[2 * i + 1] = lo;
    }
  }
  return true;
}

void sh1SmokeEndTransfer()
{
  if (!sGetOpen)
    return;
  sGetOpen = false;
  if (!endTransfer(kOutSectors * kSector / 2))
    disable("06 after the get");
}

void sh1SmokeQuiesce()
{
  if (!sGetOpen)
    return;
  waitPlayfieldPrepIdle();
  sh1SmokeEndTransfer();
}
