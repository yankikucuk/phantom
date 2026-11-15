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

/* Directions around the listener are measured in degrees, clockwise from straight up the screen. */
static const float DEGREES_PER_RADIAN = 57.2957795131F;

/*
 * A layout of more than two speakers: the direction of each channel, in
 * SDL's order, with the low-frequency channel marked as having none, and
 * the channels that have a direction in clockwise order around the
 * listener, so a sound is panned between the two neighbours around it.
 * The directions are those of ITU-R BS.775 for 5.1 and of the common
 * 7.1 placement, the side pair at the listener's sides and the back pair
 * behind.
 */
typedef struct SpeakerLayout {
    uint32_t channels;
    float directions[MIXER_MAX_CHANNELS];
    uint32_t ringCount;
    uint8_t ring[MIXER_MAX_CHANNELS];
} SpeakerLayout;

/* The direction of the low-frequency channel, which plays no placed sound. */
static const float NO_DIRECTION = 1000.0F;

static const SpeakerLayout QUAD = {4, {-45.0F, 45.0F, -135.0F, 135.0F}, 4, {2, 0, 1, 3}};
static const SpeakerLayout SURROUND51 = {
    6, {-30.0F, 30.0F, 0.0F, NO_DIRECTION, -110.0F, 110.0F}, 5, {4, 0, 2, 1, 5}};
static const SpeakerLayout SURROUND71 = {
    8,
    {-30.0F, 30.0F, 0.0F, NO_DIRECTION, -150.0F, 150.0F, -90.0F, 90.0F},
    7,
    {4, 6, 0, 2, 1, 7, 5}};

