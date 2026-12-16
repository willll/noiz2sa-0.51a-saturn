/*
 * $Id: noiz2sa.c,v 1.8 2003/02/12 13:55:13 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/**
 * Noiz2sa main routine.
 *
 * @version $Revision: 1.8 $
 */
#include "SDL.h"
#include <stdio.h>
#include <srl.hpp> // for malloc/free, atoi
#include <srl_memory.hpp>
#include <srl_timer.hpp>
#include <srl_log.hpp>    // for logging
#include <srl_system.hpp> // for exit

// Include Random class (must be AFTER SRL headers to avoid macro conflicts)
#include <impl/random.hpp>

#include "noiz2sa.h"
#include "screen.h"
#include "sh1_smoke.h"
#include "vector.h"
#include "rand.h"
#include "loading_anim.h"
#include "ship.h"
#include "shot.h"
#include "frag.h"
#include "bonus.h"
#include "foe_mtd.h"
#include "brgmng_mtd.h"
#include "background.h"
#include "degutil.h"
#include "soundmanager.h"
#include "attractmanager.h"
#include "gamepad.h"
#include "loading_screen.h"
#include "system_factory.h"
#include "bulletml_binary/bulletmlrunner.hpp"
#include "bulletml_binary/bulletml_runtime_alloc_policy.h"
#include "bulletml_runtime_factory.h"
#include "foecommand.h"
#include "frame_ticks.h"

static int noSound = 0;

#if defined(NOIZ2SA_BULLETML_STARTUP_ONLY_POLICY) && (NOIZ2SA_BULLETML_STARTUP_ONLY_POLICY != 0)
static constexpr bool kEnableGameplayStartupOnlyAllocationPolicy = true;
#else
static constexpr bool kEnableGameplayStartupOnlyAllocationPolicy = false;
#endif

/** @brief Applies the BulletML runtime allocation policy and logs the resulting state. */
static void applyBulletMlRuntimeAllocPolicy(bool enabled, const char* phase)
{
  setBulletMlStartupOnlyAllocationPolicy(enabled);
  const BulletMlRuntimeAllocPolicySnapshot snapshot = getBulletMlRuntimeAllocPolicySnapshot();
  SRL::Logger::LogInfo(
      "[BML-POLICY] phase=%s on=%d runner(startup_only=%d prealloc=%d) state(startup_only=%d prealloc=%d)",
      phase ? phase : "(null)",
      enabled ? 1 : 0,
      snapshot.runnerStartupOnly ? 1 : 0,
      snapshot.runnerStartupPreallocation ? 1 : 0,
      snapshot.stateStartupOnly ? 1 : 0,
      snapshot.stateStartupPreallocation ? 1 : 0);
}

// Gameplay must not touch the heap: BulletML takes everything from pools filled at boot
// and only falls back to the heap when a pool runs dry. These counters see every such
// fallback; tools/test_hardware_full.sh fails on the RUNTIME ALLOC line.
struct BulletMlHeapAllocs
{
  std::size_t objects, arrays, runnerObjects, runnerArrays;
  std::size_t total() const { return objects + arrays + runnerObjects + runnerArrays; }
};
static BulletMlHeapAllocs bulletMlHeapAllocCalls()
{
  BulletMlHeapAllocs a = {};
  std::size_t frees = 0;
  getBulletMlRuntimeObjectCallCounts(a.objects, frees);
  getBulletMlRuntimeArrayCallCounts(a.arrays, frees);
  const auto &runner = bulletml_runner_trace::stats();
  a.runnerObjects = runner.objectAllocCalls;
  a.runnerArrays = runner.arrayAllocCalls;
  return a;
}

static bool sAllocBaselineSet = false;
static BulletMlHeapAllocs sAllocBaseline = {};

/** @brief Snapshots the BulletML heap allocation count at the start of a game. */
static void captureAllocBaseline()
{
  sAllocBaseline = bulletMlHeapAllocCalls();
  sAllocBaselineSet = true;
  SRL::Logger::LogInfo("[ALLOC_STRESS] baseline captured bulletml_heap_allocs=%lu", (unsigned long)sAllocBaseline.total());
}

/** @brief Once per frame: reports BulletML heap allocations since the last check, by pool. */
static void checkRuntimeAllocs()
{
  if (!sAllocBaselineSet)
  {
    return;
  }
  const BulletMlHeapAllocs now = bulletMlHeapAllocCalls();
  if (now.total() != sAllocBaseline.total())
  {
    SRL::Logger::LogWarning("[ALLOC_STRESS] RUNTIME ALLOC DURING GAMEPLAY: +%lu (obj +%lu arr +%lu robj +%lu rarr +%lu) status=%d tick=%d",
                            (unsigned long)(now.total() - sAllocBaseline.total()),
                            (unsigned long)(now.objects - sAllocBaseline.objects),
                            (unsigned long)(now.arrays - sAllocBaseline.arrays),
                            (unsigned long)(now.runnerObjects - sAllocBaseline.runnerObjects),
                            (unsigned long)(now.runnerArrays - sAllocBaseline.runnerArrays), status, tick);
    sAllocBaseline = now;
  }
}

// Thin wrapper kept for compatibility with callers in other translation units
// (barragemanager.cc, screen.cpp).  All logic lives in LoadingScreen.
void updateLoadingProgress(const char *step, int percent)
{
  g_loadingScreen.Update(step, percent);
}

// Global random number generator (using SRL::Math namespace which is aliased to SaturnMath)
RandomGenerator *g_random = nullptr;

// Initialize and load preference.
/** @brief Performs one-time startup initialisation. */
static void initFirst()
{
  SRL::Logger::LogInfo("[INIT] First initialization starting");
  updateLoadingProgress("Loading preferences", LOAD_BARRAGES);

  loadPreference();
  updateLoadingProgress("Initializing random generator", LOAD_BARRAGES);

  // Initialize random number generator with the time and date
  uint32_t seed = timeSeed();
  g_random = createRandomGenerator(seed);
  updateLoadingProgress("Loading barrages", LOAD_BARRAGES);

  initBarragemanager();
  updateLoadingProgress("Loading attract manager", LOAD_TITLE);

  initAttractManager();
  updateLoadingProgress("Initialization complete", LOAD_TITLE);

  SRL::Logger::LogInfo("[INIT] First initialization complete");
}

// Quit and save preference.
/** @brief Runs shutdown cleanup and exits the program. */
void quitLast()
{
  SRL::Logger::LogInfo("[QUIT] Shutdown sequence starting");

  if (!noSound)
  {
    closeSound();
  }

  savePreference();

  closeBarragemanager();

  destroyRandomGenerator(g_random);
  closeGamepad();

  SRL::Logger::LogInfo("[QUIT] Shutdown sequence complete - Exiting");
  SRL::System::Exit(1);
}

int status;

struct StageParams {
  int seed;
  Fxp startLevel;
  Fxp levelInc;
};

static StageParams stagePrm[STAGE_NUM + ENDLESS_STAGE_NUM + 1] = {
    {13, 0.5f, 0.12f},
    {2, 1.8f, 0.15f},
    {3, 3.2f, 0.1f},
    {90, 6.0f, 0.3f},
    {5, 5.0f, 0.6f},
    {6, 10.0f, 0.6f},
    {7, 5.0f, 2.2f},
    {98, 12.0f, 1.5f},
    {9, 10.0f, 2.0f},
    {79, 21.0f, 1.5f},
    {-3, 5.0f, 0.7f},
    {-1, 10.0f, 1.2f},
    {-4, 15.0f, 1.8f},
    {-2, 16.0f, 1.8f},
    {0, -1.0f, 0.0f},
};

/** @brief Initialises title-stage data for the supplied stage index. */
void initTitleStage(int stg)
{
  initFoes();
  initBarrages(stagePrm[stg].seed, stagePrm[stg].startLevel, stagePrm[stg].levelInc);
}

