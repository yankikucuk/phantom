#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Decodes cinematic videos, as cinematicVideo.md decides: WebM files with
 * AV1 pictures and Opus sound, read by nestegg, decoded by dav1d and by
 * libopus. The decoder reads the file as it goes, so a long video never
 * sits in memory. Pictures come out in their order with their time, in
 * 4:2:0 planes of 8 bits or, for high-bit-depth video, of 10 or 12 bits in
 * two bytes per sample, which the graphics card turns into colours. The
 * sound comes out as stereo frames at 48 kHz, as much as the player asks.
 *
 * A transparent video carries its opacity as a second AV1 stream in the
 * BlockAdditional of every picture, with the BlockAddID 1 and the track's
 * AlphaMode set, the way that WebM carries the alpha of VP8 and VP9
 * (docs/decisions/tenthMilestoneVideo.md, item 7). The opacity is the
 * brightness plane of that stream and comes out as a fourth plane.
 *
 * The file interleaves pictures and sound. Asking for one may read
 * packets of the other, which the decoder keeps until they are wanted.
 */
typedef struct VideoDecoder VideoDecoder;

enum {
    VIDEO_ERROR_CAPACITY = 256,
    VIDEO_SOUND_RATE = 48000,
    /* Brightness, the two colour differences and the opacity of a transparent video. */
    VIDEO_PLANE_COUNT = 4,
};

/* What a video holds. */
typedef struct VideoInfo {
    uint32_t width;
    uint32_t height;
    /* The length of the video in nanoseconds, or zero when the file does not say. */
    uint64_t duration;
    bool hasSound;
    /* The bits of every sample, 8, 10 or 12; above 8 a sample takes two bytes. */
    uint32_t bitDepth;
    /* Whether the samples use the full range of their bits rather than the limited range of TV. */
    bool fullRange;
    /* Whether the pictures carry an opacity, and whether it uses the full range of its bits. */
    bool hasAlpha;
    bool alphaFullRange;
    /* Whether the file has cues, which videoDecoderSeek needs. */
    bool canSeek;
} VideoInfo;

/*
 * A decoded picture: a plane of brightness at full size, two planes of
 * colour at half the width and height and, in a transparent video, a
 * plane of opacity at full size, each with the bytes from one row to the
 * next. The opacity is NULL in an opaque video, and also when a picture
 * of the opacity stream is missing, in which case the last one stays. A
 * sample takes one byte at 8 bits and two otherwise. The picture stays
 * valid until the next picture is asked for or the decoder seeks.
 */
typedef struct VideoPicture {
    uint32_t width;
    uint32_t height;
    const uint8_t* planes[VIDEO_PLANE_COUNT];
    ptrdiff_t strides[VIDEO_PLANE_COUNT];
    /* The time at which the picture is shown, in nanoseconds from the start. */
    uint64_t time;
} VideoPicture;

/*
 * Opens a video. It returns NULL and writes the reason into the error
 * buffer when the file cannot be read, is no WebM file, holds no AV1
 * pictures, or holds pictures that are not 4:2:0 at 8, 10 or 12 bits,
 * which is what the engine plays.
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

/*
 * Goes to the time, in nanoseconds from the start. The file's cues lead to
 * the last key picture at or before the time; dav1d and libopus are
 * flushed, and the pictures and the sound before the time are decoded and
 * dropped, so the next picture is the first whose time is at or after it
 * and the sound starts exactly at it. A time past the end leaves nothing
 * to decode. It returns false when the file has no cues or nestegg cannot
 * find or reach the cue; without cues the decoder stays where it was.
 */
bool videoDecoderSeek(VideoDecoder* decoder, uint64_t time);

/*
 * Lets dav1d use the hand-written assembly that the processor supports,
 * as it does by default, or only its portable C. It applies to decoders
 * opened afterwards; tests use it to show that both give the same
 * pictures, and to measure what the assembly gains.
 */
void videoDecoderUseAssembly(bool used);
