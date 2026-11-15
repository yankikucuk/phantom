#include "engine/sound/mixer.h"

#include <math.h>
#include <string.h>

enum {
    /* The music is read and added in blocks of this many frames. */
    MUSIC_BLOCK = 1024,
};

/* Two starts of the same sound within this many world units count as the same place. */
static const float MERGE_DISTANCE = 3.0F;

/* Beyond the listener's reach a sound fades out over this many times the reach. */
static const float FADE_REACHES = 2.0F;

static const float QUARTER_TURN = 1.57079632679F;

void mixerCreate(Mixer* mixer) {
    memset(mixer, 0, sizeof *mixer);
    for (uint32_t category = 0; category < SOUND_CATEGORY_COUNT; category++) {
        mixer->volumes[category] = 1.0F;
    }
    mixer->master = 1.0F;
    mixer->listener.reach = 1.0F;
}

void mixerDestroy(Mixer* mixer) {
    musicStreamClose(mixer->music);
    musicStreamClose(mixer->fadingMusic);
    mixer->music = NULL;
    mixer->fadingMusic = NULL;
    mixer->voiceCount = 0;
}

void mixerSetStream(Mixer* mixer, MixerStream stream) {
    mixer->stream = stream;
}

void mixerSetMusic(Mixer* mixer, MusicStream* music) {
    musicStreamClose(mixer->music);
    musicStreamClose(mixer->fadingMusic);
    mixer->music = music;
    mixer->fadingMusic = NULL;
}

void mixerFadeToMusic(Mixer* mixer, MusicStream* music, uint32_t frames) {
    if (mixer->music == NULL || frames == 0) {
        mixerSetMusic(mixer, music);
        return;
    }
    musicStreamClose(mixer->fadingMusic);
    mixer->fadingMusic = mixer->music;
    mixer->music = music;
    mixer->fadeLength = frames;
    mixer->fadePosition = 0;
}

void mixerPlacedGains(const Listener* listener, float x, float y, float* left, float* right) {
    float reach = listener->reach > 0.0F ? listener->reach : 1.0F;
    float acrossX = x - listener->x;
    float acrossY = y - listener->y;
    float pan = fmaxf(-1.0F, fminf(1.0F, acrossX / reach));
    float distance = sqrtf(acrossX * acrossX + acrossY * acrossY);
    float fade = 1.0F;
    if (distance > reach) {
        fade = fmaxf(0.0F, 1.0F - (distance - reach) / (FADE_REACHES * reach));
    }
    /* A constant-power pan keeps a sound equally loud as it moves across the view. */
    float angle = (pan + 1.0F) * QUARTER_TURN / 2.0F;
    *left = cosf(angle) * fade;
    *right = sinf(angle) * fade;
}

/* Tells whether the same sound already started a moment ago at nearly the same place. */
static bool repeatsJustStarted(const Mixer* mixer, const SoundStart* start) {
    for (uint32_t number = 0; number < mixer->voiceCount; number++) {
        const MixerVoice* voice = &mixer->voices[number];
        if (voice->start.sound != start->sound || voice->start.placed != start->placed ||
            mixer->clock - voice->startedAt > MIXER_MERGE_FRAMES) {
            continue;
        }
        float apartX = voice->start.x - start->x;
        float apartY = voice->start.y - start->y;
        if (!start->placed || apartX * apartX + apartY * apartY < MERGE_DISTANCE * MERGE_DISTANCE) {
            return true;
        }
    }
    return false;
}

/* Returns the voice that is closest to its end, which gives way when every voice is in use. */
static uint32_t voiceNearestEnd(const Mixer* mixer) {
    uint32_t chosen = 0;
    uint32_t leastLeft = UINT32_MAX;
    for (uint32_t number = 0; number < mixer->voiceCount; number++) {
        const MixerVoice* voice = &mixer->voices[number];
        uint32_t left = voice->start.sound->frameCount - voice->cursor;
        if (left < leastLeft) {
            leastLeft = left;
            chosen = number;
        }
    }
    return chosen;
}

