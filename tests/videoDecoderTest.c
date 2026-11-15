/*
 * Decodes the test videos of the proving ground. The small video must give
 * every one of its 540 pictures in order of time, at its size and with
 * plausible brightness, and eighteen seconds of sound; files that are no
 * WebM video must be refused. The 1080p video is decoded completely, and
 * the test prints how many of its pictures dav1d decodes per second, which
 * tells whether the portable build of dav1d keeps up with playback.
 */

#include "engine/video/videoDecoder.h"
#include "check.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum {
    PICTURE_COUNT = 540,
    SOUND_BLOCK = 4800,
};

static const char* const SMALL = PHANTOM_GAME_FOLDER "/videos/tourSmall.webm";
static const char* const LARGE = PHANTOM_GAME_FOLDER "/videos/tour.webm";

static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static VideoDecoder* openVideo(const char* path) {
    char error[VIDEO_ERROR_CAPACITY];
    VideoDecoder* decoder = videoDecoderOpen(path, error, sizeof error);
    if (decoder == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(decoder != NULL);
    return decoder;
}

/* The mean brightness of the middle row of a picture. */
static uint32_t middleBrightness(const VideoPicture* picture) {
    CHECK(picture->width > 0);
    const uint8_t* row = picture->planes[0] + (picture->height / 2) * picture->strides[0];
    uint32_t total = 0;
    for (uint32_t column = 0; column < picture->width; column++) {
        total += row[column];
    }
    return total / picture->width;
}

static void testSmallVideo(void) {
    VideoDecoder* decoder = openVideo(SMALL);
    VideoInfo info = videoDecoderInfo(decoder);
    CHECK(info.width == 480 && info.hasSound);
    CHECK(info.duration > 17000000000ULL && info.duration < 19000000000ULL);
    VideoPicture picture;
    uint32_t count = 0;
    uint64_t lastTime = 0;
    bool ordered = true;
    while (videoDecoderNextPicture(decoder, &picture)) {
        ordered &= count == 0 || picture.time > lastTime;
        lastTime = picture.time;
        if (count == PICTURE_COUNT / 2) {
            uint32_t brightness = middleBrightness(&picture);
            CHECK(brightness > 60 && brightness < 220);
            CHECK(picture.width == info.width && picture.planes[1] != NULL);
        }
        count++;
    }
    CHECK(ordered && count == PICTURE_COUNT);
    CHECK(lastTime > 17800000000ULL && lastTime < 18000000000ULL);
    float frames[SOUND_BLOCK * 2];
    uint64_t soundFrames = 0;
    uint32_t read = 0;
    while ((read = videoDecoderReadSound(decoder, frames, SOUND_BLOCK)) > 0) {
        soundFrames += read;
    }
    printf("small video: %u pictures, %.3f seconds of sound\n", count,
           (double)soundFrames / VIDEO_SOUND_RATE);
    CHECK(soundFrames > 17ULL * VIDEO_SOUND_RATE && soundFrames <= 19ULL * VIDEO_SOUND_RATE);
    videoDecoderClose(decoder);
}

/* Sound read before the pictures must not lose any picture packets on the way. */
static void testSoundFirst(void) {
    VideoDecoder* decoder = openVideo(SMALL);
    float frames[SOUND_BLOCK * 2];
    for (uint32_t block = 0; block < 40; block++) {
        CHECK(videoDecoderReadSound(decoder, frames, SOUND_BLOCK) == SOUND_BLOCK);
    }
    VideoPicture picture;
    uint32_t count = 0;
    while (videoDecoderNextPicture(decoder, &picture)) {
        count++;
    }
    CHECK(count == PICTURE_COUNT);
    videoDecoderClose(decoder);
}

static void testRefusals(void) {
    char error[VIDEO_ERROR_CAPACITY];
    CHECK(videoDecoderOpen(PHANTOM_GAME_FOLDER "/videos/missing.webm", error, sizeof error) ==
          NULL);
    CHECK(videoDecoderOpen(PHANTOM_FIXTURE_FOLDER "/sounds/tone.flac", error, sizeof error) ==
          NULL);
}

static void measureLargeVideo(void) {
    VideoDecoder* decoder = openVideo(LARGE);
    VideoInfo info = videoDecoderInfo(decoder);
    CHECK(info.width == 1920 && info.height == 1080);
    VideoPicture picture;
    uint32_t count = 0;
    double start = secondsNow();
    while (videoDecoderNextPicture(decoder, &picture)) {
        count++;
    }
    double seconds = secondsNow() - start;
    printf("1080p video: %u pictures in %.2f seconds, %.0f pictures per second\n", count, seconds,
           (double)count / seconds);
    CHECK(count == PICTURE_COUNT);
    videoDecoderClose(decoder);
}

int main(void) {
    testSmallVideo();
    testSoundFirst();
    testRefusals();
    measureLargeVideo();
    return EXIT_SUCCESS;
}
