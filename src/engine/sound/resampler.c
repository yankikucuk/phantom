#include "engine/sound/resampler.h"

#include "engine/sound/sound.h"

#include <speex_resampler.h>

#include <stdlib.h>
#include <string.h>

enum {
    /* The Speex resampler's highest quality: 256 taps, Kaiser window, about 130 dB of rejection. */
    RESAMPLER_QUALITY = 10,
    /* Silence is fed in blocks of this many frames to flush the filter's tail. */
    FLUSH_BLOCK = 256,
    /* Sounds are mono or stereo. */
    MAX_CHANNELS = 2,
};

/*
 * Feeds the input to the resampler in pieces that its 32-bit counts can
 * hold and returns how many output frames came out, at most the capacity.
 */
static uint64_t feedInput(SpeexResamplerState* state, const float* samples, uint64_t frameCount,
                          uint32_t channels, float* output, uint64_t capacity) {
    uint64_t consumed = 0;
    uint64_t produced = 0;
    while (consumed < frameCount && produced < capacity) {
        uint64_t inputLeft = frameCount - consumed;
        uint64_t outputLeft = capacity - produced;
        spx_uint32_t inputCount = inputLeft > UINT32_MAX ? UINT32_MAX : (spx_uint32_t)inputLeft;
        spx_uint32_t outputCount = outputLeft > UINT32_MAX ? UINT32_MAX : (spx_uint32_t)outputLeft;
        speex_resampler_process_interleaved_float(state, samples + consumed * channels, &inputCount,
                                                  output + produced * channels, &outputCount);
        if (inputCount == 0 && outputCount == 0) {
            break;
        }
        consumed += inputCount;
        produced += outputCount;
    }
    return produced;
}

/*
 * Feeds silence until the filter has given the last frames that the input
 * owes, up to the capacity, and returns the count of frames given in all.
 */
static uint64_t flushTail(SpeexResamplerState* state, uint32_t channels, float* output,
                          uint64_t produced, uint64_t capacity) {
    float silence[FLUSH_BLOCK * MAX_CHANNELS];
    memset(silence, 0, sizeof silence);
    /* The filter holds at most its length of input, so this many blocks always empty it. */
    uint32_t blocks = (uint32_t)speex_resampler_get_input_latency(state) / FLUSH_BLOCK + 2;
    for (uint32_t block = 0; block < blocks && produced < capacity; block++) {
        spx_uint32_t inputCount = FLUSH_BLOCK;
        uint64_t outputLeft = capacity - produced;
        spx_uint32_t outputCount = outputLeft > UINT32_MAX ? UINT32_MAX : (spx_uint32_t)outputLeft;
        speex_resampler_process_interleaved_float(state, silence, &inputCount,
                                                  output + produced * channels, &outputCount);
        produced += outputCount;
    }
    return produced;
}

bool resampleToMixerRate(const float* samples, uint64_t frameCount, uint32_t channels,
                         uint32_t rate, float** resampled, uint64_t* resampledCount) {
    *resampled = NULL;
    *resampledCount = 0;
    if (channels == 0 || channels > MAX_CHANNELS || rate == 0) {
        return false;
    }
    uint64_t capacity = frameCount * SOUND_RATE / rate;
    float* output = calloc((size_t)(capacity * channels + 1), sizeof(float));
    int error = RESAMPLER_ERR_SUCCESS;
    SpeexResamplerState* state =
        output != NULL ? speex_resampler_init(channels, rate, SOUND_RATE, RESAMPLER_QUALITY, &error)
                       : NULL;
    if (state == NULL) {
        free(output);
        return false;
    }
    /* Without this the output would start with the filter's delay of silence. */
    speex_resampler_skip_zeros(state);
    uint64_t produced = feedInput(state, samples, frameCount, channels, output, capacity);
    /* Any frame that the filter still could not give stays silent, as calloc cleared it. */
    flushTail(state, channels, output, produced, capacity);
    speex_resampler_destroy(state);
    *resampled = output;
    *resampledCount = capacity;
    return true;
}
