#include <stdio.h>

#include "noiz2sa.h"
#include "frame_ticks.h"

static int g_failed = 0;

#define EXPECT_EQ(a, b)                                                                   \
  do                                                                                      \
  {                                                                                       \
    const long _a = (long)(a);                                                            \
    const long _b = (long)(b);                                                            \
    if (_a != _b)                                                                         \
    {                                                                                     \
      printf("EXPECT_EQ failed at line %d: %s = %ld, expected %ld\n", __LINE__, #a, _a, _b); \
      g_failed++;                                                                         \
    }                                                                                     \
  } while (0)

/** Runs takeFrameTicks() for `vblanks` vblanks, each frame taking frameVblanks vblanks
 *  of work before it waits, as gameTicksDue() does; returns the ticks run. */
static int simulate(int ticksPerFrame, int interval, int frameVblanks, int vblanks)
{
  uint32_t pending = 0;
  int ticks = 0;
  int elapsed = 0;
  while (elapsed < vblanks)
  {
    pending += frameVblanks * INTERVAL_BASE;
    elapsed += frameVblanks;
    while (pending < (uint32_t)(ticksPerFrame * interval)) // the wait
    {
      pending += INTERVAL_BASE;
      elapsed++;
    }
    ticks += takeFrameTicks(pending, ticksPerFrame, interval);
  }
  return ticks;
}

static void test_60fps_on_time_runs_one_tick()
{
  uint32_t pending = INTERVAL_BASE;
  EXPECT_EQ(takeFrameTicks(pending, 1, INTERVAL_BASE), 1);
  EXPECT_EQ(pending, 0);
}

static void test_60fps_one_vblank_late_catches_up()
{
  uint32_t pending = 2 * INTERVAL_BASE;
  EXPECT_EQ(takeFrameTicks(pending, 1, INTERVAL_BASE), 2);
  EXPECT_EQ(pending, 0);
}

static void test_60fps_two_vblanks_late_drops_the_rest()
{
  uint32_t pending = 3 * INTERVAL_BASE;
  EXPECT_EQ(takeFrameTicks(pending, 1, INTERVAL_BASE), 2);
  EXPECT_EQ(pending, 0); // not run next frame: bullets would jump
}

static void test_30fps_never_catches_up()
{
  uint32_t pending = 3 * INTERVAL_BASE; // a 30 fps frame one vblank late
  EXPECT_EQ(takeFrameTicks(pending, 2, INTERVAL_BASE), 2);
  EXPECT_EQ(pending, 0);
}

static void test_slowdown_keeps_part_of_a_tick()
{
  uint32_t pending = 2 * INTERVAL_BASE; // interval 24: a tick costs 1.5 vblanks
  EXPECT_EQ(takeFrameTicks(pending, 1, 24), 1);
  EXPECT_EQ(pending, 8); // carried to the next frame
}

static void test_ticks_per_second()
{
  // 60 vblanks = 1 s: 60 ticks at full speed, 60 * 16 / interval with the PC slowdown.
  EXPECT_EQ(simulate(1, INTERVAL_BASE, 1, 600), 600);
  EXPECT_EQ(simulate(1, 24, 1, 600), 400);
  EXPECT_EQ(simulate(1, 32, 1, 600), 300);
  EXPECT_EQ(simulate(2, INTERVAL_BASE, 2, 600), 600);
  // Frames taking 2 vblanks at 60 fps: the catch-up keeps full speed.
  EXPECT_EQ(simulate(1, INTERVAL_BASE, 2, 600), 600);
  // Frames taking 3 vblanks: one tick is dropped each frame, the game slows down.
  EXPECT_EQ(simulate(1, INTERVAL_BASE, 3, 600), 400);
}

extern "C" int logic_test_main()
{
  test_60fps_on_time_runs_one_tick();
  test_60fps_one_vblank_late_catches_up();
  test_60fps_two_vblanks_late_drops_the_rest();
  test_30fps_never_catches_up();
  test_slowdown_keeps_part_of_a_tick();
  test_ticks_per_second();
  if (g_failed != 0)
  {
    printf("Frame ticks unit tests FAILED: %d assertion(s).\n", g_failed);
    printf("***UT_END***\n");
    return 1;
  }
  printf("Frame ticks unit tests PASSED.\n");
  printf("***UT_END***\n");
  return 0;
}
