#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Decodes cinematic videos, as cinematicVideo.md decides: WebM files with
 * AV1 pictures and Opus sound, read by nestegg, decoded by dav1d and by
 * libopus. The decoder reads the file as it goes, so a long video never
 * sits in memory. Pictures come out in their order with their time, in
 * 8-bit 4:2:0 planes that the graphics card turns into colours, and the
 * sound comes out as stereo frames at 48 kHz, as much as the player asks.
 *
 * The file interleaves pictures and sound. Asking for one may read
 * packets of the other, which the decoder keeps until they are wanted.
 */
typedef struct VideoDecoder VideoDecoder;

enum {
    VIDEO_ERROR_CAPACITY = 256,
    VIDEO_SOUND_RATE = 48000,
};

/* What a video holds. */
typedef struct VideoInfo {
    uint32_t width;
    uint32_t height;
    /* The length of the video in nanoseconds, or zero when the file does not say. */
    uint64_t duration;
    bool hasSound;
} VideoInfo;

/*
 * A decoded picture: a plane of brightness at full size and two planes of
 * colour at half the width and height, each with the bytes from one row
 * to the next. It stays valid until the next picture is asked for.
 */
typedef struct VideoPicture {
    uint32_t width;
    uint32_t height;
    const uint8_t* planes[3];
    ptrdiff_t strides[3];
    /* The time at which the picture is shown, in nanoseconds from the start. */
    uint64_t time;
} VideoPicture;

/*
 * Opens a video. It returns NULL and writes the reason into the error
 * buffer when the file cannot be read, is no WebM file, holds no AV1
 * pictures, or holds pictures that are not 8-bit 4:2:0, which is what the
 * engine plays.
 */
VideoDecoder* videoDecoderOpen(const char* path, char* error, size_t errorCapacity);

/* Closes the file and frees the decoder. */
void videoDecoderClose(VideoDecoder* decoder);

/* Returns what the video holds. */
VideoInfo videoDecoderInfo(const VideoDecoder* decoder);

/*
 * Decodes the next picture. It returns false at the end of the video or
 * when the pictures cannot be decoded any further.
 */
bool videoDecoderNextPicture(VideoDecoder* decoder, VideoPicture* picture);

/*
 * Writes up to the given number of stereo frames of the sound and returns
 * how many it wrote, fewer only at the end of the video. A video without
 * sound gives none.
 */
uint32_t videoDecoderReadSound(VideoDecoder* decoder, float* frames, uint32_t frameCount);
