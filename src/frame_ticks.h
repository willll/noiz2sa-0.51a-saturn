#pragma once

#include <stdint.h>

/** @brief The arithmetic of gameTicksDue(), apart from its wait for vblanks.
 *
 *  pending is the vblank time owed to the game (INTERVAL_BASE per vblank); the caller
 *  has waited until it covers one frame's ticks (ticksPerFrame * interval). Returns the
 *  ticks to run, kTicksPerFrame, so the ship and bullets move the same distance every
 *  frame, and keeps the rest in pending. With many bullets `interval` grows (PC/GP32
 *  slowdown): like the PC version, which ran one tick per drawn frame and drew fewer
 *  frames, the frame is held for extra vblanks instead of running fewer ticks. At 60 fps
 *  a frame owed one more tick runs it, so the game keeps its speed (the PC version
 *  caught up to 5 frames). Later than that, or at 30 fps, it does not catch up: the game
 *  slows down instead of bullets jumping ahead of the ship, so bullet walls stay
 *  dodgeable. */
inline int takeFrameTicks(uint32_t &pending, int ticksPerFrame, int interval)
{
  const uint32_t cost = (uint32_t)(ticksPerFrame * interval);
  int ticks = ticksPerFrame;
  pending -= cost;
  if (ticksPerFrame == 1 && pending >= cost)
  {
    ticks++;
    pending -= cost;
  }
  if (pending >= (uint32_t)interval)
    pending = 0;
  return ticks;
}