/** @brief Initialises the title scene. */
void initTitle()
{
  SRL::Logger::LogInfo("[STATE] Entering TITLE screen");

  // Title/setup phases are allowed to perform runtime allocations.
  applyBulletMlRuntimeAllocPolicy(false, "TITLE_ENTER");

  // Start each title/game flow with BulletML fail-safe cleared.
  // This prevents a previous run's alloc latch from suppressing bullets forever.
  resetBulletMlAllocFailureState();

  int stg;
  status = TITLE;

  stg = initTitleAtr();

  initShip();
  initShots();
  initFrags();
  initBonuses();
  initBackground();

  setStageBackground(1);
  // Any of the game's tracks at random, not the one the title played last. Not g_random,
  // so the pick leaves the game's random sequence alone.
  static int lastTitleMusic = -1;
  int titleMusic = (int)(timeSeed() % (EXTRA_MUSIC_FIRST + EXTRA_MUSIC_NUM));
  if (titleMusic == lastTitleMusic)
    titleMusic = (titleMusic + 1) % (EXTRA_MUSIC_FIRST + EXTRA_MUSIC_NUM);
  lastTitleMusic = titleMusic;
  preloadChunksNow();
  playMusic(titleMusic);
  initTitleStage(stg);
  showScore();
  clearRPanel();

  SRL::Logger::LogInfo("[STATE] TITLE screen ready");
}

/** @brief Initialises a gameplay session for the supplied stage. */
void initGame(int stg)
{
  SRL::Logger::LogInfo("[STATE] Entering IN_GAME (stage %d)", stg);

  // Stage/gameplay setup can still allocate before the runtime policy lock is applied.
  applyBulletMlRuntimeAllocPolicy(false, "INGAME_SETUP_BEGIN");

  // Clear any previous BulletML alloc-failure latch before new gameplay init.
  resetBulletMlAllocFailureState();

  status = IN_GAME;

  // The title screen caps foe updates per tick; gameplay must run uncapped.
  setFoeBudgetLimit(0);

  initShip();
  initShots();
  initFoes();
  initFrags();
  initBonuses();
  initBackground();

  initBarrages(stagePrm[stg].seed, stagePrm[stg].startLevel, stagePrm[stg].levelInc);
  initGameState(stg);

  preloadChunksNow();
  if (stg < STAGE_NUM)
  {
    setStageBackground(stg % 5 + 1);
    int music = stg % 5 + 1;
    if (stg >= 5)
    {
      // Stages 6-10: one of the free tracks at random, not the one played last.
      static int lastExtra = -1;
      int pick = (int)(timeSeed() % EXTRA_MUSIC_NUM);
      if (pick == lastExtra)
        pick = (pick + 1) % EXTRA_MUSIC_NUM;
      lastExtra = pick;
      music = EXTRA_MUSIC_FIRST + pick;
    }
    playMusic(music);
  }
  else
  {
    if (!insane)
    {
      setStageBackground(0);
      playMusic(0);
    }
    else
    {
      setStageBackground(6);
      playMusic(6);
    }
  }

  // Off unless NOIZ2SA_BULLETML_STARTUP_ONLY_POLICY is set: from here BulletML may not allocate.
  applyBulletMlRuntimeAllocPolicy(kEnableGameplayStartupOnlyAllocationPolicy, "INGAME_READY");

  SRL::Logger::LogInfo("[STATE] IN_GAME (stage %d) ready - Starting gameplay", stg);
  captureAllocBaseline();
}

/** @brief Initialises the game-over scene. */
void initGameover()
{
#if HW_DEBUG
  if (status == IN_GAME)
  {
    SRL::Logger::LogWarning("[HW_DEBUG] Suppressed transition IN_GAME -> GAMEOVER in initGameover()");
    return;
  }
#endif
  SRL::Logger::LogInfo("[STATE] Entering GAMEOVER");

  status = GAMEOVER;
  initGameoverAtr();

  SRL::Logger::LogInfo("[STATE] GAMEOVER screen ready - Game Over!");
}

/** @brief Initialises the stage-clear scene. */
void initStageClear()
{
#if HW_DEBUG
  if (status == IN_GAME)
  {
    SRL::Logger::LogWarning("[HW_DEBUG] Suppressed transition IN_GAME -> STAGE_CLEAR in initStageClear()");
    return;
  }
#endif
  SRL::Logger::LogInfo("[STATE] Entering STAGE_CLEAR");

  status = STAGE_CLEAR;
  initStageClearAtr();

  SRL::Logger::LogInfo("[STATE] STAGE_CLEAR screen ready - Stage Completed!");
}

// Structure to hold move-phase subsystem timings (microseconds)
struct MovePhaseTimings {
  uint32_t titleMenu;
  uint32_t gameOver;
  uint32_t stageClear;
  uint32_t pause;
  uint32_t background;
  uint32_t addBullets;
  uint32_t shots;
  uint32_t ship;
  uint32_t foes;
  uint32_t frags;
  uint32_t bonuses;
};

struct DrawPhaseTimings {
  uint32_t waitPrep;
  uint32_t background;
  uint32_t bonuses;
  uint32_t foes;
  uint32_t bulletsWake;
  uint32_t frags;
  uint32_t trail;
  uint32_t shots;
  uint32_t ship;
  uint32_t bullets;
  uint32_t score;
  uint32_t clearRPanel;
  uint32_t title;
  uint32_t titleMenu;
  uint32_t gameover;
  uint32_t stageClear;
  uint32_t pause;
};

// Global accumulator for move-phase subsystem timings (reset every 60 frames)
static MovePhaseTimings gMovePhaseTimings{};
static uint32_t gMovePhaseFrameCount = 0;
static DrawPhaseTimings gDrawPhaseTimings{};
static uint32_t gDrawPhaseFrameCount = 0;

#if HW_DEBUG || NOIZ2SA_ENABLE_PERF_LOGS
static inline uint32_t profileMicrosNow()
{
  return SDL_GetProfileMicros();
}
#else
// Keep profiling callsites in code for debug readability, but compile them to zero
// cost on default builds where sustained frame rate is critical.
static inline uint32_t profileMicrosNow()
{
  return 0u;
}
#endif

#undef SDL_GetProfileMicros
#define SDL_GetProfileMicros() profileMicrosNow()

static inline void synchronizeFrame()
{
#if (defined(NOIZ2SA_ENABLE_GUN_SYNC) && NOIZ2SA_ENABLE_GUN_SYNC) || defined(SRL_PROFILER)
  // The profiler counts frames and streams its reports from Core::Synchronize().
  SRL::Core::Synchronize();
#else
  // Avoid SRL::Input::Gun::Synchronize() per-frame slGetStatus() polling.
  // noiz2sa does not use light-gun input.
  slSynch();
  SRL::Input::Management::RefreshPeripherals();
#endif
}

static inline bool shouldThrottleSpawnsForLoad(int gameStatus, int liveProjectiles, uint32_t hwFree)
{
  if (gameStatus == TITLE)
  {
    // Title attract mode does not need full-density spawning.
    return (liveProjectiles >= 96) || (hwFree > 0u && hwFree < 48000u);
  }

  // In gameplay states, start shedding new spawns before allocator pressure builds.
  return (liveProjectiles >= 220) || (hwFree > 0u && hwFree < 24000u);
}

static inline bool shouldClearBulletMlAllocFailureLatch(uint32_t hwFree, int liveProjectiles)
{
  static uint32_t sLastAllocFailCount = 0u;
  static int sRetryTick = 0;
  static int sLatchedSinceTick = -1;
  static int sLastLatchLogTick = -1000;

  const uint32_t failCount = (uint32_t)getBulletMlAllocFailureCount();
  if (failCount != sLastAllocFailCount)
  {
    // Back off retries after each new alloc failure to avoid immediate re-fail loops.
    sLastAllocFailCount = failCount;
    sRetryTick = tick + ((status == TITLE) ? 30 : 90);
  }

  if (!hasBulletMlAllocFailureLatched())
  {
    sLatchedSinceTick = -1;
    sLastLatchLogTick = -1000;
    return false;
  }

  if (sLatchedSinceTick < 0)
  {
    sLatchedSinceTick = tick;
  }

  const int latchAge = tick - sLatchedSinceTick;

  // Forced recovery: checked BEFORE the backoff-retry gate so that
  // repeated allocation failures (which keep pushing sRetryTick forward)
  // cannot indefinitely delay recovery and cause a permanent no-shoot state.
  if (isForcedLatchClearDue(status == TITLE, latchAge, liveProjectiles, hwFree))
  {
    return true;
  }

  if (tick < sRetryTick)
  {
    return false;
  }

  uint32_t minFreeBeforeRetry = (status == TITLE) ? 28000u : 36000u;
  // If latch persists for a while in gameplay, allow a lower-memory retry.
  if (status != TITLE && latchAge >= 240)
  {
    minFreeBeforeRetry = 24000u;
  }

  // When latch has persisted for a long time and bullets are fully starved,
  // allow a low-memory recovery attempt to avoid a permanent no-shoot state.
  if (status != TITLE && latchAge >= 720 && liveProjectiles <= 8)
  {
    minFreeBeforeRetry = 4096u;
  }

#if HW_DEBUG
  if ((tick - sLastLatchLogTick) >= 60)
  {
    const int retryInTicks = (sRetryTick > tick) ? (sRetryTick - tick) : 0;
    SRL::Logger::LogInfo(
        "[ALLOC-LATCH] age=%d hwfree=%u live=%d retry_in=%d min_retry=%u fails=%u",
        (tick - sLatchedSinceTick),
        (unsigned)hwFree,
        liveProjectiles,
        retryInTicks,
        (unsigned)minFreeBeforeRetry,
        (unsigned)failCount);
    sLastLatchLogTick = tick;
  }
#endif

  if (hwFree > 0u && hwFree < minFreeBeforeRetry)
  {
    return false;
  }

  return true;
}

