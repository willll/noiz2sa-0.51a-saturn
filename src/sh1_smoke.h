/**
 * The smoke layer on the CD block's SH-1 (sh1/smoke-module.c): the original game's drifting,
 * fading smoke behind the fragments, at half the playfield's resolution, two frames late. It needs
 * the disc's SH-1 extension, which a Fenrir runs (Sega-Saturn-CDblock-SH1-Demo's firmware);
 * anywhere else sh1SmokeStart() fails and the game draws no smoke, as before.
 *
 * Per frame, after the sync: the master sends the fragments just drawn and starts the next job,
 * then the get of the last job's layer; the slave reads it from the data port into buf, and the
 * master ends it before drawing. A job has a whole frame; the smoke shows two frames behind its
 * fragments. Every CD-block command comes from the master.
 */
#pragma once

#include <stdint.h>

/** @brief Boot, once every CD file is loaded and before any music: the SH-1 firmware turned on
 *  and the module loaded. False, and no smoke, when the SH-1 is not there. */
bool sh1SmokeStart();

/** @brief Master, right before the slave's playfield prep: once the job out is done, sends the
 *  fragments just drawn, starts the next job and the get of the finished one's layer. */
void sh1SmokeBeginFrame();

/** @brief Either CPU, in the playfield prep: reads an open get from the data port, then draws the
 *  smoke into buf (LAYER_WIDTH x LAYER_HEIGHT). False when there is none: buf is left as it is. */
bool sh1SmokeFill(uint8_t *buf);

/** @brief Master, once the prep is done: ends the open get, if any. */
void sh1SmokeEndTransfer();

/** @brief Master, before any other CD-block command (music, file reads): waits for the prep and
 *  ends an open get, as no other command may come during one. */
void sh1SmokeQuiesce();
