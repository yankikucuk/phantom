/*
 * Plays the small test video without a graphics card. Its subtitles must
 * be read in English and in Turkish and show at their times, and a
 * malformed subtitle file must be refused with its line. Played silently,
 * the video follows the time it is given and catches up after a jump;
 * played through a mixer, its sound sets the clock, so after eighteen
 * seconds of mixed sound every picture has been shown and the video has
 * ended.
 */

#include "engine/video/videoPlayer.h"
#include "check.h"
#include "engine/video/videoControls.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PICTURE_COUNT = 540,
    /* The mixer is asked for a sixtieth of a second at a time, as a frame of the window might. */
    FRAMES_PER_STEP = VIDEO_SOUND_RATE / 60,
};

static const char* const VIDEO = PHANTOM_GAME_FOLDER "/videos/tourSmall.webm";
static const char* const ENGLISH = PHANTOM_GAME_FOLDER "/videos/tour.en.srt";
static const char* const TURKISH = PHANTOM_GAME_FOLDER "/videos/tour.tr.srt";

static const uint64_t SECOND = 1000000000ULL;

static void testSubtitles(void) {
    Subtitles subtitles;
    char error[SUBTITLE_ERROR_CAPACITY];
    CHECK(subtitlesLoad(ENGLISH, &subtitles, error, sizeof error));
    CHECK(subtitles.count == 3);
    CHECK(subtitlesAt(&subtitles, SECOND / 2) == NULL);
    CHECK(strcmp(subtitlesAt(&subtitles, 2 * SECOND),
                 "The outpost holds the middle of the plain.") == 0);
    CHECK(subtitlesAt(&subtitles, 5 * SECOND) == NULL);
    CHECK(strcmp(subtitlesAt(&subtitles, 10 * SECOND),
                 "Two enemy tanks are closing in from the east.") == 0);
    subtitlesRelease(&subtitles);
    CHECK(subtitlesLoad(TURKISH, &subtitles, error, sizeof error));
    CHECK(strcmp(subtitlesAt(&subtitles, 7 * SECOND), "İki düşman tankı doğudan yaklaşıyor.") == 0);
    subtitlesRelease(&subtitles);

    const char* broken = PHANTOM_TEST_OUTPUT "/broken.srt";
    FILE* file = fopen(broken, "wb");
    CHECK(file != NULL);
    fputs("1\r\n00:00:01,000 --> 00:00:02,000\r\nGood\r\n\r\n2\r\n00:00:05 --> later\r\nBad\r\n",
          file);
    fclose(file);
    CHECK(!subtitlesLoad(broken, &subtitles, error, sizeof error));
    CHECK(strstr(error, "line 6") != NULL);
    CHECK(!subtitlesLoad(PHANTOM_TEST_OUTPUT "/missing.srt", &subtitles, error, sizeof error));
}

