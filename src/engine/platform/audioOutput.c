#include "engine/platform/audioOutput.h"

#include "engine/platform/platformState.h"

#include <SDL3/SDL.h>

#include <stdlib.h>

struct AudioOutput {
    SDL_AudioStream* stream;
    uint32_t channels;
};

AudioOutput* audioOutputOpen(uint32_t sampleRate, uint32_t channels) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        platformPrintError("starting the audio");
        return NULL;
    }
    AudioOutput* output = calloc(1, sizeof *output);
    SDL_AudioSpec spec = {SDL_AUDIO_F32, (int)channels, (int)sampleRate};
    if (output != NULL) {
        output->channels = channels;
        output->stream =
            SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    }
    if (output == NULL || output->stream == NULL || !SDL_ResumeAudioStreamDevice(output->stream)) {
        platformPrintError("opening the audio device");
        if (output != NULL) {
            SDL_DestroyAudioStream(output->stream);
            free(output);
        }
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return NULL;
    }
    return output;
}

uint32_t audioOutputDeviceChannels(void) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        return 2;
    }
    SDL_AudioSpec spec = {0};
    bool known = SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return known && spec.channels > 0 ? (uint32_t)spec.channels : 2;
}

void audioOutputClose(AudioOutput* output) {
    if (output == NULL) {
        return;
    }
    SDL_DestroyAudioStream(output->stream);
    free(output);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

uint32_t audioOutputQueuedFrames(const AudioOutput* output) {
    int bytes = SDL_GetAudioStreamQueued(output->stream);
    return bytes > 0 ? (uint32_t)bytes / (uint32_t)(sizeof(float) * output->channels) : 0;
}

bool audioOutputPush(AudioOutput* output, const float* samples, uint32_t frameCount) {
    int bytes = (int)((size_t)frameCount * output->channels * sizeof(float));
    return SDL_PutAudioStreamData(output->stream, samples, bytes);
}