bool mixerPlay(Mixer* mixer, const SoundStart* start) {
    if (start->sound == NULL || start->sound->frameCount == 0 || repeatsJustStarted(mixer, start)) {
        return false;
    }
    uint32_t slot = mixer->voiceCount;
    if (slot == MIXER_MAX_VOICES) {
        slot = voiceNearestEnd(mixer);
    } else {
        mixer->voiceCount++;
    }
    mixer->voices[slot] = (MixerVoice){*start, 0, mixer->clock};
    return true;
}

/* Writes the gains of a voice for each channel, before the master volume. */
static void voiceGains(const Mixer* mixer, const MixerVoice* voice, float* left, float* right) {
    float volume = voice->start.volume * mixer->volumes[voice->start.category];
    if (!voice->start.placed) {
        *left = volume;
        *right = volume;
        return;
    }
    mixerPlacedGains(&mixer->listener, voice->start.x, voice->start.y, left, right);
    *left *= volume;
    *right *= volume;
}

/* Tells whether the first voice matters more than the second: a higher priority, then louder. */
static bool mattersMore(const MixerVoice* first, float firstLoudness, const MixerVoice* second,
                        float secondLoudness) {
    if (first->start.priority != second->start.priority) {
        return first->start.priority > second->start.priority;
    }
    return firstLoudness > secondLoudness;
}

/*
 * Chooses the voices that are heard, at most MIXER_AUDIBLE of them, by
 * keeping a short list in order and inserting each voice where it belongs.
 */
static uint32_t chooseAudible(const Mixer* mixer, uint32_t* chosen) {
    float loudness[MIXER_AUDIBLE];
    uint32_t count = 0;
    for (uint32_t number = 0; number < mixer->voiceCount; number++) {
        const MixerVoice* voice = &mixer->voices[number];
        float left = 0.0F;
        float right = 0.0F;
        voiceGains(mixer, voice, &left, &right);
        float loud = fmaxf(left, right);
        if (loud <= 0.0F) {
            continue;
        }
        uint32_t place = count;
        while (place > 0 &&
               mattersMore(voice, loud, &mixer->voices[chosen[place - 1]], loudness[place - 1])) {
            place--;
        }
        if (place == MIXER_AUDIBLE) {
            continue;
        }
        uint32_t last = count < MIXER_AUDIBLE ? count : MIXER_AUDIBLE - 1;
        memmove(&chosen[place + 1], &chosen[place], sizeof(uint32_t) * (last - place));
        memmove(&loudness[place + 1], &loudness[place], sizeof(float) * (last - place));
        chosen[place] = number;
        loudness[place] = loud;
        count += count < MIXER_AUDIBLE;
    }
    return count;
}

/* Adds one voice into the frames, a mono sound to both sides and a stereo sound side by side. */
static void addVoice(const Mixer* mixer, const MixerVoice* voice, float* frames,
                     uint32_t frameCount) {
    float left = 0.0F;
    float right = 0.0F;
    voiceGains(mixer, voice, &left, &right);
    const Sound* sound = voice->start.sound;
    uint32_t available = sound->frameCount - voice->cursor;
    uint32_t count = frameCount < available ? frameCount : available;
    const float* samples = sound->samples + (size_t)voice->cursor * sound->channels;
    for (size_t frame = 0; frame < count; frame++) {
        float first = samples[frame * sound->channels];
        float second = sound->channels == 2 ? samples[frame * 2 + 1] : first;
        frames[2 * frame] += first * left;
        frames[2 * frame + 1] += second * right;
    }
}

/*
 * Returns the gain of the music fading in at the frame of a crossfade; the
 * music fading out takes the other half of the quarter turn, so the sum of
 * their powers stays one.
 */
static float fadeInGain(uint32_t position, uint32_t length) {
    float share = length > 0 ? (float)position / (float)length : 1.0F;
    return sinf(fminf(share, 1.0F) * QUARTER_TURN);
}

