#pragma once

#include "engine/sound/musicStream.h"
#include "engine/sound/sound.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The mixer adds the playing sounds and the music into stereo frames at
 * 48 kHz, in floating point, as audio.md decides. It lies outside the
 * simulation, so floating point is allowed, and it runs on the main
 * thread, so it needs no locks.
 *
 * The number of sounds that play at once has no practical limit, but only
 * the MIXER_AUDIBLE sounds that matter most are heard: first those of the
 * highest priority, then the loudest at the listener. The others go on
 * silently, so they are heard again from the right place in them when the
 * crowd thins. A sound that starts again within a few hundredths of a
 * second of itself near the same place is not started twice, so a volley
 * of fifty rifles sounds like a volley and not like noise.
 *
 * Sounds in the world are placed by the listener: they are panned left or
 * right by where they lie across the view and grow quieter beyond its
 * edge. The pan works on two channels now; the mixer keeps the position of
 * every sound, so more speakers and a three-dimensional camera can follow.
 */

enum {
    MIXER_CHANNELS = 2,
    /* At most this many sounds are heard at once. */
    MIXER_AUDIBLE = 32,
    /* The mixer keeps this many sounds playing, heard or not; older ones give way after that. */
    MIXER_MAX_VOICES = 1024,
    /* A sound does not start again within this many frames of itself near the same place. */
    MIXER_MERGE_FRAMES = SOUND_RATE * 60 / 1000,
};

/* Each kind of sound has a volume of its own. */
typedef enum SoundCategory {
    SOUND_EFFECTS,
    SOUND_VOICE,
    SOUND_INTERFACE,
    SOUND_MUSIC,
    SOUND_CATEGORY_COUNT,
} SoundCategory;

/*
 * Where the player listens: the world point in the middle of the view and
 * the distance in world units from it to the view's side. Sounds within
 * that distance are heard fully, and beyond it they fade out over twice the
 * distance.
 */
typedef struct Listener {
    float x;
    float y;
    float reach;
} Listener;

/* What a sound needs to start. Sounds outside the world, such as the interface's, have no place. */
typedef struct SoundStart {
    const Sound* sound;
    SoundCategory category;
    /* Higher priorities are heard first when too many sounds play. */
    uint8_t priority;
    float volume;
    bool placed;
    float x;
    float y;
} SoundStart;

/*
 * A source of sound that the mixer pulls from as it mixes, such as the
 * sound of a video: the function writes up to the asked number of stereo
 * frames and returns how many it wrote; the rest are silent. A stream
 * plays at the master volume alone, because it brings its own mix.
 */
typedef uint32_t (*MixerStreamRead)(void* owner, float* frames, uint32_t frameCount);

typedef struct MixerStream {
    MixerStreamRead read;
    void* owner;
} MixerStream;

typedef struct MixerVoice {
    SoundStart start;
    uint32_t cursor;
    /* The frame of the mixer's clock at which the sound started. */
    uint64_t startedAt;
} MixerVoice;

typedef struct Mixer {
    MixerVoice voices[MIXER_MAX_VOICES];
    uint32_t voiceCount;
    /* The volumes of the categories and the master volume, from 0 to 1. */
    float volumes[SOUND_CATEGORY_COUNT];
    float master;
    Listener listener;
    /* The music that plays, or NULL; the mixer owns it. */
    MusicStream* music;
    /*
     * The music that fades out while the new music fades in, or NULL, and
     * how far the crossfade has come of its length, in frames.
     */
    MusicStream* fadingMusic;
    uint32_t fadeLength;
    uint32_t fadePosition;
    /* The stream that plays, if its function is set; its owner keeps it. */
    MixerStream stream;
    /* The number of frames rendered so far, the mixer's clock. */
    uint64_t clock;
} Mixer;

/* Starts a mixer with every volume full and nothing playing. */
void mixerCreate(Mixer* mixer);

/* Stops every sound and closes the music. */
void mixerDestroy(Mixer* mixer);

/*
 * Starts a sound. It returns false when the same sound started within
 * MIXER_MERGE_FRAMES near the same place, so it is not started again. When
 * MIXER_MAX_VOICES sounds already play, the one closest to its end gives
 * way.
 */
bool mixerPlay(Mixer* mixer, const SoundStart* start);

/* Plays a stream from now on, or stops the stream when its function is NULL. */
void mixerSetStream(Mixer* mixer, MixerStream stream);

/* Replaces the music at once, which the mixer then owns, or stops it when the stream is NULL. */
void mixerSetMusic(Mixer* mixer, MusicStream* music);

/*
 * Crossfades from the music that plays to the new one over the frames: the
 * old fades out while the new fades in, along curves that keep the loudness
 * even, and the old closes when the crossfade ends. Without music playing,
 * or with no frames, the new music starts at once. A crossfade that was
 * still under way ends at once, its old music closed.
 */
void mixerFadeToMusic(Mixer* mixer, MusicStream* music, uint32_t frames);

/*
 * Adds the next frames of every sound and the music into the buffer, as
 * interleaved stereo, after clearing it, and moves every sound on. Sounds
 * that end are removed.
 */
void mixerRender(Mixer* mixer, float* frames, uint32_t frameCount);

/* Returns the gain of a placed sound for each channel at the listener. */
void mixerPlacedGains(const Listener* listener, float x, float y, float* left, float* right);
