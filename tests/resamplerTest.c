/*
 * Measures the resampler that brings masters to 48 kHz with sines, as
 * docs/decisions/tenthMilestoneAudio.md records. A sine that 48 kHz can
 * hold must come out with distortion and noise (THD+N) far below it and
 * in time with the input; a sine above 24 kHz in a 96 kHz master must not
 * fold back into the audible range; the length must be the input's in
 * 48 kHz frames. Linear interpolation, which the engine used before, is
 * measured beside it to show what the windowed sinc gains.
 */

#include "engine/sound/resampler.h"
#include "check.h"
#include "engine/sound/sound.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static const double TURN = 6.283185307179586;
static const double AMPLITUDE = 0.5;

/* The resampled output, and how many of its frames came out. */
typedef struct Resampled {
    float* samples;
    uint64_t frameCount;
} Resampled;

/* Two seconds of a mono sine at the rate. */
static float* makeSine(uint32_t rate, double frequency, uint64_t* frameCount) {
    *frameCount = (uint64_t)rate * 2;
    float* samples = malloc(sizeof(float) * *frameCount);
    CHECK(samples != NULL);
    for (uint64_t frame = 0; frame < *frameCount; frame++) {
        samples[frame] = (float)(AMPLITUDE * sin(TURN * frequency * (double)frame / rate));
    }
    return samples;
}

/* The way the engine resampled before: linear interpolation between neighbouring frames. */
static Resampled resampleLinearly(const float* samples, uint64_t frameCount, uint32_t rate) {
    Resampled result = {malloc(sizeof(float) * (frameCount * SOUND_RATE / rate + 1)),
                        frameCount * SOUND_RATE / rate};
    CHECK(result.samples != NULL);
    for (uint64_t frame = 0; frame < result.frameCount; frame++) {
        double position = (double)frame * rate / SOUND_RATE;
        uint64_t before = (uint64_t)position;
        uint64_t after = before + 1 < frameCount ? before + 1 : before;
        double share = position - (double)before;
        result.samples[frame] =
            (float)(samples[before] + (samples[after] - samples[before]) * share);
    }
    return result;
}

static Resampled resampleWithSinc(const float* samples, uint64_t frameCount, uint32_t rate) {
    Resampled result = {0};
    CHECK(resampleToMixerRate(samples, frameCount, 1, rate, &result.samples, &result.frameCount));
    CHECK(result.frameCount == frameCount * SOUND_RATE / rate);
    return result;
}

/*
 * Returns, in decibels, the power of what is not the sine of the frequency
 * relative to the sine, over the middle half of the output: the sine's
 * amplitude and phase are fitted first, so only distortion, noise and
 * folded tones count.
 */
static double distortionAndNoise(const Resampled* resampled, double frequency) {
    uint64_t from = resampled->frameCount / 4;
    uint64_t to = resampled->frameCount * 3 / 4;
    double sineSine = 0.0;
    double sineCosine = 0.0;
    double cosineCosine = 0.0;
    double valueSine = 0.0;
    double valueCosine = 0.0;
    for (uint64_t frame = from; frame < to; frame++) {
        double angle = TURN * frequency * (double)frame / SOUND_RATE;
        double value = resampled->samples[frame];
        sineSine += sin(angle) * sin(angle);
        sineCosine += sin(angle) * cos(angle);
        cosineCosine += cos(angle) * cos(angle);
        valueSine += value * sin(angle);
        valueCosine += value * cos(angle);
    }
    double determinant = sineSine * cosineCosine - sineCosine * sineCosine;
    double sineShare = (valueSine * cosineCosine - valueCosine * sineCosine) / determinant;
    double cosineShare = (valueCosine * sineSine - valueSine * sineCosine) / determinant;
    double signal = 0.0;
    double rest = 0.0;
    for (uint64_t frame = from; frame < to; frame++) {
        double angle = TURN * frequency * (double)frame / SOUND_RATE;
        double fitted = sineShare * sin(angle) + cosineShare * cos(angle);
        double difference = resampled->samples[frame] - fitted;
        signal += fitted * fitted;
        rest += difference * difference;
    }
    return 10.0 * log10(rest / signal);
}

/* Returns, in decibels, how far the output lies from the exact sine at 48 kHz, without fitting. */
static double errorAgainstExactSine(const Resampled* resampled, double frequency) {
    double signal = 0.0;
    double error = 0.0;
    for (uint64_t frame = resampled->frameCount / 4; frame < resampled->frameCount * 3 / 4;
         frame++) {
        double exact = AMPLITUDE * sin(TURN * frequency * (double)frame / SOUND_RATE);
        signal += exact * exact;
        error += (resampled->samples[frame] - exact) * (resampled->samples[frame] - exact);
    }
    return 10.0 * log10(error / signal);
}

