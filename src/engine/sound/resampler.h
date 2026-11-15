#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Brings decoded samples to the mixer's rate of 48 kHz, for masters that
 * were recorded at another rate. It uses the Speex resampler that the
 * vendored libopusenc carries, at its highest quality (10): a windowed-sinc
 * filter of 256 taps that low-passes below the lower of the two Nyquist
 * frequencies, so nothing folds back when a master is brought down from
 * 96 kHz and no images appear when it is brought up from 44.1 kHz. A sine
 * comes out with distortion and noise more than 130 dB below it, where
 * linear interpolation reached only 20 dB at 10 kHz.
 * docs/decisions/tenthMilestoneAudio.md records the comparison with linear
 * interpolation and SDL's resampler.
 *
 * It works on a whole sound at once, as sounds are decoded while the game
 * loads and by the packaging tool, so its cost of a few tens of
 * milliseconds per second of stereo is paid once.
 */

/*
 * Resamples interleaved mono or stereo samples from the rate to 48 kHz.
 * The result holds frameCount * 48000 / rate frames, lined up in time with
 * the input: the filter's delay is skipped at the start and its tail
 * flushed at the end. The caller frees *resampled. It returns false when
 * memory runs out or the resampler refuses the rate or channels.
 */
bool resampleToMixerRate(const float* samples, uint64_t frameCount, uint32_t channels,
                         uint32_t rate, float** resampled, uint64_t* resampledCount);