void mixerCreate(Mixer* mixer) {
    memset(mixer, 0, sizeof *mixer);
    mixer->channels = MIXER_CHANNELS;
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

uint32_t mixerLayoutChannels(uint32_t deviceChannels) {
    if (deviceChannels >= 8) {
        return 8;
    }
    if (deviceChannels >= 6) {
        return 6;
    }
    return deviceChannels >= 4 ? 4 : 2;
}

void mixerSetChannels(Mixer* mixer, uint32_t channels) {
    mixer->channels = mixerLayoutChannels(channels);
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

/* Returns the layout of more than two channels, or NULL for stereo. */
static const SpeakerLayout* layoutOf(uint32_t channels) {
    switch (channels) {
    case 4:
        return &QUAD;
    case 6:
        return &SURROUND51;
    case 8:
        return &SURROUND71;
    default:
        return NULL;
    }
}

/* Brings an angle in degrees into [0, 360). */
static float wrapDegrees(float degrees) {
    float wrapped = fmodf(degrees, 360.0F);
    return wrapped < 0.0F ? wrapped + 360.0F : wrapped;
}

/*
 * Pans a sound of the direction between the two neighbouring speakers
 * around it, with a constant-power curve, so the squares of the two gains
 * add up to one.
 */
static void panBetweenNeighbours(const SpeakerLayout* layout, float direction, float* gains) {
    for (uint32_t place = 0; place < layout->ringCount; place++) {
        uint8_t first = layout->ring[place];
        uint8_t second = layout->ring[(place + 1) % layout->ringCount];
        float span = wrapDegrees(layout->directions[second] - layout->directions[first]);
        float offset = wrapDegrees(direction - layout->directions[first]);
        if (offset <= span) {
            float share = offset / span;
            gains[first] = cosf(share * QUARTER_TURN);
            gains[second] = sinf(share * QUARTER_TURN);
            return;
        }
    }
}

/* Writes the gains of a layout of more than two speakers, before the fade. */
static void panAround(const SpeakerLayout* layout, float across, float away, float* gains) {
    float distance = sqrtf(across * across + away * away);
    float direction = atan2f(across, away) * DEGREES_PER_RADIAN;
    float directional[MIXER_MAX_CHANNELS] = {0};
    panBetweenNeighbours(layout, direction, directional);
    /*
     * A sound at the listener has no direction, so it is spread evenly over
     * every speaker, and it gathers toward its neighbours as it moves out
     * to the view's side. The powers are blended, which keeps their sum one.
     */
    float gathered = fminf(distance, 1.0F);
    float evenPower = 1.0F / (float)layout->ringCount;
    for (uint32_t channel = 0; channel < layout->channels; channel++) {
        bool hasDirection = layout->directions[channel] != NO_DIRECTION;
        float power =
            gathered * directional[channel] * directional[channel] + (1.0F - gathered) * evenPower;
        gains[channel] = hasDirection ? sqrtf(power) : 0.0F;
    }
}

void mixerSpeakerGains(const Listener* listener, uint32_t channels, float x, float y,
                       float* gains) {
    float reach = listener->reach > 0.0F ? listener->reach : 1.0F;
    bool oriented = listener->rightX != 0.0F || listener->rightY != 0.0F;
    float rightX = oriented ? listener->rightX : 1.0F;
    float rightY = oriented ? listener->rightY : 0.0F;
    float awayX = oriented ? listener->awayX : 0.0F;
    float awayY = oriented ? listener->awayY : 1.0F;
    float deltaX = x - listener->x;
    float deltaY = y - listener->y;
    float across = (deltaX * rightX + deltaY * rightY) / reach;
    float away = (deltaX * awayX + deltaY * awayY) / reach;
    float distance = sqrtf(deltaX * deltaX + deltaY * deltaY);
    float fade = 1.0F;
    if (distance > reach) {
        fade = fmaxf(0.0F, 1.0F - (distance - reach) / (FADE_REACHES * reach));
    }
    const SpeakerLayout* layout = layoutOf(channels);
    if (layout == NULL) {
        /* A constant-power pan keeps a sound equally loud as it moves across the view. */
        float pan = fmaxf(-1.0F, fminf(1.0F, across));
        float angle = (pan + 1.0F) * QUARTER_TURN / 2.0F;
        gains[0] = cosf(angle) * fade;
        gains[1] = sinf(angle) * fade;
        return;
    }
    panAround(layout, across, away, gains);
    for (uint32_t channel = 0; channel < channels; channel++) {
        gains[channel] *= fade;
    }
}

void mixerPlacedGains(const Listener* listener, float x, float y, float* left, float* right) {
    float gains[MIXER_CHANNELS];
    mixerSpeakerGains(listener, MIXER_CHANNELS, x, y, gains);
    *left = gains[0];
    *right = gains[1];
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

/*
 * Writes the gains of a voice for each of the mixer's channels, before the
 * master volume. A sound without a place plays on the front pair alone.
 */
static void voiceGains(const Mixer* mixer, const MixerVoice* voice, float* gains) {
    float volume = voice->start.volume * mixer->volumes[voice->start.category];
    if (!voice->start.placed) {
        memset(gains, 0, sizeof(float) * mixer->channels);
        gains[0] = volume;
        gains[1] = volume;
        return;
    }
    mixerSpeakerGains(&mixer->listener, mixer->channels, voice->start.x, voice->start.y, gains);
    for (uint32_t channel = 0; channel < mixer->channels; channel++) {
        gains[channel] *= volume;
    }
}

/* Returns the largest of a voice's gains, its loudness at the listener. */
static float loudestGain(const float* gains, uint32_t channels) {
    float loudest = 0.0F;
    for (uint32_t channel = 0; channel < channels; channel++) {
        loudest = fmaxf(loudest, gains[channel]);
    }
    return loudest;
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
        float gains[MIXER_MAX_CHANNELS];
        voiceGains(mixer, voice, gains);
        float loud = loudestGain(gains, mixer->channels);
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

/*
 * Tells which channel of a stereo sound feeds a speaker: the left one
 * feeds the speakers on the left, the right one those on the right, and
 * both feed the centre. It returns 0 for left, 1 for right and 2 for both.
 */
static uint32_t sideOf(uint32_t channels, uint32_t channel) {
    const SpeakerLayout* layout = layoutOf(channels);
    if (layout == NULL) {
        return channel;
    }
    float direction = layout->directions[channel];
    if (direction == NO_DIRECTION || direction == 0.0F) {
        return 2;
    }
    return direction < 0.0F ? 0 : 1;
}

/* Adds one voice into the frames: a mono sound to every speaker, a stereo sound side by side. */
static void addVoice(const Mixer* mixer, const MixerVoice* voice, float* frames,
                     uint32_t frameCount) {
    float gains[MIXER_MAX_CHANNELS];
    voiceGains(mixer, voice, gains);
    const Sound* sound = voice->start.sound;
    uint32_t available = sound->frameCount - voice->cursor;
    uint32_t count = frameCount < available ? frameCount : available;
    const float* samples = sound->samples + (size_t)voice->cursor * sound->channels;
    uint32_t channels = mixer->channels;
    for (uint32_t channel = 0; channel < channels; channel++) {
        if (gains[channel] == 0.0F) {
            continue;
        }
        uint32_t side = sound->channels == 2 ? sideOf(channels, channel) : 0;
        for (size_t frame = 0; frame < count; frame++) {
            const float* sample = &samples[frame * sound->channels];
            float value = side == 2 ? (sample[0] + sample[1]) * 0.5F : sample[side];
            frames[frame * channels + channel] += value * gains[channel];
        }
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
    uint32_t channels = mixer->channels;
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
            /* Music is stereo and plays on the front pair, the first two channels of every layout.
             */
            for (uint32_t channel = 0; channel < MIXER_CHANNELS; channel++) {
                frames[(done + frame) * channels + channel] +=
                    block[frame * MIXER_CHANNELS + channel] * volume * gain;
            }
        }
    }
}

/* Adds the music, and the music that fades out while a crossfade, which may lead into silence. */
static void addMusic(Mixer* mixer, float* frames, uint32_t frameCount) {
    float volume = mixer->volumes[SOUND_MUSIC];
    if (mixer->music != NULL) {
        addMusicStream(mixer->music, frames, frameCount, volume, mixer, true);
    }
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

/*
 * Adds what the stream gives at the volume of videos; the master volume
 * that the mix applies to everything follows.
 */
static void addStream(Mixer* mixer, float* frames, uint32_t frameCount) {
    float block[MUSIC_BLOCK * MIXER_CHANNELS];
    float volume = mixer->volumes[SOUND_VIDEO];
    for (uint32_t done = 0; done < frameCount; done += MUSIC_BLOCK) {
        uint32_t count = frameCount - done < MUSIC_BLOCK ? frameCount - done : MUSIC_BLOCK;
        uint32_t given = mixer->stream.read(mixer->stream.owner, block, count);
        /* A stream is stereo and plays on the front pair. */
        for (uint32_t frame = 0; frame < given; frame++) {
            for (uint32_t channel = 0; channel < MIXER_CHANNELS; channel++) {
                frames[(done + frame) * mixer->channels + channel] +=
                    block[frame * MIXER_CHANNELS + channel] * volume;
            }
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
    memset(frames, 0, sizeof(float) * mixer->channels * frameCount);
    uint32_t chosen[MIXER_AUDIBLE];
    uint32_t audible = chooseAudible(mixer, chosen);
    for (uint32_t number = 0; number < audible; number++) {
        addVoice(mixer, &mixer->voices[chosen[number]], frames, frameCount);
    }
    if (mixer->music != NULL || mixer->fadingMusic != NULL) {
        addMusic(mixer, frames, frameCount);
    }
    if (mixer->stream.read != NULL) {
        addStream(mixer, frames, frameCount);
    }
    for (uint32_t sample = 0; sample < frameCount * mixer->channels; sample++) {
        frames[sample] = fmaxf(-1.0F, fminf(1.0F, frames[sample] * mixer->master));
    }
    advanceVoices(mixer, frameCount);
    mixer->clock += frameCount;
}
