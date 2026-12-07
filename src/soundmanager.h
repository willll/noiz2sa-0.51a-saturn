/*
 * $Id: soundmanager.h,v 1.1.1.1 2002/11/03 11:08:24 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

#pragma once

/** @brief Shuts down the audio subsystem and releases loaded sounds. */
void closeSound();
/** @brief Initialises the audio subsystem. */
void initSound();
/** @brief Loads BGM and sound effect assets from disc. */
void loadSounds();
/**
 * @brief Starts playing a background music track.
 * @param idx Track index.
 */
void playMusic(int idx);
/** Music indices of the free tracks stages 6-10 play at random (after the original seven). */
#define EXTRA_MUSIC_FIRST 7
#define EXTRA_MUSIC_NUM 8
/** @brief Preloads deferred PCM chunks immediately to avoid CDDA interruption by runtime CD data reads. */
void preloadChunksNow();
/** @brief Fades out the currently playing music. */
void fadeMusic();
/** @brief Stops the currently playing music immediately. */
void stopMusic();
/**
 * @brief Plays a sound effect chunk.
 * @param idx Chunk index.
 */
void playChunk(int idx);
/** Volumes run from 0 (silent) to MAX_VOLUME, the SCSP's 3-bit level. Saved with the options. */
#define MAX_VOLUME 7
extern int sfxVolume, musicVolume;
/** @brief Raises or lowers the sound-effect volume by delta and plays a sample at the new level. */
void changeSfxVolume(int delta);
/** @brief Sets the music volume (clamped to 0..MAX_VOLUME). */
void setMusicVolume(int volume);
/** @brief Advances sound playback state for the current frame. */
void soundTick();
