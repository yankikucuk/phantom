#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * A decoded sound in memory, as audio.md decides for sound effects and
 * the voices that are heard often: decoded once while the game loads, so
 * it plays without delay. Every sound is kept at the mixer's rate of
 * 48 kHz in floating point, with one or two channels interleaved.
 *
 * Sounds are read from FLAC and WAV masters, which the engine plays
 * directly during development, and from the Ogg Opus files that the
 * packaging tool makes for released games. The kind of file is told by its
 * extension: .flac, .wav or .opus.
 */

enum {
    SOUND_RATE = 48000,
    SOUND_ERROR_CAPACITY = 256,
};

typedef struct Sound {
    float* samples;
    uint32_t frameCount;
    /* One for mono, two for stereo. */
    uint32_t channels;
} Sound;

/*
 * Decodes a whole sound file. A file at another rate than 48 kHz is
 * resampled with a windowed-sinc filter (resampler.h), whose result the
 * packaging tool also encodes, so masters may be delivered at 44.1 or
 * 96 kHz as well; 48 kHz, the rate of the released Opus files, spares the
 * work. FLAC and WAV masters must be mono or stereo, and opusfile mixes an
 * Opus file with more channels down to stereo. It returns false and writes
 * the reason into the error buffer when the file cannot be read or decoded.
 */
bool soundLoad(const char* path, Sound* sound, char* error, size_t errorCapacity);

/* Frees the samples of a sound. */
void soundRelease(Sound* sound);

/* Tells whether the path ends in an extension that soundLoad reads. */
bool soundIsSupportedFile(const char* path);