static VideoPlayer* openPlayer(void) {
    char error[VIDEO_ERROR_CAPACITY];
    VideoPlayer* player = videoPlayerOpen(NULL, VIDEO, ENGLISH, 0.0, error, sizeof error);
    if (player == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(player != NULL);
    return player;
}

/* Without its sound playing, the video follows the reported time. */
static void testSilentPlayback(void) {
    VideoPlayer* player = openPlayer();
    CHECK(videoPlayerPicture(player) == NULL);
    videoPlayerAdvance(player, 0.0);
    CHECK(videoPlayerPicturesShown(player) == 1);
    videoPlayerAdvance(player, 5.0);
    uint32_t shown = videoPlayerPicturesShown(player);
    CHECK(shown >= 150 && shown <= 152);
    /* Five seconds lie between the first and the second subtitle. */
    CHECK(videoPlayerSubtitle(player) == NULL);
    for (uint32_t step = 0; step < 14 * 30 && !videoPlayerFinished(player); step++) {
        videoPlayerAdvance(player, 1.0 / 30.0);
    }
    CHECK(videoPlayerFinished(player) && videoPlayerPicturesShown(player) == PICTURE_COUNT);
    videoPlayerClose(player);
}

/* With its sound mixed, the sound sets the clock and the video ends with it. */
static void testPlaybackWithSound(void) {
    VideoPlayer* player = openPlayer();
    Mixer* mixer = malloc(sizeof *mixer);
    CHECK(mixer != NULL);
    mixerCreate(mixer);
    mixerSetStream(mixer, videoPlayerSoundStream(player));
    float frames[FRAMES_PER_STEP * MIXER_CHANNELS];
    uint32_t steps = 0;
    bool subtitleSeen = false;
    while (!videoPlayerFinished(player) && steps < 20 * 60) {
        mixerRender(mixer, frames, FRAMES_PER_STEP);
        /* The reported time is ignored while the sound plays, so a wrong one changes nothing. */
        videoPlayerAdvance(player, 1.0);
        const char* subtitle = videoPlayerSubtitle(player);
        subtitleSeen |= subtitle != NULL && strcmp(subtitle, "Hold the line, commander.") == 0;
        steps++;
    }
    printf("played %u pictures in %u steps of a sixtieth of a second\n",
           videoPlayerPicturesShown(player), steps);
    CHECK(videoPlayerFinished(player) && subtitleSeen);
    CHECK(videoPlayerPicturesShown(player) == PICTURE_COUNT);
    CHECK(steps >= 18 * 60 - 2 && steps <= 18 * 60 + 2);
    mixerSetStream(mixer, (MixerStream){0});
    mixerDestroy(mixer);
    free(mixer);
    videoPlayerClose(player);
}

/* A stream of full-scale frames, which stands for the sound of a video. */
static uint32_t readFullScale(void* owner, float* frames, uint32_t frameCount) {
    (void)owner;
    for (uint32_t sample = 0; sample < frameCount * MIXER_CHANNELS; sample++) {
        frames[sample] = 0.5F;
    }
    return frameCount;
}

/* The mixer plays a stream at the volume of videos and the master volume. */
static void testStreamVolume(void) {
    Mixer* mixer = malloc(sizeof *mixer);
    CHECK(mixer != NULL);
    mixerCreate(mixer);
    mixerSetStream(mixer, (MixerStream){readFullScale, NULL});
    float frames[FRAMES_PER_STEP * MIXER_CHANNELS];
    mixerRender(mixer, frames, FRAMES_PER_STEP);
    float full = frames[(size_t)MIXER_CHANNELS * 10];
    mixer->volumes[SOUND_VIDEO] = 0.5F;
    mixerRender(mixer, frames, FRAMES_PER_STEP);
    float half = frames[(size_t)MIXER_CHANNELS * 10];
    /* The music's volume does not reach the stream. */
    mixer->volumes[SOUND_MUSIC] = 0.0F;
    mixerRender(mixer, frames, FRAMES_PER_STEP);
    CHECK(full > 0.0F && fabsf(half - full / 2.0F) < 1e-4F);
    CHECK(fabsf(frames[(size_t)MIXER_CHANNELS * 10] - half) < 1e-4F);
    mixerSetStream(mixer, (MixerStream){0});
    mixerDestroy(mixer);
    free(mixer);
}

/* Presses one key for one frame and carries out what it asks of the player. */
static bool press(VideoPlayer* player, PlatformKey key) {
    static PlatformInput input;
    input = (PlatformInput){0};
    input.keysPressed[key] = true;
    VideoControls controls = {0};
    VideoKeys keys = {PLATFORM_KEY_SPACE, PLATFORM_KEY_LEFT, PLATFORM_KEY_RIGHT};
    videoControlsRead(&controls, &input, keys);
    return videoControlsApply(&controls, player);
}

/*
 * P pauses a silent video, which then stands still however much time
 * passes, and its sound stream gives silence; the arrows go five seconds
 * ahead and back through the cues, showing the picture there at once; P
 * lets it go on, and Escape and the skip key ask to end it.
 */
static void testControls(void) {
    VideoPlayer* player = openPlayer();
    videoPlayerAdvance(player, 2.0);
    CHECK(!press(player, PLATFORM_KEY_P) && videoPlayerPaused(player));
    uint32_t shown = videoPlayerPicturesShown(player);
    videoPlayerAdvance(player, 3.0);
    CHECK(videoPlayerPicturesShown(player) == shown && videoPlayerTime(player) < 2.01);
    CHECK(!press(player, PLATFORM_KEY_RIGHT));
    CHECK(fabs(videoPlayerTime(player) - 7.0) < 0.01 && videoPlayerPaused(player));
    CHECK(videoPlayerPicturesShown(player) == shown + 1);
    CHECK(!press(player, PLATFORM_KEY_LEFT) && !press(player, PLATFORM_KEY_LEFT));
    CHECK(videoPlayerTime(player) < 0.01);
    CHECK(!press(player, PLATFORM_KEY_P) && !videoPlayerPaused(player));
    videoPlayerAdvance(player, 1.0);
    CHECK(fabs(videoPlayerTime(player) - 1.0) < 0.01);
    CHECK(press(player, PLATFORM_KEY_ESCAPE) && press(player, PLATFORM_KEY_SPACE));
    /* Seeking past the end ends the video. */
    CHECK(videoPlayerSeek(player, 60.0));
    videoPlayerAdvance(player, 0.1);
    CHECK(videoPlayerFinished(player));
    videoPlayerClose(player);

    /* A paused video's stream gives silence and keeps the sound's clock where it is. */
    player = openPlayer();
    float frames[FRAMES_PER_STEP * 2];
    MixerStream stream = videoPlayerSoundStream(player);
    for (uint32_t step = 0; step < 60; step++) {
        CHECK(stream.read(stream.owner, frames, FRAMES_PER_STEP) == FRAMES_PER_STEP);
    }
    double heard = videoPlayerTime(player);
    videoPlayerSetPaused(player, true);
    CHECK(stream.read(stream.owner, frames, FRAMES_PER_STEP) == FRAMES_PER_STEP);
    CHECK(frames[0] == 0.0F && frames[FRAMES_PER_STEP] == 0.0F);
    CHECK(videoPlayerTime(player) == heard && heard > 0.9);
    videoPlayerClose(player);
}

int main(void) {
    testSubtitles();
    testStreamVolume();
    testControls();
    testSilentPlayback();
    testPlaybackWithSound();
    return EXIT_SUCCESS;
}
