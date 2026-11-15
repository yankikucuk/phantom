#pragma once

#include "engine/platform/platform.h"
#include "engine/video/videoPlayer.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The keys of a full-screen video: Escape and the skip key end it, P
 * pauses it and lets it go on, and the back and forward keys go five
 * seconds back or ahead through the file's cues. A game passes the keys
 * that its players bound; the strategy interface passes its skip and its
 * scrolling keys, which nothing else needs while a cut-scene covers the
 * game.
 */

enum {
    /* One press of the back or forward key moves the video this far. */
    VIDEO_SEEK_STEP_SECONDS = 5,
};

/* The keys that a video listens to. */
typedef struct VideoKeys {
    PlatformKey skip;
    PlatformKey back;
    PlatformKey forward;
} VideoKeys;

/* What the player asked of a video in one frame or more. */
typedef struct VideoControls {
    bool skip;
    bool togglePause;
    /* Steps of VIDEO_SEEK_STEP_SECONDS, back when negative. */
    int32_t seekSteps;
} VideoControls;

/* Adds the keys pressed in this frame to what was asked before. */
void videoControlsRead(VideoControls* controls, const PlatformInput* input, VideoKeys keys);

/*
 * Pauses or resumes the video and seeks it as asked, and clears the
 * request; it returns whether the player asked to skip the video. A seek
 * that the video cannot do, because its file has no cues, is left out.
 */
bool videoControlsApply(VideoControls* controls, VideoPlayer* player);