static void move()
{
  uint32_t phaseStart;
  const int liveProjectiles = getLiveProjectileCount();
  // GetFreeSpace() walks every heap block (slow with TLSF); gameplay allocates nothing,
  // so twice a second is enough for these low-memory checks.
  static uint32_t sHwFree = 0;
  static uint8_t sHwFreeAge = 0;
  if (sHwFree == 0u || ++sHwFreeAge >= 30u)
  {
    sHwFreeAge = 0;
    sHwFree = (uint32_t)SRL::Memory::HighWorkRam::GetFreeSpace();
  }
  const uint32_t hwFree = sHwFree;
  static bool sTitleLatchRecoveryCleared = false;
  if (hasBulletMlAllocFailureLatched())
  {
    BulletMLRunnerImpl::ReleaseTaskBufferCache();
    if (status == TITLE && !sTitleLatchRecoveryCleared)
    {
      // Attract mode LWRAM recovery: destroy all active foes once to free
      // their LWRAM task buffer allocations. Once the
      // latch clears (~30 ticks), new task buffer allocations succeed and
      // attract mode resumes. Only clear once per latch episode - repeating
      // it every tick for the full ~30-tick duration just makes every enemy
      // on screen flicker away and back for no additional recovery benefit,
      // since no new foe gets a command while the latch is held anyway.
      clearFoes();
      sTitleLatchRecoveryCleared = true;
    }
  }
  else
  {
    sTitleLatchRecoveryCleared = false;
    if (hwFree > 0u && hwFree < 20000u)
    {
      BulletMLRunnerImpl::ReleaseTaskBufferCache();
    }
  }
  const bool throttleSpawns = shouldThrottleSpawnsForLoad(status, liveProjectiles, hwFree);
  const int titleSpawnMask = (liveProjectiles >= 220) ? 31 : (throttleSpawns ? 15 : 3);
  // Title skips whole addBullets() ticks; in game only the spawns are halved.
  const bool allowAddBulletsThisTick = (status == TITLE)
      ? ((tick & titleSpawnMask) == 0)
      : (!throttleSpawns || ((tick & 1) == 0));

  // BulletML allocations can fail transiently under pressure. Retry with a short
  // cooldown and minimum free-memory guard to avoid allocation thrash.
  if (shouldClearBulletMlAllocFailureLatch(hwFree, liveProjectiles))
  {
    clearBulletMlAllocFailureLatch();
  }
  
  switch (status)
  {
  case TITLE:
    // Keep title sim responsive under sustained attract-mode runtime.
    setFoeBudgetLimit(NOIZ2SA_FOE_UPDATE_BUDGET / 3);
    if (liveProjectiles >= 240 && (tick & 31) == 0)
    {
      // Attract mode can saturate with lingering projectiles; periodically reset
      // combat objects to recover frame time and keep the title interactive.
      clearFoes();
    }
    if (hwFree > 0u && hwFree < 12000u)
    {
      // Hard recovery path for title attract mode when allocator pressure spikes.
      clearFoes();
    }

    phaseStart = SDL_GetProfileMicros();
    moveTitleMenu();
    gMovePhaseTimings.titleMenu += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveBackground();
    gMovePhaseTimings.background += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    if (allowAddBulletsThisTick)
    {
      addBullets();
    }
    gMovePhaseTimings.addBullets += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveFoes();
    gMovePhaseTimings.foes += SDL_GetProfileMicros() - phaseStart;
    break;
    
  case IN_GAME:
    phaseStart = SDL_GetProfileMicros();
    moveBackground();
    gMovePhaseTimings.background += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    addBullets(allowAddBulletsThisTick);
    gMovePhaseTimings.addBullets += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveShots();
    gMovePhaseTimings.shots += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveShip();
    gMovePhaseTimings.ship += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveFoes();
    gMovePhaseTimings.foes += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveFrags();
    gMovePhaseTimings.frags += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveBonuses();
    gMovePhaseTimings.bonuses += SDL_GetProfileMicros() - phaseStart;
    break;
    
  case GAMEOVER:
    phaseStart = SDL_GetProfileMicros();
    moveGameover();
    gMovePhaseTimings.gameOver += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveBackground();
    gMovePhaseTimings.background += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    addBullets();
    gMovePhaseTimings.addBullets += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveShots();
    gMovePhaseTimings.shots += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveFoes();
    gMovePhaseTimings.foes += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveFrags();
    gMovePhaseTimings.frags += SDL_GetProfileMicros() - phaseStart;
    break;
    
  case STAGE_CLEAR:
    phaseStart = SDL_GetProfileMicros();
    moveStageClear();
    gMovePhaseTimings.stageClear += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveBackground();
    gMovePhaseTimings.background += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveShots();
    gMovePhaseTimings.shots += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveShip();
    gMovePhaseTimings.ship += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveFrags();
    gMovePhaseTimings.frags += SDL_GetProfileMicros() - phaseStart;
    
    phaseStart = SDL_GetProfileMicros();
    moveBonuses();
    gMovePhaseTimings.bonuses += SDL_GetProfileMicros() - phaseStart;
    break;
    
  case PAUSE:
    phaseStart = SDL_GetProfileMicros();
    movePause();
    gMovePhaseTimings.pause += SDL_GetProfileMicros() - phaseStart;
    break;
  }
  
  gMovePhaseFrameCount++;
}

