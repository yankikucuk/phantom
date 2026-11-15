#pragma once

#include "engine/platform/graphics.h"
#include "engine/sound/mixer.h"
#include "engine/video/subtitles.h"
#include "engine/video/videoDecoder.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Plays a video: it decodes the pictures in time, uploads the picture that
 * is due to the graphics card and hands the sound to the mixer through a
 * stream, as cinematicVideo.md decides. The sound is the clock: the
 * picture that shows is the one whose time the sound has reached, so the
 * two stay together even when frames take long. A video without sound,
 * or whose sound is not played, follows the time that the caller reports.
 *
 * Videos lie outside the simulation, so nothing here changes the game.
 */
typedef struct VideoPlayer VideoPlayer;

/*
 * Opens a video to play. The platform receives the pictures, and without
 * one, as in headless runs and tests, the pictures are only decoded. The
 * subtitles are read from their path, which may be NULL or name a file that
 * does not exist, in which case the video shows none. The latency is how
 * long the sound that the mixer has taken waits before it is heard, which
 * the clock subtracts. It returns NULL and writes the reason into the error
 * buffer when the video cannot be opened.
 */
VideoPlayer* videoPlayerOpen(Platform* platform, const char* videoPath, const char* subtitlePath,
                             double soundLatency, char* error, size_t errorCapacity);

/* Closes the video. Whoever plays its sound stream must stop it first. */
void videoPlayerClose(VideoPlayer* player);

/*
 * Returns the stream of the video's sound for the mixer. While it plays,
 * the sound sets the clock; a video whose stream is never played follows
 * the time of videoPlayerAdvance.
 */
MixerStream videoPlayerSoundStream(VideoPlayer* player);

/*
 * Moves the video on by the seconds that passed and shows the picture that
 * is due, skipping pictures when the video fell behind.
 */
void videoPlayerAdvance(VideoPlayer* player, double seconds);

/* Tells whether every picture has been shown and the sound has ended. */
bool videoPlayerFinished(const VideoPlayer* player);

/* Returns the picture on the graphics card, or NULL before the first or without a platform. */
const GraphicsVideo* videoPlayerPicture(const VideoPlayer* player);

/* Returns the size of the video's pictures in pixels. */
void videoPlayerSize(const VideoPlayer* player, uint32_t* width, uint32_t* height);

/* Returns the subtitle that shows now, or NULL. */
const char* videoPlayerSubtitle(const VideoPlayer* player);

/* Returns how many pictures have been shown, which tests and headless runs report. */
uint32_t videoPlayerPicturesShown(const VideoPlayer* player);

/* Returns the time of the video now, in seconds. */
double videoPlayerTime(const VideoPlayer* player);
