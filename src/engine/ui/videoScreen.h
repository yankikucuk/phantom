#pragma once

#include "engine/platform/platform.h"
#include "engine/ui/screenRenderer.h"
#include "engine/video/videoControls.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Plays a video over the whole window outside a game, such as the intro
 * of a game before its menus: the picture as a cut-scene with its
 * subtitles, drawn by a screen renderer, and its sound through a mixer and
 * a sound card of its own. The video's keys work as in a cut-scene
 * (videoControls.h). Any game needs this, so it belongs to the engine.
 * The screen is driven frame by frame, so tests can play it without a
 * window of their own; videoScreenPlay runs the frames in a window.
 */
typedef struct VideoScreen VideoScreen;

/* What the video screen plays and how loud. */
typedef struct VideoScreenSettings {
    const char* videoPath;
    /* The subtitles, or NULL or a missing file for none. */
    const char* subtitlePath;
    /* The master volume and the volume of videos, each a percent. */
    uint32_t masterVolume;
    uint32_t videoVolume;
    VideoKeys keys;
    /* Whether the sound plays through the sound card; tests play silently. */
    bool withSound;
} VideoScreenSettings;

/* How a run of the video screen ended. */
typedef enum VideoScreenEnd {
    /* The video played to its end or was skipped. */
    VIDEO_SCREEN_DONE,
    /* The video could not be opened; the reason was printed. */
    VIDEO_SCREEN_FAILED,
    /* The window was closed while the video played. */
    VIDEO_SCREEN_CLOSED,
} VideoScreenEnd;

/*
 * Opens the video and, when asked and a sound card exists, its sound. It
 * returns NULL and prints the reason when the video cannot be opened.
 * Without a sound card the video plays silently by the clock of the frames.
 */
VideoScreen* videoScreenOpen(Platform* platform, ScreenRenderer* renderer,
                             const VideoScreenSettings* settings);

/*
 * Plays one frame: carries out the keys of the input, moves the video on
 * by the seconds and draws it. It returns false once the video has ended
 * or was skipped, and then draws nothing.
 */
bool videoScreenFrame(VideoScreen* screen, const PlatformInput* input, double seconds);

/* Tells whether the video is paused, which the P key toggles. */
bool videoScreenPaused(const VideoScreen* screen);

/* Stops the sound and closes the video. */
void videoScreenClose(VideoScreen* screen);

/* Plays the video in the window until it ends, the player skips it or the window is closed. */
VideoScreenEnd videoScreenPlay(Platform* platform, ScreenRenderer* renderer,
                               const VideoScreenSettings* settings);