static void draw()
{
  static uint32_t sDrawFrame = 0; // the wake/frag skips alternate by drawn frame
  sDrawFrame++;
  const auto traceDraw = [](uint32_t &accumUs, auto drawCall)
  {
    const uint32_t startUs = SDL_GetProfileMicros();
    drawCall();
    accumUs += SDL_GetProfileMicros() - startUs;
  };

  // The slave prepared buf (smoke trails or clear, then bonus stars) after the last sync.
  traceDraw(gDrawPhaseTimings.waitPrep, []() { waitPlayfieldPrep(); });

  switch (status)
  {
  case TITLE:
    // Draw background.
    traceDraw(gDrawPhaseTimings.background, []() { drawBackground(); });
    if (!creditsShown()) // VDP1 enemies would pass over the credits panel
    {
      traceDraw(gDrawPhaseTimings.foes, []() { drawFoes(); });
      traceDraw(gDrawPhaseTimings.bulletsWake, []() { drawBulletsWake(); });
    }
    traceDraw(gDrawPhaseTimings.trail, []() { saveTrailLayer(); markPlayfieldDirty(); });
    // Draw foreground.
    if (!creditsShown())
      traceDraw(gDrawPhaseTimings.bullets, []() { drawBullets(); });
    traceDraw(gDrawPhaseTimings.score, []() { drawScore(); });
    traceDraw(gDrawPhaseTimings.clearRPanel, []() { clearRPanel(); });
    traceDraw(gDrawPhaseTimings.title, []() { drawTitle(); });
    traceDraw(gDrawPhaseTimings.titleMenu, []() { drawTitleMenu(); });
    break;
  case IN_GAME:
    // Draw background.
    traceDraw(gDrawPhaseTimings.background, []() { drawBackground(); });
    traceDraw(gDrawPhaseTimings.bonuses, []() { drawBonuses(); });
    traceDraw(gDrawPhaseTimings.foes, []() { drawFoes(); });
    // Wakes cost 2-4 ms: draw them every other frame, 1 frame in 4 above 100 bullets,
    // and not at all above 200, when the screen is full anyway.
    {
      const int liveBullets = getLiveProjectileCount();
      const bool doWake = (liveBullets > 200) ? false :
                          (liveBullets > 100) ? ((sDrawFrame & 3) == 0) : ((sDrawFrame & 1) == 0);
      if (doWake)
      {
        traceDraw(gDrawPhaseTimings.bulletsWake, []() { drawBulletsWake(); });
      }
    }
    traceDraw(gDrawPhaseTimings.frags, []() { drawFrags(); });
    traceDraw(gDrawPhaseTimings.trail, []() { saveTrailLayer(); markPlayfieldDirty(); });
    // Draw forground.
    traceDraw(gDrawPhaseTimings.shots, []() { drawShots(); });
    traceDraw(gDrawPhaseTimings.ship, []() { drawShip(); });
    traceDraw(gDrawPhaseTimings.bullets, []() { drawBullets(); });
    traceDraw(gDrawPhaseTimings.score, []() { drawScore(); });
    break;
  case GAMEOVER:
    // Draw background.
    traceDraw(gDrawPhaseTimings.background, []() { drawBackground(); });
    traceDraw(gDrawPhaseTimings.foes, []() { drawFoes(); });
    if ((sDrawFrame & 1) == 0) // wakes every other frame, as in play
    {
      traceDraw(gDrawPhaseTimings.bulletsWake, []() { drawBulletsWake(); });
    }
    traceDraw(gDrawPhaseTimings.frags, []() { drawFrags(); });
    traceDraw(gDrawPhaseTimings.trail, []() { saveTrailLayer(); markPlayfieldDirty(); });
    // Draw forground.
    traceDraw(gDrawPhaseTimings.shots, []() { drawShots(); });
    traceDraw(gDrawPhaseTimings.bullets, []() { drawBullets(); });
    traceDraw(gDrawPhaseTimings.score, []() { drawScore(); });
    traceDraw(gDrawPhaseTimings.gameover, []() { drawGameover(); });
    break;
  case STAGE_CLEAR:
    // Draw background.
    traceDraw(gDrawPhaseTimings.background, []() { drawBackground(); });
    traceDraw(gDrawPhaseTimings.bonuses, []() { drawBonuses(); });
    traceDraw(gDrawPhaseTimings.frags, []() { drawFrags(); });
    traceDraw(gDrawPhaseTimings.trail, []() { saveTrailLayer(); markPlayfieldDirty(); });
    // Draw forground.
    traceDraw(gDrawPhaseTimings.shots, []() { drawShots(); });
    traceDraw(gDrawPhaseTimings.ship, []() { drawShip(); });
    traceDraw(gDrawPhaseTimings.score, []() { drawScore(); });
    traceDraw(gDrawPhaseTimings.stageClear, []() { drawStageClear(); });
    break;
  case PAUSE:
    // Draw background.
    traceDraw(gDrawPhaseTimings.background, []() { drawBackground(); });
    traceDraw(gDrawPhaseTimings.bonuses, []() { drawBonuses(); });
    traceDraw(gDrawPhaseTimings.foes, []() { drawFoes(); });
    if ((sDrawFrame & 1) == 0) // wakes every other frame, as in play
    {
      traceDraw(gDrawPhaseTimings.bulletsWake, []() { drawBulletsWake(); });
    }
    traceDraw(gDrawPhaseTimings.frags, []() { drawFrags(); });
    traceDraw(gDrawPhaseTimings.trail, []() { saveTrailLayer(); markPlayfieldDirty(); });
    // Draw forground.
    traceDraw(gDrawPhaseTimings.shots, []() { drawShots(); });
    traceDraw(gDrawPhaseTimings.ship, []() { drawShip(); });
    traceDraw(gDrawPhaseTimings.bullets, []() { drawBullets(); });
    traceDraw(gDrawPhaseTimings.score, []() { drawScore(); });
    traceDraw(gDrawPhaseTimings.pause, []() { drawPause(); });
    break;
  }

  gDrawPhaseFrameCount++;

}

// Initialize game configuration with Saturn-optimal defaults.
// Saturn doesn't support command-line arguments, so we set optimal settings directly.
static void initGameConfig()
{
#if HW_DEBUG
  noSound = 1;
#elif NOIZ2SA_ENABLE_SOUND
  noSound = 0;
#else
  noSound = 1;
#endif

  // Input: standard button configuration
  buttonReversed = 0;

  // Display brightness: default value
  brightness = DEFAULT_BRIGHTNESS;

}

int tick = 0;
int interval = INTERVAL_BASE;

// Ticks every frame runs: one per vblank SRL_FRAMERATE holds a frame to (60 fps: 1).
static constexpr int kTicksPerFrame = SRL_FRAMERATE < 0 ? -SRL_FRAMERATE : (SRL_FRAMERATE > 0 ? SRL_FRAMERATE : 1);
static volatile uint32_t sVblankCount = 0;
static void countVblank() { sVblankCount++; }

/** @brief Waits until this frame's ticks are due, then returns how many to run (see
 *  takeFrameTicks()). */
static int gameTicksDue()
{
  static uint32_t sLastVblank = 0;
  static uint32_t sPending = 0;
  const uint32_t cost = (uint32_t)(kTicksPerFrame * interval);
  for (;;)
  {
    const uint32_t now = sVblankCount;
    sPending += (now - sLastVblank) * INTERVAL_BASE;
    sLastVblank = now;
    if (sPending >= cost)
      break;
  }
  return takeFrameTicks(sPending, kTicksPerFrame, interval);
}
static uint32_t gFpsTimes100 = 0;
static uint32_t gLastDisplayedFpsTimes100 = 0xFFFFFFFFu;
static uint32_t gFpsWindowStartMs = 0;
static uint32_t gRenderedFramesInWindow = 0;
static bool gFpsWindowInitialized = false;

struct PerfTraceWindow {
  uint64_t totalUs;
  uint64_t moveUs;
  uint64_t drawUs;
  uint64_t flipUs;
  uint64_t syncUs;
  uint64_t vdpPanelUploadUs;
  uint64_t vdpFlipPresentUs;
  uint64_t vdpHwLineUs;
  uint64_t vdpPanelUploadBytes;
  uint64_t vdpPlayfieldUploadBytes;
  uint64_t vdp1BlitUploadUs;
  uint64_t vdp1BlitDrawUs;
  uint64_t foeTotalCount;
  uint64_t bulletTotalCount;
  uint64_t drawnBulletTotal;
  uint64_t culledBulletTotal;
  uint64_t foeBudgetTotal;
  uint64_t nonBulletFoeTotal;
  uint32_t peakFoeCount;
  uint32_t peakBulletCount;
  uint32_t peakNonBulletFoeCount;
  uint32_t peakBossTypeFoeCount;
  uint32_t peakLineCommands;
  uint32_t peakPolygonsSubmitted;
  uint32_t vdp1SubmitFailures;
  uint32_t loopCount;
  uint32_t renderCount;
  uint32_t overBudgetCount;
  uint32_t overDoubleBudgetCount;
  uint32_t worstTotalUs;
  uint32_t worstMoveUs;
  uint32_t worstDrawUs;
  uint32_t worstSyncUs;
};

static PerfTraceWindow gPerfTraceWindow{};
static constexpr uint32_t kTargetFps = 60u / kTicksPerFrame;
static constexpr uint32_t kTargetFrameBudgetUs = 1000000u / kTargetFps;

static inline void setDebugHudColorRed()
{
  // Some runtime palette uploads can overwrite ASCII print colors.
  // SRL::Debug::Print currently uses ASCII::Print, which reads glyph indices
  // from the font tiles rather than slCurColor(). Reassert common foreground
  // slots as red before drawing HUD text.
  const uint16_t red = (uint16_t)SRL::Types::HighColor::Colors::Red;
  SRL::ASCII::SetPalette(0);
  SRL::ASCII::SetColor(red, 0);
  SRL::ASCII::SetColor(red, 1);
  SRL::ASCII::SetColor(red, 2);
  SRL::ASCII::SetColor(red, 15);
  SRL::Debug::PrintColorSet(2);
}

static void drawFpsCounter()
{
  if (gFpsTimes100 == gLastDisplayedFpsTimes100)
    return;
  gLastDisplayedFpsTimes100 = gFpsTimes100;

  const int32_t fpsWhole = (int32_t)(gFpsTimes100 / 100u);
  const int32_t fpsFrac = (int32_t)(gFpsTimes100 % 100u);

  setDebugHudColorRed();
  SRL::Debug::PrintClearLine(2);
  SRL::Debug::Print(1, 2, "FPS: %d.%02d", (int)fpsWhole, (int)fpsFrac);
  SRL::Debug::PrintColorRestore();
}

