/*
 * Decodes the test videos of the proving ground. The small video must give
 * every one of its 540 pictures in order of time, at its size and with
 * plausible brightness, and eighteen seconds of sound; files that are no
 * WebM video must be refused. A 10-bit video must come out in samples of
 * two bytes that use more than 8 bits, and a transparent video with an
 * opacity for every picture, opaque in the middle of its disc and clear in
 * the corner. Seeking must give the same pictures, opacities and sound as
 * decoding from the start to the same time, which shows that dav1d and
 * libopus were flushed. dav1d's assembly must give the same pictures as
 * its portable C, byte for byte. The 1080p video is decoded completely
 * both ways, and the test prints how many pictures per second each
 * decodes.
 */

#include "engine/video/videoDecoder.h"
#include "check.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum {
    PICTURE_COUNT = 540,
    FORMAT_PICTURE_COUNT = 60,
    SOUND_BLOCK = 4800,
};

static const char* const SMALL = PHANTOM_GAME_FOLDER "/videos/tourSmall.webm";
static const char* const LARGE = PHANTOM_GAME_FOLDER "/videos/tour.webm";
static const char* const DEEP = PHANTOM_FIXTURE_FOLDER "/videos/deepColor.webm";
static const char* const TRANSPARENT = PHANTOM_FIXTURE_FOLDER "/videos/transparent.webm";
static const uint64_t SECOND = 1000000000ULL;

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
    CHECK(info.width == 480 && info.hasSound && info.bitDepth == 8 && info.canSeek);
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

/* Returns the sample of a plane at a place, of one byte or of two. */
static uint32_t sampleAt(const VideoPicture* picture, uint32_t plane, uint32_t x, uint32_t y,
                         uint32_t bitDepth) {
    const uint8_t* row = picture->planes[plane] + (ptrdiff_t)y * picture->strides[plane];
    if (bitDepth == 8) {
        return row[x];
    }
    const uint16_t* wide = (const uint16_t*)(const void*)row;
    return wide[x];
}

/* Folds every sample of the picture's planes into a checksum, FNV-1a over the rows' bytes. */
static uint64_t pictureChecksum(const VideoPicture* picture, uint32_t bitDepth) {
    uint64_t checksum = 1469598103934665603ULL;
    uint32_t bytes = bitDepth > 8 ? 2 : 1;
    for (uint32_t plane = 0; plane < VIDEO_PLANE_COUNT; plane++) {
        if (picture->planes[plane] == NULL) {
            continue;
        }
        bool half = plane == 1 || plane == 2;
        uint32_t width = (half ? picture->width / 2 : picture->width) * bytes;
        uint32_t height = half ? picture->height / 2 : picture->height;
        for (uint32_t y = 0; y < height; y++) {
            const uint8_t* row = picture->planes[plane] + (ptrdiff_t)y * picture->strides[plane];
            for (uint32_t x = 0; x < width; x++) {
                checksum = (checksum ^ row[x]) * 1099511628211ULL;
            }
        }
    }
    return checksum;
}

static void testDeepColor(void) {
    VideoDecoder* decoder = openVideo(DEEP);
    VideoInfo info = videoDecoderInfo(decoder);
    CHECK(info.bitDepth == 10 && !info.fullRange && !info.hasAlpha && info.hasSound);
    CHECK(info.width == 320 && info.height == 180 && info.canSeek);
    VideoPicture picture;
    uint32_t count = 0;
    bool finerThanEightBits = false;
    uint32_t brightest = 0;
    while (videoDecoderNextPicture(decoder, &picture)) {
        for (uint32_t x = 0; x < picture.width; x++) {
            uint32_t sample = sampleAt(&picture, 0, x, picture.height / 2, info.bitDepth);
            finerThanEightBits |= sample % 4 != 0;
            brightest = sample > brightest ? sample : brightest;
        }
        count++;
    }
    /* The brightness rises from code 64 to 940, which only 10 bits hold. */
    CHECK(count == FORMAT_PICTURE_COUNT && finerThanEightBits);
    CHECK(brightest > 900 && brightest <= 1023);
    float frames[SOUND_BLOCK * 2];
    uint64_t soundFrames = 0;
    uint32_t read = 0;
    while ((read = videoDecoderReadSound(decoder, frames, SOUND_BLOCK)) > 0) {
        soundFrames += read;
    }
    CHECK(soundFrames > VIDEO_SOUND_RATE * 19ULL / 10);
    CHECK(soundFrames <= VIDEO_SOUND_RATE * 21ULL / 10);
    videoDecoderClose(decoder);
}

