/*
 * $Id: foecommand.h,v 1.2 2003/08/10 04:09:46 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/**
 * Foe commands data.
 *
 * @version $Revision: 1.2 $
 */
#pragma once

#include <cstddef>

struct foe;  // Forward declaration

#include "bulletml_binary/bulletmlparser_blb.hpp"
#include "bulletml_binary/bulletmlrunner.hpp"

/** @brief Converts a fixed-point value to a legacy integer scaled by the given factor. */
inline int fxpToLegacyScaledInt(Fxp value, int scale)
{
  // PC truncates toward zero ((int) cast). The 1/32 bias absorbs Fxp error,
  // so 0.01 * 400 (3.998 in Fxp) still gives 4 like PC's double.
  // shortcut: a PC result within 1/32 below an integer rounds up; never seen to matter.
  const int64_t scaledRaw = static_cast<int64_t>(value.RawValue()) * scale;
  if (scaledRaw >= 0)
  {
    return static_cast<int>((scaledRaw + 0x800) >> 16);
  }
  return -static_cast<int>(((-scaledRaw) + 0x800) >> 16);
}

class FoeCommand : public BulletMLRunner {
 public:
  /** @brief Creates a command runner bound to a BulletML parser. */
  FoeCommand(BulletMLParserBLB* parser, struct foe* f);
  /** @brief Creates a command runner bound to an existing BulletML state. */
  FoeCommand(BulletMLState* state, struct foe* f);

  /** @brief Releases the command runner. */
  virtual ~FoeCommand();

  /** @brief Returns the current bullet direction in BulletML space. */
  virtual Fxp getBulletDirection();
  /** @brief Returns the aim direction toward the player. */
  virtual Fxp getAimDirection();
  /** @brief Returns the current bullet speed. */
  virtual Fxp getBulletSpeed();
  /** @brief Returns the default bullet speed. */
  virtual Fxp getDefaultSpeed();
  /** @brief Returns the current BulletML rank value. */
  virtual Fxp getRank();
  /** @brief BulletML's $rand: a random value in [0, 1). */
  virtual Fxp getRand();
  /** @brief Spawns a simple bullet without extra state. */
  virtual void createSimpleBullet(Fxp direction, Fxp speed);
  /** @brief Spawns a bullet using a supplied BulletML state. */
  virtual void createBullet(BulletMLState* state, Fxp direction, Fxp speed);
  /** @brief Returns the current frame tick used by BulletML commands. */
  virtual int getTurn();
  /** @brief Removes the current foe from the field. */
  virtual void doVanish();
  
  /** @brief Changes the foe direction. */
  virtual void doChangeDirection(Fxp d);
  /** @brief Changes the foe speed. */
  virtual void doChangeSpeed(Fxp s);
  /** @brief Applies an X-axis acceleration. */
  virtual void doAccelX(Fxp ax);
  /** @brief Applies a Y-axis acceleration. */
  virtual void doAccelY(Fxp ay);
  /** @brief Returns the current bullet X speed. */
  virtual Fxp getBulletSpeedX();
  /** @brief Returns the current bullet Y speed. */
  virtual Fxp getBulletSpeedY();

 private:
  struct foe *foe;
};

FoeCommand* createFoeCommand(BulletMLParserBLB* parser, struct foe* f);
FoeCommand* createFoeCommand(BulletMLState* state, struct foe* f);
void destroyFoeCommand(FoeCommand*& cmd);
void preallocateFoeCommandPool(std::size_t count);
std::size_t getFoeCommandCachedCount();