static void drawMemStats()
{
  // GetFreeSpace() walks every heap block: refresh twice a second, not every frame.
  static uint8_t sFramesSinceRefresh = 30;
  if (++sFramesSinceRefresh < 30)
    return;
  sFramesSinceRefresh = 0;
  setDebugHudColorRed();
#if NOIZ2SA_SHOW_FREE_HWRAM
  const uint32_t hwFree = (uint32_t)SRL::Memory::HighWorkRam::GetFreeSpace();
  const uint32_t hwTotal = (uint32_t)SRL::Memory::HighWorkRam::GetSize();
  SRL::Debug::PrintClearLine(3);
  SRL::Debug::Print(1, 3, "HWRAM: %u/%u", (unsigned)hwFree, (unsigned)hwTotal);
#endif
#if NOIZ2SA_SHOW_FREE_LWRAM
  const uint32_t lwFree = (uint32_t)SRL::Memory::LowWorkRam::GetFreeSpace();
  const uint32_t lwTotal = (uint32_t)SRL::Memory::LowWorkRam::GetSize();
  SRL::Debug::PrintClearLine(4);
  SRL::Debug::Print(1, 4, "LWRAM: %u/%u", (unsigned)lwFree, (unsigned)lwTotal);
#endif
  SRL::Debug::PrintColorRestore();
}

static void drawPoolStats()
{
#if NOIZ2SA_SHOW_MEMORY_POOLS
  setDebugHudColorRed();
  int row = 5;

#if NOIZ2SA_SHOW_MEMORY_POOL_FOE
  const int foeTotal = getFoePoolCapacity();
  const int foeActive = getActiveFoeCount();
  SRL::Debug::PrintClearLine(row);
  SRL::Debug::Print(1, row, "FOE: %d/%d", foeActive, foeTotal);
  row++;
#endif

#if NOIZ2SA_SHOW_MEMORY_POOL_SHOT
  const int shotTotal = getShotPoolCapacity();
  const int shotActive = getActiveShotCount();
  SRL::Debug::PrintClearLine(row);
  SRL::Debug::Print(1, row, "SHOT: %d/%d", shotActive, shotTotal);
  row++;
#endif

#if NOIZ2SA_SHOW_MEMORY_POOL_BONUS
  const int bonusTotal = getBonusPoolCapacity();
  const int bonusActive = getActiveBonusCount();
  SRL::Debug::PrintClearLine(row);
  SRL::Debug::Print(1, row, "BONUS: %d/%d", bonusActive, bonusTotal);
  row++;
#endif

#if NOIZ2SA_SHOW_MEMORY_POOL_FRAG
  const int fragTotal = getFragPoolCapacity();
  const int fragActive = getActiveFragCount();
  SRL::Debug::PrintClearLine(row);
  SRL::Debug::Print(1, row, "FRAG: %d/%d", fragActive, fragTotal);
#endif
  SRL::Debug::PrintColorRestore();
#endif
}

static uint32_t maxU32(uint32_t a, uint32_t b)
{
  return (a > b) ? a : b;
}