static void testTransparent(void) {
    VideoDecoder* decoder = openVideo(TRANSPARENT);
    VideoInfo info = videoDecoderInfo(decoder);
    CHECK(info.hasAlpha && info.alphaFullRange && info.bitDepth == 8 && !info.hasSound);
    VideoPicture picture;
    uint32_t count = 0;
    while (videoDecoderNextPicture(decoder, &picture)) {
        CHECK(picture.planes[3] != NULL);
        if (count == 0) {
            /* The disc stands in the middle at the start, and the corners are clear. */
            CHECK(sampleAt(&picture, 3, 160, 90, 8) > 240);
            CHECK(sampleAt(&picture, 3, 4, 4, 8) < 16);
        }
        count++;
    }
    CHECK(count == FORMAT_PICTURE_COUNT);
    videoDecoderClose(decoder);
}

/* An opaque video has no opacity plane, so the graphics card gets none. */
static void testOpaqueHasNoOpacity(void) {
    VideoDecoder* decoder = openVideo(SMALL);
    VideoPicture picture;
    CHECK(videoDecoderNextPicture(decoder, &picture));
    CHECK(picture.planes[3] == NULL && !videoDecoderInfo(decoder).hasAlpha);
    videoDecoderClose(decoder);
}

/* Reads and drops the sound up to the frame, in blocks. */
static void skipSound(VideoDecoder* decoder, uint64_t frames) {
    float block[SOUND_BLOCK * 2];
    while (frames > 0) {
        uint32_t wanted = frames < SOUND_BLOCK ? (uint32_t)frames : SOUND_BLOCK;
        CHECK(videoDecoderReadSound(decoder, block, wanted) == wanted);
        frames -= wanted;
    }
}

/*
 * Decodes from the start to the first picture at or after the time and
 * returns its checksum; with a buffer, it also reads a block of the sound
 * from the time.
 */
static uint64_t decodeFromStart(const char* path, uint64_t time, float* sound) {
    VideoDecoder* decoder = openVideo(path);
    uint32_t bitDepth = videoDecoderInfo(decoder).bitDepth;
    VideoPicture picture;
    do {
        CHECK(videoDecoderNextPicture(decoder, &picture));
    } while (picture.time < time);
    uint64_t checksum = pictureChecksum(&picture, bitDepth);
    if (sound != NULL) {
        skipSound(decoder, time * VIDEO_SOUND_RATE / SECOND);
        CHECK(videoDecoderReadSound(decoder, sound, SOUND_BLOCK) == SOUND_BLOCK);
    }
    videoDecoderClose(decoder);
    return checksum;
}

/* Returns the largest difference between two blocks of stereo sound. */
static float largestDifference(const float* first, const float* second) {
    float largest = 0.0F;
    for (uint32_t sample = 0; sample < SOUND_BLOCK * 2; sample++) {
        float difference = first[sample] - second[sample];
        difference = difference < 0.0F ? -difference : difference;
        largest = difference > largest ? difference : largest;
    }
    return largest;
}

/*
 * Seeks into the middle of a group of pictures, after reading on from the
 * start, and compares the picture and the sound with a decode from the
 * start. libopus starts again from a reset state at the cluster before the
 * time and has converged by the time, so the sound equals the sound decoded
 * from the start within rounding.
 */