/* Returns, in decibels relative to the input, the level of what comes out of a sine that 48 kHz
 * cannot hold. */
static double levelPassed(const Resampled* resampled) {
    double power = 0.0;
    uint64_t from = resampled->frameCount / 4;
    uint64_t to = resampled->frameCount * 3 / 4;
    for (uint64_t frame = from; frame < to; frame++) {
        power += (double)resampled->samples[frame] * resampled->samples[frame];
    }
    double inputPower = AMPLITUDE * AMPLITUDE / 2.0;
    return 10.0 * log10(power / (double)(to - from) / inputPower + 1e-30);
}

/* A sine that 48 kHz can hold comes out clean and in time; linear interpolation does far worse. */
static void testAudibleSine(uint32_t rate, double frequency, double linearAtLeast) {
    uint64_t frameCount = 0;
    float* sine = makeSine(rate, frequency, &frameCount);
    Resampled sinc = resampleWithSinc(sine, frameCount, rate);
    Resampled linear = resampleLinearly(sine, frameCount, rate);
    double sincDistortion = distortionAndNoise(&sinc, frequency);
    double linearDistortion = distortionAndNoise(&linear, frequency);
    double sincError = errorAgainstExactSine(&sinc, frequency);
    printf("%5u Hz master, %5.0f Hz sine: THD+N %7.1f dB windowed sinc, %6.1f dB linear; "
           "error against the exact sine %6.1f dB\n",
           rate, frequency, sincDistortion, linearDistortion, sincError);
    CHECK(sincDistortion < -110.0);
    CHECK(linearDistortion > linearAtLeast);
    /* Away from the cutoff the filter's passband is flat and its delay is skipped. */
    CHECK(sincError < -80.0);
    free(sine);
    free(sinc.samples);
    free(linear.samples);
}

/* A tone above 24 kHz in a 96 kHz master must vanish, where linear interpolation folds it back
 * whole. */
static void testFoldedSine(uint32_t rate, double frequency) {
    uint64_t frameCount = 0;
    float* sine = makeSine(rate, frequency, &frameCount);
    Resampled sinc = resampleWithSinc(sine, frameCount, rate);
    Resampled linear = resampleLinearly(sine, frameCount, rate);
    double sincLevel = levelPassed(&sinc);
    double linearLevel = levelPassed(&linear);
    printf("%5u Hz master, %5.0f Hz sine: folded back at %7.1f dB windowed sinc, %6.1f dB linear\n",
           rate, frequency, sincLevel, linearLevel);
    CHECK(sincLevel < -110.0);
    CHECK(linearLevel > -10.0);
    free(sine);
    free(sinc.samples);
    free(linear.samples);
}

/* Stereo keeps its two channels apart, and a refused channel count gives nothing. */
static void testStereoAndRefusals(void) {
    enum { FRAMES = 44100, MIDDLE = 24000 };
    float* stereo = malloc(sizeof(float) * FRAMES * 2);
    CHECK(stereo != NULL);
    for (size_t frame = 0; frame < FRAMES; frame++) {
        stereo[2 * frame] = 0.25F;
        stereo[2 * frame + 1] = -0.25F;
    }
    float* samples = NULL;
    uint64_t frameCount = 0;
    CHECK(resampleToMixerRate(stereo, FRAMES, 2, 44100, &samples, &frameCount));
    CHECK(frameCount == SOUND_RATE);
    CHECK(fabsf(samples[(size_t)2 * MIDDLE] - 0.25F) < 0.0001F);
    CHECK(fabsf(samples[(size_t)2 * MIDDLE + 1] + 0.25F) < 0.0001F);
    free(samples);
    CHECK(!resampleToMixerRate(stereo, FRAMES, 3, 44100, &samples, &frameCount));
    CHECK(samples == NULL && frameCount == 0);
    free(stereo);
}

int main(void) {
    testAudibleSine(44100, 1000.0, -70.0);
    testAudibleSine(44100, 10000.0, -30.0);
    testAudibleSine(44100, 18000.0, -15.0);
    testAudibleSine(22050, 8000.0, -15.0);
    testAudibleSine(96000, 10000.0, -1000.0);
    testFoldedSine(96000, 30000.0);
    testFoldedSine(88200, 40000.0);
    testStereoAndRefusals();
    return EXIT_SUCCESS;
}