static void logPerfTraceWindowAndReset()
{
#if HW_DEBUG || NOIZ2SA_LOG_TO_DEV_CART
  if (gPerfTraceWindow.loopCount == 0u)
    return;

  const uint32_t loops = gPerfTraceWindow.loopCount;
  const uint32_t avgTotalUs = (uint32_t)(gPerfTraceWindow.totalUs / loops);
  const uint32_t avgMoveUs = (uint32_t)(gPerfTraceWindow.moveUs / loops);
  const uint32_t avgDrawUs = (uint32_t)(gPerfTraceWindow.drawUs / loops);
  const uint32_t avgFlipUs = (uint32_t)(gPerfTraceWindow.flipUs / loops);
  const uint32_t avgSyncUs = (uint32_t)(gPerfTraceWindow.syncUs / loops);
  const uint32_t avgRenderUs = avgDrawUs + avgFlipUs;
  const uint32_t avgVdpPanelUploadUs = (uint32_t)(gPerfTraceWindow.vdpPanelUploadUs / loops);
  const uint32_t avgVdpFlipPresentUs = (uint32_t)(gPerfTraceWindow.vdpFlipPresentUs / loops);
  const uint32_t avgVdpHwLineUs = (uint32_t)(gPerfTraceWindow.vdpHwLineUs / loops);
  const uint32_t avgVdpPanelUploadBytes = (uint32_t)(gPerfTraceWindow.vdpPanelUploadBytes / loops);
  const uint32_t avgVdpPlayfieldUploadBytes = (uint32_t)(gPerfTraceWindow.vdpPlayfieldUploadBytes / loops);
  const uint32_t avgFoeCount = (uint32_t)(gPerfTraceWindow.foeTotalCount / loops);
  const uint32_t avgBulletCount = (uint32_t)(gPerfTraceWindow.bulletTotalCount / loops);
  const uint32_t avgDrawnBullets = (uint32_t)(gPerfTraceWindow.drawnBulletTotal / loops);
  const uint32_t avgCulledBullets = (uint32_t)(gPerfTraceWindow.culledBulletTotal / loops);
  const uint32_t avgFoeBudget = (uint32_t)(gPerfTraceWindow.foeBudgetTotal / loops);
  const uint32_t avgNonBulletFoeCount = (uint32_t)(gPerfTraceWindow.nonBulletFoeTotal / loops);
  const uint32_t budgetUsePct = (avgTotalUs * 100u) / kTargetFrameBudgetUs;
  const uint32_t overBudgetPct = (gPerfTraceWindow.overBudgetCount * 100u) / loops;
  const uint32_t overDoubleBudgetPct = (gPerfTraceWindow.overDoubleBudgetCount * 100u) / loops;

  // Approximate move-phase hotspot by total cost over the profiling window.
  uint32_t hotspotUs = gMovePhaseTimings.background;
  const char* hotspotName = "moveBackground";
  if (gMovePhaseTimings.addBullets > hotspotUs) { hotspotUs = gMovePhaseTimings.addBullets; hotspotName = "addBullets"; }
  if (gMovePhaseTimings.shots > hotspotUs) { hotspotUs = gMovePhaseTimings.shots; hotspotName = "moveShots"; }
  if (gMovePhaseTimings.ship > hotspotUs) { hotspotUs = gMovePhaseTimings.ship; hotspotName = "moveShip"; }
  if (gMovePhaseTimings.foes > hotspotUs) { hotspotUs = gMovePhaseTimings.foes; hotspotName = "moveFoes"; }
  if (gMovePhaseTimings.frags > hotspotUs) { hotspotUs = gMovePhaseTimings.frags; hotspotName = "moveFrags"; }
  if (gMovePhaseTimings.bonuses > hotspotUs) { hotspotUs = gMovePhaseTimings.bonuses; hotspotName = "moveBonuses"; }
  if (gMovePhaseTimings.titleMenu > hotspotUs) { hotspotUs = gMovePhaseTimings.titleMenu; hotspotName = "moveTitleMenu"; }
  if (gMovePhaseTimings.gameOver > hotspotUs) { hotspotUs = gMovePhaseTimings.gameOver; hotspotName = "moveGameover"; }
  if (gMovePhaseTimings.stageClear > hotspotUs) { hotspotUs = gMovePhaseTimings.stageClear; hotspotName = "moveStageClear"; }
  if (gMovePhaseTimings.pause > hotspotUs) { hotspotUs = gMovePhaseTimings.pause; hotspotName = "movePause"; }

  const uint32_t moveFrames = maxU32(gMovePhaseFrameCount, 1u);
  const uint32_t avgHotspotUs = hotspotUs / moveFrames;

  // Approximate draw-phase hotspot by total cost over the profiling window.
  uint32_t drawHotspotUs = gDrawPhaseTimings.waitPrep;
  const char *drawHotspotName = "waitPrep";
  if (gDrawPhaseTimings.background > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.background; drawHotspotName = "drawBackground"; }
  if (gDrawPhaseTimings.bonuses > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.bonuses; drawHotspotName = "drawBonuses"; }
  if (gDrawPhaseTimings.foes > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.foes; drawHotspotName = "drawFoes"; }
  if (gDrawPhaseTimings.bulletsWake > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.bulletsWake; drawHotspotName = "drawBulletsWake"; }
  if (gDrawPhaseTimings.frags > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.frags; drawHotspotName = "drawFrags"; }
  if (gDrawPhaseTimings.trail > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.trail; drawHotspotName = "saveTrail"; }
  if (gDrawPhaseTimings.shots > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.shots; drawHotspotName = "drawShots"; }
  if (gDrawPhaseTimings.ship > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.ship; drawHotspotName = "drawShip"; }
  if (gDrawPhaseTimings.bullets > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.bullets; drawHotspotName = "drawBullets"; }
  if (gDrawPhaseTimings.score > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.score; drawHotspotName = "drawScore"; }
  if (gDrawPhaseTimings.clearRPanel > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.clearRPanel; drawHotspotName = "clearRPanel"; }
  if (gDrawPhaseTimings.title > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.title; drawHotspotName = "drawTitle"; }
  if (gDrawPhaseTimings.titleMenu > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.titleMenu; drawHotspotName = "drawTitleMenu"; }
  if (gDrawPhaseTimings.gameover > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.gameover; drawHotspotName = "drawGameover"; }
  if (gDrawPhaseTimings.stageClear > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.stageClear; drawHotspotName = "drawStageClear"; }
  if (gDrawPhaseTimings.pause > drawHotspotUs) { drawHotspotUs = gDrawPhaseTimings.pause; drawHotspotName = "drawPause"; }

  const uint32_t drawFrames = maxU32(gDrawPhaseFrameCount, 1u);
  const uint32_t avgDrawHotspotUs = drawHotspotUs / drawFrames;


    const uint32_t avgDrawUs2 = (uint32_t)(gPerfTraceWindow.drawUs / loops);
    const uint32_t avgFlipUs2 = (uint32_t)(gPerfTraceWindow.flipUs / loops);
    SRL::Logger::LogInfo(
      "[PERF] fps=%u.%02u target=%u avg(total=%u move=%u rend=%u sync=%u draw=%u flip=%u)",
      (unsigned int)(gFpsTimes100 / 100u),
      (unsigned int)(gFpsTimes100 % 100u),
      (unsigned int)kTargetFps,
      (unsigned int)avgTotalUs,
      (unsigned int)avgMoveUs,
      (unsigned int)avgRenderUs,
      (unsigned int)avgSyncUs,
      (unsigned int)avgDrawUs2,
      (unsigned int)avgFlipUs2);

    SRL::Logger::LogInfo(
      "[PERF] budget=%uus use=%u%% over=%u%% over2x=%u%%",
      (unsigned int)kTargetFrameBudgetUs,
      (unsigned int)budgetUsePct,
      (unsigned int)overBudgetPct,
      (unsigned int)overDoubleBudgetPct);

  SRL::Logger::LogInfo(
      "[PERF] worst(total=%u move=%u draw=%u sync=%u) rendered=%u/%u",
      (unsigned int)gPerfTraceWindow.worstTotalUs,
      (unsigned int)gPerfTraceWindow.worstMoveUs,
      (unsigned int)gPerfTraceWindow.worstDrawUs,
      (unsigned int)gPerfTraceWindow.worstSyncUs,
      (unsigned int)gPerfTraceWindow.renderCount,
      (unsigned int)loops);

  SRL::Logger::LogInfo(
      "[PERF] move_hotspot=%s avg_us=%u (window_frames=%u sim_frames=%u)",
      hotspotName,
      (unsigned int)avgHotspotUs,
      (unsigned int)loops,
      (unsigned int)gMovePhaseFrameCount);

    SRL::Logger::LogInfo(
      "[PERF_DRAW] hotspot=%s avg_us=%u wait=%u bg=%u bon=%u foes=%u frags=%u wake=%u",
      drawHotspotName,
      (unsigned int)avgDrawHotspotUs,
      (unsigned int)(gDrawPhaseTimings.waitPrep / drawFrames),
      (unsigned int)(gDrawPhaseTimings.background / drawFrames),
      (unsigned int)(gDrawPhaseTimings.bonuses / drawFrames),
      (unsigned int)(gDrawPhaseTimings.foes / drawFrames),
      (unsigned int)(gDrawPhaseTimings.frags / drawFrames),
      (unsigned int)(gDrawPhaseTimings.bulletsWake / drawFrames));
    SRL::Logger::LogInfo(
      "[PERF_DRAW] trail=%u shots=%u ship=%u bullets=%u score=%u title=%u tmenu=%u",
      (unsigned int)(gDrawPhaseTimings.trail / drawFrames),
      (unsigned int)(gDrawPhaseTimings.shots / drawFrames),
      (unsigned int)(gDrawPhaseTimings.ship / drawFrames),
      (unsigned int)(gDrawPhaseTimings.bullets / drawFrames),
      (unsigned int)(gDrawPhaseTimings.score / drawFrames),
      (unsigned int)(gDrawPhaseTimings.title / drawFrames),
      (unsigned int)(gDrawPhaseTimings.titleMenu / drawFrames));

    SRL::Logger::LogInfo(
      "[PERF_VDP] pf_dma=%uB up_pan=%uus(%uB) flip=%u hwline=%u",
      (unsigned int)avgVdpPlayfieldUploadBytes,
      (unsigned int)avgVdpPanelUploadUs,
      (unsigned int)avgVdpPanelUploadBytes,
      (unsigned int)avgVdpFlipPresentUs,
      (unsigned int)avgVdpHwLineUs);

    SRL::Logger::LogInfo(
      "[PERF_DRAW2] vdp1_upload=%uus vdp1_draw=%uus vdp1_lines_peak=%u vdp1_polys_peak=%u",
      (unsigned int)(gPerfTraceWindow.vdp1BlitUploadUs / loops),
      (unsigned int)(gPerfTraceWindow.vdp1BlitDrawUs / loops),
      (unsigned int)gPerfTraceWindow.peakLineCommands,
      (unsigned int)gPerfTraceWindow.peakPolygonsSubmitted);
    if (gPerfTraceWindow.vdp1SubmitFailures != 0u)
    {
      SRL::Logger::LogWarning("[PERF_DRAW2] %u VDP1 draw calls failed",
                              (unsigned int)gPerfTraceWindow.vdp1SubmitFailures);
    }

    // avg/peak; nb = enemies that aren't bullets. Fits SRL_DEBUG_MAX_LOG_LENGTH (120).
    SRL::Logger::LogInfo(
      "[PERF_FOE] foes=%u/%u bullets=%u/%u nb=%u/%u boss=%u capped=%lu budget=%u drawn=%u culled=%u",
      (unsigned int)avgFoeCount,
      (unsigned int)gPerfTraceWindow.peakFoeCount,
      (unsigned int)avgBulletCount,
      (unsigned int)gPerfTraceWindow.peakBulletCount,
      (unsigned int)avgNonBulletFoeCount,
      (unsigned int)gPerfTraceWindow.peakNonBulletFoeCount,
      (unsigned int)gPerfTraceWindow.peakBossTypeFoeCount,
      getFoeSpawnCappedCount(),
      (unsigned int)avgFoeBudget,
      (unsigned int)avgDrawnBullets,
      (unsigned int)avgCulledBullets);

#endif

  gPerfTraceWindow = PerfTraceWindow{};
  gMovePhaseTimings = MovePhaseTimings{};
  gMovePhaseFrameCount = 0;
  gDrawPhaseTimings = DrawPhaseTimings{};
  gDrawPhaseFrameCount = 0;
}

#if HW_DEBUG || NOIZ2SA_LOG_TO_DEV_CART
/** @brief Once a second: the heartbeat lines, then the [PERF] report of the frames since the
 *  last heartbeat (its averages and worst cases cover exactly that second). */
static void logHeartbeatIfDue()
{
  static uint32_t sLastHeartbeatMs = 0;
  const uint32_t nowMs = SDL_GetTicks();
  if (sLastHeartbeatMs != 0 && (nowMs - sLastHeartbeatMs) < 1000u)
    return;
  sLastHeartbeatMs = nowMs;
  SRL::Logger::LogInfo("[HEARTBEAT] ms=%lu tick=%lu status=%d fps=%u.%02u loops=%lu",
                       (unsigned long)nowMs,
                       (unsigned long)tick,
                       status,
                       (unsigned)(gFpsTimes100 / 100u),
                       (unsigned)(gFpsTimes100 % 100u),
                       (unsigned long)gPerfTraceWindow.loopCount);
  logPerfTraceWindowAndReset();
}
#endif