static void testSeek(const char* path, uint64_t time, bool withSound) {
    float expectedSound[SOUND_BLOCK * 2];
    uint64_t expected = decodeFromStart(path, time, withSound ? expectedSound : NULL);

    VideoDecoder* decoder = openVideo(path);
    uint32_t bitDepth = videoDecoderInfo(decoder).bitDepth;
    VideoPicture picture;
    for (uint32_t number = 0; number < 20; number++) {
        CHECK(videoDecoderNextPicture(decoder, &picture));
    }
    float sound[SOUND_BLOCK * 2];
    if (withSound) {
        CHECK(videoDecoderReadSound(decoder, sound, SOUND_BLOCK) == SOUND_BLOCK);
    }
    CHECK(videoDecoderSeek(decoder, time));
    CHECK(videoDecoderNextPicture(decoder, &picture));
    CHECK(picture.time >= time && picture.time < time + SECOND / 25);
    CHECK(pictureChecksum(&picture, bitDepth) == expected);
    if (withSound) {
        CHECK(videoDecoderReadSound(decoder, sound, SOUND_BLOCK) == SOUND_BLOCK);
        float largest = largestDifference(sound, expectedSound);
        printf("seek to %.2f s: largest difference of the sound %g\n", (double)time / 1e9,
               (double)largest);
        CHECK(largest < 1e-3F);
    }
    videoDecoderClose(decoder);
}

/* Seeking back to the start plays the video again from its first picture. */
static void testSeekToStart(void) {
    VideoDecoder* decoder = openVideo(SMALL);
    VideoPicture picture;
    while (videoDecoderNextPicture(decoder, &picture)) {
    }
    CHECK(videoDecoderSeek(decoder, 0));
    uint32_t count = 0;
    while (videoDecoderNextPicture(decoder, &picture)) {
        count++;
    }
    CHECK(count == PICTURE_COUNT);
    videoDecoderClose(decoder);
}

/* Decodes every picture of a video and folds the pictures' checksums into one. */
static uint64_t videoChecksum(const char* path) {
    VideoDecoder* decoder = openVideo(path);
    uint32_t bitDepth = videoDecoderInfo(decoder).bitDepth;
    VideoPicture picture;
    uint64_t checksum = 0;
    while (videoDecoderNextPicture(decoder, &picture)) {
        checksum = checksum * 31 + pictureChecksum(&picture, bitDepth);
    }
    videoDecoderClose(decoder);
    return checksum;
}

static void testAssemblyMatchesPortable(void) {
    const char* const paths[] = {SMALL, DEEP, TRANSPARENT};
    for (size_t number = 0; number < sizeof paths / sizeof paths[0]; number++) {
        videoDecoderUseAssembly(true);
        uint64_t assembled = videoChecksum(paths[number]);
        videoDecoderUseAssembly(false);
        uint64_t portable = videoChecksum(paths[number]);
        videoDecoderUseAssembly(true);
        CHECK(assembled == portable);
    }
}

/* Returns how many pictures of the 1080p video dav1d decodes per second. */
static double measureLargeVideo(void) {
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
    CHECK(count == PICTURE_COUNT);
    videoDecoderClose(decoder);
    return (double)count / seconds;
}

static void measureAssembly(void) {
    double assembled = measureLargeVideo();
    videoDecoderUseAssembly(false);
    double portable = measureLargeVideo();
    videoDecoderUseAssembly(true);
    printf("1080p video: %.0f pictures per second with the assembly, %.0f in portable C\n",
           assembled, portable);
}

int main(void) {
    testSmallVideo();
    testSoundFirst();
    testRefusals();
    testDeepColor();
    testTransparent();
    testOpaqueHasNoOpacity();
    testSeek(SMALL, 7 * SECOND + SECOND / 2, true);
    testSeek(DEEP, SECOND + SECOND / 4, true);
    testSeek(TRANSPARENT, SECOND + SECOND / 2, false);
    testSeekToStart();
    testAssemblyMatchesPortable();
    measureAssembly();
    return EXIT_SUCCESS;
}
