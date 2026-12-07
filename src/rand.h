/*
 * $Id: rand.h,v 1.1.1.1 2002/11/03 11:08:24 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/** @brief Advances the pseudo-random sequence and returns the next value. */
unsigned int nextRandInt(unsigned int *v);
/**
 * @brief A seed for the time-based random sequences: milliseconds since boot, salted with the
 * RTC's date and time so it also changes from one power-on to the next.
 */
unsigned int timeSeed();
