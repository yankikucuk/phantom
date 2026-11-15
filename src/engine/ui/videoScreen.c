#include "engine/ui/videoScreen.h"

#include "engine/platform/audioOutput.h"
#include "engine/sound/mixer.h"
#include "engine/ui/videoPanel.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    /* The sound card keeps about sixty milliseconds queued, mixed in blocks of ten. */
    QUEUED_FRAMES = SOUND_RATE * 60 / 1000,
    BLOCK_FRAMES = SOUND_RATE / 100,
};

/* The sound queued for the sound card is heard this long after the mixer has taken it. */
static const double SOUND_LATENCY = 0.06;
static const double NANOSECONDS_PER_SECOND = 1e9;
static const Color BLACK = {0, 0, 0, 255};

struct VideoScreen {
    Platform* platform;
    ScreenRenderer* renderer;
    VideoKeys keys;
    VideoControls controls;
    VideoPlayer* player;
    /* The sound card, or NULL to play silently, and the mixer that pulls the video's sound. */
    AudioOutput* output;
    Mixer mixer;
    PanelList panel;
};

/* Keeps the sound card's queue filled from the mixer, which pulls the video's sound. */
static void pumpSound(VideoScreen* screen) {
    if (screen->output == NULL) {
        return;
    }
    float block[BLOCK_FRAMES * MIXER_CHANNELS];
    while (audioOutputQueuedFrames(screen->output) < QUEUED_FRAMES) {
        mixerRender(&screen->mixer, block, BLOCK_FRAMES);
        if (!audioOutputPush(screen->output, block, BLOCK_FRAMES)) {
            return;
        }
    }
}

static void drawVideo(VideoScreen* screen) {
    int width = 0;
    int height = 0;
    platformWindowSize(screen->platform, &width, &height);
    InterfaceVideo video = {.picture = videoPlayerPicture(screen->player),
                            .subtitle = videoPlayerSubtitle(screen->player),
                            .paused = videoPlayerPaused(screen->player)};
    videoPlayerSize(screen->player, &video.width, &video.height);
    panelClear(&screen->panel);
    videoPanelDescribeCutscene(&screen->panel, screenRendererFonts(screen->renderer), (float)width,
                               (float)height, &video);
    screenRendererDraw(screen->renderer, &screen->panel, BLACK);
}

VideoScreen* videoScreenOpen(Platform* platform, ScreenRenderer* renderer,
                             const VideoScreenSettings* settings) {
    VideoScreen* screen = calloc(1, sizeof *screen);
    if (screen == NULL) {
        fprintf(stderr, "phantom: there is not enough memory for the video\n");
        return NULL;
    }
    screen->platform = platform;
    screen->renderer = renderer;
    screen->keys = settings->keys;
    mixerCreate(&screen->mixer);
    screen->mixer.master = (float)settings->masterVolume / 100.0F;
    screen->mixer.volumes[SOUND_VIDEO] = (float)settings->videoVolume / 100.0F;
    screen->output = settings->withSound ? audioOutputOpen(SOUND_RATE, MIXER_CHANNELS) : NULL;
    char error[VIDEO_ERROR_CAPACITY];
    screen->player =
        videoPlayerOpen(platform, settings->videoPath, settings->subtitlePath,
                        screen->output != NULL ? SOUND_LATENCY : 0.0, error, sizeof error);
    if (screen->player == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
        videoScreenClose(screen);
        return NULL;
    }
    if (screen->output != NULL) {
        mixerSetStream(&screen->mixer, videoPlayerSoundStream(screen->player));
    }
    return screen;
}

bool videoScreenFrame(VideoScreen* screen, const PlatformInput* input, double seconds) {
    videoControlsRead(&screen->controls, input, screen->keys);
    bool skipped = videoControlsApply(&screen->controls, screen->player);
    pumpSound(screen);
    videoPlayerAdvance(screen->player, seconds);
    if (skipped || videoPlayerFinished(screen->player)) {
        return false;
    }
    drawVideo(screen);
    return true;
}

bool videoScreenPaused(const VideoScreen* screen) {
    return videoPlayerPaused(screen->player);
}

/* Stops the sound first, because the mixer pulls from the video, then frees the rest. */
void videoScreenClose(VideoScreen* screen) {
    if (screen == NULL) {
        return;
    }
    mixerSetStream(&screen->mixer, (MixerStream){0});
    audioOutputClose(screen->output);
    videoPlayerClose(screen->player);
    mixerDestroy(&screen->mixer);
    free(screen);
}

VideoScreenEnd videoScreenPlay(Platform* platform, ScreenRenderer* renderer,
                               const VideoScreenSettings* settings) {
    VideoScreen* screen = videoScreenOpen(platform, renderer, settings);
    if (screen == NULL) {
        return VIDEO_SCREEN_FAILED;
    }
    VideoScreenEnd end = VIDEO_SCREEN_CLOSED;
    PlatformInput input = {0};
    uint64_t lastTime = platformNanoseconds();
    while (platformPollEvents(platform, &input)) {
        uint64_t now = platformNanoseconds();
        double seconds = (double)(now - lastTime) / NANOSECONDS_PER_SECOND;
        lastTime = now;
        if (!videoScreenFrame(screen, &input, seconds)) {
            end = VIDEO_SCREEN_DONE;
            break;
        }
    }
    videoScreenClose(screen);
    return end;
}
