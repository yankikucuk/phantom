#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * The sound card, through SDL's audio streams. The engine mixes its sound
 * on the main thread and pushes the mixed samples here, keeping a short
 * stretch of them queued, so no audio thread ever touches the engine's
 * data and no locks are needed. Samples are 32-bit floating point,
 * interleaved by channel.
 */
typedef struct AudioOutput AudioOutput;

/*
 * Opens the default playback device for the given rate and number of
 * channels. It returns NULL and prints the reason when there is no device,
 * and the game then runs without sound. The caller releases it with
 * audioOutputClose before the platform.
 */
AudioOutput* audioOutputOpen(uint32_t sampleRate, uint32_t channels);

/*
 * Returns how many channels the default playback device has, so the mixer
 * can choose its layout, or two when that cannot be told.
 */
uint32_t audioOutputDeviceChannels(void);

/* Stops the sound and releases the device. A NULL output is allowed and does nothing. */
void audioOutputClose(AudioOutput* output);

/* Returns how many frames wait to be played. */
uint32_t audioOutputQueuedFrames(const AudioOutput* output);

/* Queues frames for playing. It returns false when the device refused them. */
bool audioOutputPush(AudioOutput* output, const float* samples, uint32_t frameCount);
