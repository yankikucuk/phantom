#include "engine/sound/sound.h"

#include <dr_flac.h>
#include <dr_wav.h>
#include <opusfile.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Samples as a decoder gives them, before they are brought to the mixer's rate. */
typedef struct Decoded {
    float* samples;
    uint64_t frameCount;
    uint32_t channels;
    uint32_t rate;
} Decoded;

static bool fail(char* error, size_t errorCapacity, const char* path, const char* message) {
    snprintf(error, errorCapacity, "%s: %s", path, message);
    return false;
}

static bool endsWith(const char* text, const char* ending) {
    size_t length = strlen(text);
    size_t endingLength = strlen(ending);
    return length >= endingLength && strcmp(text + length - endingLength, ending) == 0;
}

bool soundIsSupportedFile(const char* path) {
    return endsWith(path, ".flac") || endsWith(path, ".wav") || endsWith(path, ".opus");
}

/* Copies samples that a dr_libs decoder allocated into memory of Phantom's own. */
static bool takeSamples(Decoded* decoded, float* samples, uint64_t frameCount, uint32_t channels,
                        uint32_t rate) {
    size_t count = (size_t)frameCount * channels;
    decoded->samples = samples != NULL ? malloc(sizeof(float) * (count > 0 ? count : 1)) : NULL;
    if (decoded->samples != NULL) {
        memcpy(decoded->samples, samples, sizeof(float) * count);
    }
    decoded->frameCount = frameCount;
    decoded->channels = channels;
    decoded->rate = rate;
    return decoded->samples != NULL;
}

static bool decodeFlac(const char* path, Decoded* decoded) {
    unsigned int channels = 0;
    unsigned int rate = 0;
    drflac_uint64 frameCount = 0;
    float* samples =
        drflac_open_file_and_read_pcm_frames_f32(path, &channels, &rate, &frameCount, NULL);
    bool taken = takeSamples(decoded, samples, frameCount, channels, rate);
    drflac_free(samples, NULL);
    return taken;
}

static bool decodeWav(const char* path, Decoded* decoded) {
    unsigned int channels = 0;
    unsigned int rate = 0;
    drwav_uint64 frameCount = 0;
    float* samples =
        drwav_open_file_and_read_pcm_frames_f32(path, &channels, &rate, &frameCount, NULL);
    bool taken = takeSamples(decoded, samples, frameCount, channels, rate);
    drwav_free(samples, NULL);
    return taken;
}

/*
 * Decodes an Ogg Opus file, which is always at 48 kHz. A mono file stays
 * mono, and opusfile mixes a file with more channels down to stereo.
 */
static bool decodeOpus(const char* path, Decoded* decoded) {
    OggOpusFile* file = op_open_file(path, NULL);
    if (file == NULL) {
        return false;
    }
    uint32_t channels = op_channel_count(file, -1) == 1 ? 1 : 2;
    ogg_int64_t total = op_pcm_total(file, -1);
    float* samples = total >= 0 ? malloc(sizeof(float) * ((size_t)total * channels + 1)) : NULL;
    uint64_t frames = 0;
    while (samples != NULL && frames < (uint64_t)total) {
        float* at = samples + frames * channels;
        int capacity = (int)(((uint64_t)total - frames) * channels);
        int read = channels == 1 ? op_read_float(file, at, capacity, NULL)
                                 : op_read_float_stereo(file, at, capacity);
        if (read <= 0) {
            break;
        }
        frames += (uint64_t)read;
    }
    op_free(file);
    *decoded = (Decoded){samples, frames, channels, SOUND_RATE};
    return samples != NULL;
}

/* Brings the decoded samples to the mixer's rate by linear interpolation. */
static bool resample(Decoded* decoded) {
    if (decoded->rate == SOUND_RATE || decoded->frameCount == 0) {
        return true;
    }
    uint64_t frameCount = decoded->frameCount * SOUND_RATE / decoded->rate;
    float* samples = malloc(sizeof(float) * (size_t)(frameCount * decoded->channels + 1));
    if (samples == NULL) {
        return false;
    }
    for (uint64_t frame = 0; frame < frameCount; frame++) {
        double position = (double)frame * decoded->rate / SOUND_RATE;
        uint64_t before = (uint64_t)position;
        uint64_t after = before + 1 < decoded->frameCount ? before + 1 : before;
        float share = (float)(position - (double)before);
        for (uint32_t channel = 0; channel < decoded->channels; channel++) {
            float first = decoded->samples[before * decoded->channels + channel];
            float second = decoded->samples[after * decoded->channels + channel];
            samples[frame * decoded->channels + channel] = first + (second - first) * share;
        }
    }
    free(decoded->samples);
    decoded->samples = samples;
    decoded->frameCount = frameCount;
    decoded->rate = SOUND_RATE;
    return true;
}

bool soundLoad(const char* path, Sound* sound, char* error, size_t errorCapacity) {
    *sound = (Sound){0};
    Decoded decoded = {0};
    bool read = false;
    if (endsWith(path, ".flac")) {
        read = decodeFlac(path, &decoded);
    } else if (endsWith(path, ".wav")) {
        read = decodeWav(path, &decoded);
    } else if (endsWith(path, ".opus")) {
        read = decodeOpus(path, &decoded);
    } else {
        return fail(error, errorCapacity, path, "only .flac, .wav and .opus files can be played");
    }
    if (!read) {
        free(decoded.samples);
        return fail(error, errorCapacity, path, "the sound cannot be read or decoded");
    }
    if (decoded.channels < 1 || decoded.channels > 2 || decoded.frameCount > UINT32_MAX) {
        free(decoded.samples);
        return fail(error, errorCapacity, path, "a sound must have one or two channels");
    }
    if (!resample(&decoded)) {
        free(decoded.samples);
        return fail(error, errorCapacity, path, "there is not enough memory for the sound");
    }
    *sound = (Sound){decoded.samples, (uint32_t)decoded.frameCount, decoded.channels};
    return true;
}

void soundRelease(Sound* sound) {
    free(sound->samples);
    *sound = (Sound){0};
}
