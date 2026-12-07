/*
 * $Id: rand.c,v 1.1.1.1 2002/11/03 11:08:24 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/**
 * Make random number.
 *
 * @version $Revision: 1.1.1.1 $
 */
#include <srl.hpp> // Smpc_Status
#include "SDL.h"
#include "rand.h"

static unsigned int multiplier = 8513;
static unsigned int addend = 179;

/** @brief Advances the pseudo-random generator and returns the next value. */
unsigned int nextRandInt(unsigned int *v) {
  *v = *v * multiplier + addend;
  return *v;
}

unsigned int timeSeed() {
  // SRL refreshes Smpc_Status every v-blank. BCD fields, used as raw bits.
  const SmpcDateTime &rtc = Smpc_Status->rtc;
  return SDL_GetTicks() + rtc.year * 3221u + rtc.month * 1009u + rtc.date * 541u + rtc.hour * 97u +
         rtc.minute * 13u + rtc.second;
}