int main()
{
  SRL::Logger::LogInfo("[MAIN] Noiz2sa startup (v%d)", VERSION_NUM);

  int done = 0;
  int i;
  SDL_Event event;

  // The back colour shows behind the loading screen, then at the screen edges.
  SRL::Core::Initialize(SRL::Types::HighColor(NOIZ2SA_POST_LOAD_BG_R, NOIZ2SA_POST_LOAD_BG_G, NOIZ2SA_POST_LOAD_BG_B));
  SRL::Core::OnVblank += countVblank;

  updateLoadingProgress("Initializing game config", 0);
  initGameConfig();

  updateLoadingProgress("Initializing screen", LOAD_SPRITES);
  // SRL::Core::Synchronize() deadlocks in Mednafen after initSDL() reconfigures
  // VDP2 layers (NBG1 scroll enable / VRAM cycle pattern changes).  Disable the
  // per-frame sync inside LoadingScreen::Render() for the VDP-heavy loading phase;
  // debug text still appears via natural VBLank refresh.
  g_loadingScreen.SetSyncEnabled(false);
  initSDL();
  startLoadingAnimation(); // on the slave, until the title or game takes over

  if (!noSound)
  {
    updateLoadingProgress("Initializing sound", LOAD_SOUND);
    initSound();
    loadSounds();
  }
  else
  {
    SRL::Logger::LogInfo("[MAIN] Sound disabled");
    updateLoadingProgress("Sound disabled", LOAD_SOUND);
  }

  initFirst();
#if !NOIZ2SA_ENABLE_SMOKE
  // Every CD file is read and no music plays yet: E0's disc check may stop the drive.
  updateLoadingProgress("Starting the SH-1", LOAD_TITLE);
  sh1SmokeStart();
#endif

  // Allocate the foe[] pool from LWRAM once, before the first initFoes()
  // call (from initTitle()/initGame()). See allocateFoePool()'s comment in
  // foe.cc: this frees ~86KB of HWRAM that a plain static array would
  // otherwise take from the same budget program code/data shares with the
  // dynamic heap on this platform.
  if (!allocateFoePool())
  {
    SRL::System::Exit(1);
  }

  // Pre-allocate FoeCommand pool after startup initialization has configured
  // memory systems and loaded startup assets. Doing this too early allows
  // later init paths to stomp the free-list metadata.
  preallocateFoeCommandPool(256);

  BulletMLRunnerImpl::InitTaskPool(); // logs [BML-POOL] ready, or FAILED

  // Pre-warm the single-slot growth cache used when a runner needs more than
  // TaskBufferPool::kSlotCapacity concurrent tasks. Under the startup-only
  // allocation policy, ensureTaskCapacity() cannot allocate during gameplay,
  // so without this the cache stays empty and any pattern needing growth
  // silently fails once gameplay starts.
  {
    const bool taskCacheOk = BulletMLRunnerImpl::PreallocateTaskBufferCache(96);
    SRL::Logger::LogInfo("[TASK_POOL] growth cache preallocate %s capacity=%u",
                         taskCacheOk ? "OK" : "FAILED",
                         (unsigned)BulletMLRunnerImpl::GetTaskBufferCacheCapacity());
    if (!taskCacheOk) {
      SRL::Logger::LogWarning("[TASK_POOL] growth cache preallocation FAILED - task growth beyond slot capacity will be suppressed");
    }
  }

  // Pre-populate BulletML state + small-array pools during startup so gameplay
  // can run with startup-only allocation policy enabled.
  {
    // 64: stage 6 ran more than 32 at once and fell back to the heap (2026-10-31).
    // 128: stage 12 with the ship moving still ran dry once at 64 (2026-12-05).
    const uint16_t statePreallocCount = 128u;
    // Buckets are indexed by (capacity/4)-1, i.e. capacities 4,8,12,...,32.
    // Every bucket needs some coverage: a bucket left at 0 means any
    // node/parameter array landing in that size class can never be created
    // during gameplay under the startup-only allocation policy. Counts taper
    // off for larger capacities since most BulletML fire/action nodes have
    // few children/params; total reserved LWRAM for both arrays combined is
    // only a few KB.
    const uint16_t nodeArrayPreallocCounts[8] = {128u, 32u, 16u, 16u, 8u, 8u, 4u, 4u};
    const uint16_t parameterArrayPreallocCounts[8] = {128u, 32u, 16u, 8u, 4u, 4u, 2u, 2u};

    const bool preallocOk = preallocateBulletMlStatePools(statePreallocCount,
                                                           nodeArrayPreallocCounts,
                                                           parameterArrayPreallocCounts);
    SRL::Logger::LogInfo(
        "[BML-PREALLOC] state=%u na4=%u pa4=%u ok=%d cached_state=%lu cached_na4=%lu cached_pa4=%lu lwfree=%lu",
        (unsigned)statePreallocCount,
        (unsigned)nodeArrayPreallocCounts[0],
        (unsigned)parameterArrayPreallocCounts[0],
        preallocOk ? 1 : 0,
        (unsigned long)getBulletMlStateCachedCount(),
        (unsigned long)getBulletMlStateNodeArrayCachedCount(4),
        (unsigned long)getBulletMlStateParameterArrayCachedCount(4),
        (unsigned long)SRL::Memory::LowWorkRam::GetFreeSpace());

    if (!preallocOk) {
      SRL::Logger::LogWarning("[BML-PREALLOC] FAILED - startup pool targets not fully populated");
    }
  }

  // Pre-populate the BulletMLRunnerImpl object pool and its impls_ array-pool
  // buckets. Every FoeCommand recreation (bullet-pattern loop restart) used
  // to allocate/free a BulletMLRunnerImpl (and its impls_[1] array) raw via
  // lwnew/delete - the one BulletML allocation site the earlier zero-alloc
  // steps missed. Left unpooled, that churn fragments the LWRAM heap over a
  // long session and progressively slows every later lwnew call (confirmed
  // root cause of FPS collapsing over time). Sized to match the FoeCommand
  // pool (256) since most patterns need exactly one impl per FoeCommand.
  {
    const uint16_t runnerImplPreallocCount = 256u;
    // impls_ is almost always capacity 1 (a single top-level action), so
    // weight bucket 0 heavily; a handful of higher buckets cover patterns
    // with a few concurrent top-level actions.
    const uint16_t runnerImplArrayPreallocCounts[8] = {256u, 8u, 4u, 2u, 2u, 1u, 1u, 1u};

    const bool runnerImplPoolOk = preallocateBulletMlRunnerImplPool(runnerImplPreallocCount);
    const bool runnerImplArrayOk = preallocateBulletMlRunnerImplArrayPool(runnerImplArrayPreallocCounts);
    SRL::Logger::LogInfo(
        "[BML-PREALLOC] runner_impl=%u impl_arr4=%u ok=%d/%d cached_impl=%lu lwfree=%lu",
        (unsigned)runnerImplPreallocCount,
        (unsigned)runnerImplArrayPreallocCounts[0],
        runnerImplPoolOk ? 1 : 0,
        runnerImplArrayOk ? 1 : 0,
        (unsigned long)getBulletMlRunnerImplCachedCount(),
        (unsigned long)SRL::Memory::LowWorkRam::GetFreeSpace());

    if (!runnerImplPoolOk || !runnerImplArrayOk) {
      SRL::Logger::LogWarning("[BML-PREALLOC] runner-impl pool FAILED - startup pool targets not fully populated");
    }
  }

  updateLoadingProgress("Loading complete", 100);
  stopLoadingAnimation(); // the title and the game use the slave
  // Before the title or game shows anything, so no frame mixes it with the loading text.
  g_loadingScreen.Clear();
#if HW_DEBUG
  const int hwDebugStage = (HW_DEBUG_ENDLESS_STAGE < STAGE_NUM) ? STAGE_NUM : HW_DEBUG_ENDLESS_STAGE;
  if (hwDebugStage != HW_DEBUG_ENDLESS_STAGE)
  {
    SRL::Logger::LogWarning("[HW_DEBUG] Requested stage %d is not endless; forcing stage %d", HW_DEBUG_ENDLESS_STAGE, hwDebugStage);
  }
  SRL::Logger::LogInfo("[HW_DEBUG] Skipping title/menu and booting directly into endless stage %d", hwDebugStage);
  initGame(hwDebugStage);
  SRL::Logger::LogInfo("[HW_DEBUG] initGame() returned for stage %d", hwDebugStage);
#elif NOIZ2SA_AUTOSTART_STAGE >= 0
  static_assert(NOIZ2SA_AUTOSTART_STAGE < STAGE_NUM + ENDLESS_STAGE_NUM, "NOIZ2SA_AUTOSTART_STAGE out of range");
  SRL::Logger::LogInfo("[MAIN] Autostart: skipping title, starting stage %d", NOIZ2SA_AUTOSTART_STAGE);
  initGame(NOIZ2SA_AUTOSTART_STAGE);
#ifdef SRL_PROFILER
  SRL::Profiler::Reset(); // profile gameplay, not boot/loading (slave is idle here)
#endif
#else
  initTitle();
#endif

  initGamepad(); // not fatal: test rigs boot without a pad, and every use checks it

  SRL::Logger::LogInfo("[MAIN] Main game loop starting");

  gFpsTimes100 = 0u;
  gFpsWindowStartMs = SDL_GetTicks();
  gRenderedFramesInWindow = 0;
  gFpsWindowInitialized = true;

  while (!done)
  {
    // Start toggles pause (WasPressed() is true only on the frame the button goes down).
    // Not polled in HW_DEBUG soak builds.
#if !HW_DEBUG
    if (gamepad && gamepad->IsConnected() && gamepad->WasPressed(SRL::Input::Digital::Button::START))
    {
      if (status == IN_GAME)
      {
        status = PAUSE;
      }
      else if (status == PAUSE)
      {
        status = IN_GAME;
      }
    }
    // X / Y: sound-effect volume down / up. Z: colour theme. C: outline-only background. Any screen.
    if (gamepad && gamepad->IsConnected())
    {
      if (gamepad->WasPressed(SRL::Input::Digital::Button::X)) changeSfxVolume(-1);
      if (gamepad->WasPressed(SRL::Input::Digital::Button::Y)) changeSfxVolume(+1);
      if (gamepad->WasPressed(SRL::Input::Digital::Button::Z)) toggleColorTheme();
      if (gamepad->WasPressed(SRL::Input::Digital::Button::C)) toggleBackgroundOutlines();
    }
#endif

    // Process game logic for calculated frames
    uint32_t phaseStartUs = SDL_GetProfileMicros();
    for (int ticksDue = gameTicksDue(); ticksDue > 0; ticksDue--)
    {
      move();
      tick++;
    }
    uint32_t timeMoveUs = SDL_GetProfileMicros() - phaseStartUs;

    uint32_t timeDrawUs = 0;
    uint32_t timeFlipUs = 0;
    ScreenVdpPerfStats frameVdpStats{};
    {
      phaseStartUs = SDL_GetProfileMicros();
      draw();
      timeDrawUs = SDL_GetProfileMicros() - phaseStartUs;

      phaseStartUs = SDL_GetProfileMicros();
      flipScreen();
      timeFlipUs = SDL_GetProfileMicros() - phaseStartUs;

      consumeScreenVdpPerfStats(&frameVdpStats);

      // Realtime FPS based on rendered frames and elapsed milliseconds.
      // SDL_GetTicks() has stable behavior across emulator/hardware paths.
      {
        const uint32_t nowMs = SDL_GetTicks();

        if (!gFpsWindowInitialized)
        {
          gFpsWindowStartMs = nowMs;
          gRenderedFramesInWindow = 0;
          gFpsWindowInitialized = true;
        }

        gRenderedFramesInWindow++;
        const uint32_t elapsedMs = nowMs - gFpsWindowStartMs;
        if (elapsedMs >= 500u)
        {
          gFpsTimes100 = (uint32_t)(((unsigned long long)gRenderedFramesInWindow * 100000ull) / elapsedMs);
          gFpsWindowStartMs = nowMs;
          gRenderedFramesInWindow = 0;
        }
      }

#if NOIZ2SA_SHOW_FPS
      drawFpsCounter();
#endif
#if NOIZ2SA_SHOW_FREE_HWRAM || NOIZ2SA_SHOW_FREE_LWRAM
      drawMemStats();
#endif
#if NOIZ2SA_SHOW_MEMORY_POOLS
  drawPoolStats();
#endif
    }

    phaseStartUs = SDL_GetProfileMicros();
  #if NOIZ2SA_DISABLE_DOUBLE_BUFFER
    // Bypass synchronized frame swap/wait path for max throughput.
    // Keep input polling active so controls still update.
    SRL::Input::Management::RefreshPeripherals();
    startPlayfieldPrep(); // copies the frame to VRAM
  #else
    // SGL holds each frame to at least SRL_FRAMERATE vblanks; gameTicksDue() keeps game speed.
    {
      synchronizeFrame();
      startPlayfieldPrep(); // after the sync: slSynch() waits for queued slave work
      checkRuntimeAllocs();
      soundTick(); // Pump M68K driver every frame
    }
  #endif
    uint32_t timeSyncUs = SDL_GetProfileMicros() - phaseStartUs;

#if HW_DEBUG || NOIZ2SA_LOG_TO_DEV_CART
    logHeartbeatIfDue();
#endif

    const uint32_t totalUs = timeMoveUs + timeDrawUs + timeFlipUs + timeSyncUs;

    gPerfTraceWindow.totalUs += totalUs;
    gPerfTraceWindow.moveUs += timeMoveUs;
    gPerfTraceWindow.drawUs += timeDrawUs;
    gPerfTraceWindow.flipUs += timeFlipUs;
    gPerfTraceWindow.syncUs += timeSyncUs;
    gPerfTraceWindow.vdpPanelUploadUs += frameVdpStats.panelUploadUs;
    gPerfTraceWindow.vdpFlipPresentUs += frameVdpStats.flipPresentUs;
    gPerfTraceWindow.vdpHwLineUs += frameVdpStats.hwLineUs;
    gPerfTraceWindow.vdpPanelUploadBytes += frameVdpStats.panelUploadBytes;
    gPerfTraceWindow.vdpPlayfieldUploadBytes += frameVdpStats.playfieldUploadBytes;
    gPerfTraceWindow.vdp1BlitUploadUs += frameVdpStats.vdp1BlitUploadUs;
    gPerfTraceWindow.vdp1BlitDrawUs += frameVdpStats.vdp1BlitDrawUs;
    gPerfTraceWindow.peakLineCommands = maxU32(gPerfTraceWindow.peakLineCommands, frameVdpStats.lineCommandsSubmitted);
    gPerfTraceWindow.peakPolygonsSubmitted = maxU32(gPerfTraceWindow.peakPolygonsSubmitted, frameVdpStats.polygonsSubmitted);
    gPerfTraceWindow.vdp1SubmitFailures += frameVdpStats.vdp1SubmitFailures;

    FoePressureStats frameFoeStats{};
    consumeFoePressureStats(&frameFoeStats);
    gPerfTraceWindow.foeTotalCount += frameFoeStats.foeCount;
    gPerfTraceWindow.bulletTotalCount += frameFoeStats.bulletCount;
    gPerfTraceWindow.drawnBulletTotal += frameFoeStats.drawnBullets;
    gPerfTraceWindow.culledBulletTotal += frameFoeStats.culledBullets;
    gPerfTraceWindow.foeBudgetTotal += frameFoeStats.foeBudget;
    gPerfTraceWindow.nonBulletFoeTotal += frameFoeStats.nonBulletFoeCount;
    gPerfTraceWindow.peakFoeCount = maxU32(gPerfTraceWindow.peakFoeCount, frameFoeStats.foeCount);
    gPerfTraceWindow.peakBulletCount = maxU32(gPerfTraceWindow.peakBulletCount, frameFoeStats.bulletCount);
    gPerfTraceWindow.peakNonBulletFoeCount = maxU32(gPerfTraceWindow.peakNonBulletFoeCount, frameFoeStats.nonBulletFoeCount);
    gPerfTraceWindow.peakBossTypeFoeCount = maxU32(gPerfTraceWindow.peakBossTypeFoeCount, frameFoeStats.bossTypeFoeCount);
    gPerfTraceWindow.loopCount++;
    gPerfTraceWindow.renderCount++;
    if (totalUs > kTargetFrameBudgetUs)
    {
      gPerfTraceWindow.overBudgetCount++;
    }
    if (totalUs > (kTargetFrameBudgetUs * 2u))
    {
      gPerfTraceWindow.overDoubleBudgetCount++;
    }
    gPerfTraceWindow.worstTotalUs = maxU32(gPerfTraceWindow.worstTotalUs, totalUs);
    gPerfTraceWindow.worstMoveUs = maxU32(gPerfTraceWindow.worstMoveUs, timeMoveUs);
    gPerfTraceWindow.worstDrawUs = maxU32(gPerfTraceWindow.worstDrawUs, timeDrawUs + timeFlipUs);
    gPerfTraceWindow.worstSyncUs = maxU32(gPerfTraceWindow.worstSyncUs, timeSyncUs);

  }
  quitLast();
}
