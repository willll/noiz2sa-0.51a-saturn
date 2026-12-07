#pragma once

/**
 * Loading screen animation: rotating 3D cubes in the playfield, behind the loading text, drawn by the
 *  slave SH-2 while the master loads. Needs initSDL() (the playfield layer it draws into).
 */

/** @brief Starts the animation on the slave; does nothing in tate. */
void startLoadingAnimation();

/** @brief Stops the animation, waits for the slave and clears what it drew. Call before
 *  anything else uses the slave (initTitle(), initGame()). */
void stopLoadingAnimation();