/*
 * Adds a music stream's next frames with the gain of each frame, which a
 * crossfade gives: rising for the music that fades in, falling for the
 * other; outside a crossfade every frame has full gain.
 */
static void addMusicStream(MusicStream* music, float* frames, uint32_t frameCount, float volume,
                           const Mixer* mixer, bool fadingIn) {
    float block[MUSIC_BLOCK * MIXER_CHANNELS];
    for (uint32_t done = 0; done < frameCount; done += MUSIC_BLOCK) {
        uint32_t count = frameCount - done < MUSIC_BLOCK ? frameCount - done : MUSIC_BLOCK;
        musicStreamRead(music, block, count);
        for (uint32_t frame = 0; frame < count; frame++) {
            float gain = 1.0F;
            if (mixer->fadingMusic != NULL) {
                float in = fadeInGain(mixer->fadePosition + done + frame, mixer->fadeLength);
                gain = fadingIn ? in : cosf(asinf(in));
            }
            for (uint32_t channel = 0; channel < MIXER_CHANNELS; channel++) {
                uint32_t sample = frame * MIXER_CHANNELS + channel;
                frames[done * MIXER_CHANNELS + sample] += block[sample] * volume * gain;
            }
        }
    }
}

static void addMusic(Mixer* mixer, float* frames, uint32_t frameCount) {
    float volume = mixer->volumes[SOUND_MUSIC];
    addMusicStream(mixer->music, frames, frameCount, volume, mixer, true);
    if (mixer->fadingMusic == NULL) {
        return;
    }
    addMusicStream(mixer->fadingMusic, frames, frameCount, volume, mixer, false);
    mixer->fadePosition += frameCount;
    if (mixer->fadePosition >= mixer->fadeLength) {
        musicStreamClose(mixer->fadingMusic);
        mixer->fadingMusic = NULL;
    }
}

/* Adds what the stream gives, which plays at the master volume that the mix applies to everything.
 */
static void addStream(Mixer* mixer, float* frames, uint32_t frameCount) {
    float block[MUSIC_BLOCK * MIXER_CHANNELS];
    for (uint32_t done = 0; done < frameCount; done += MUSIC_BLOCK) {
        uint32_t count = frameCount - done < MUSIC_BLOCK ? frameCount - done : MUSIC_BLOCK;
        uint32_t given = mixer->stream.read(mixer->stream.owner, block, count);
        for (uint32_t sample = 0; sample < given * MIXER_CHANNELS; sample++) {
            frames[done * MIXER_CHANNELS + sample] += block[sample];
        }
    }
}

/* Moves every voice on by the frames and removes the voices that have ended. */
static void advanceVoices(Mixer* mixer, uint32_t frameCount) {
    uint32_t kept = 0;
    for (uint32_t number = 0; number < mixer->voiceCount; number++) {
        MixerVoice* voice = &mixer->voices[number];
        uint32_t left = voice->start.sound->frameCount - voice->cursor;
        if (left > frameCount) {
            voice->cursor += frameCount;
            mixer->voices[kept++] = *voice;
        }
    }
    mixer->voiceCount = kept;
}

void mixerRender(Mixer* mixer, float* frames, uint32_t frameCount) {
    memset(frames, 0, sizeof(float) * MIXER_CHANNELS * frameCount);
    uint32_t chosen[MIXER_AUDIBLE];
    uint32_t audible = chooseAudible(mixer, chosen);
    for (uint32_t number = 0; number < audible; number++) {
        addVoice(mixer, &mixer->voices[chosen[number]], frames, frameCount);
    }
    if (mixer->music != NULL) {
        addMusic(mixer, frames, frameCount);
    }
    if (mixer->stream.read != NULL) {
        addStream(mixer, frames, frameCount);
    }
    for (uint32_t sample = 0; sample < frameCount * MIXER_CHANNELS; sample++) {
        frames[sample] = fmaxf(-1.0F, fminf(1.0F, frames[sample] * mixer->master));
    }
    advanceVoices(mixer, frameCount);
    mixer->clock += frameCount;
}
