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
 * Sounds in the world are placed by the listener, who stands in the
 * middle of the view facing up the screen: they grow quieter beyond the
 * view's edge and are panned by where they lie on the screen. In stereo a
 * sound is panned left or right by where it lies across the view. With more
 * speakers (quad, 5.1 and 7.1, which the device's layout chooses) it is
 * also panned toward the front speakers when it lies up the screen, away
 * from the viewer, and toward the rear ones when it lies down the screen,
 * between the two speakers around it; a sound near the middle of the view
 * spreads over all of them. Music, streams and sounds without a place play
 * on the front left and right speakers alone, as in stereo, and nothing is
 * sent to the low-frequency channel.
 */

enum {
    /* Music and streams are stereo, and stereo is the layout of a new mixer. */
    MIXER_CHANNELS = 2,
    /* The mixer renders up to this many channels, the 7.1 layout. */
    MIXER_MAX_CHANNELS = 8,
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
    /* The sound of videos, which only a stream plays (mixerSetStream). */
    SOUND_VIDEO,
    SOUND_CATEGORY_COUNT,
} SoundCategory;

/*
 * Where the player listens: the world point in the middle of the view and
 * the distance in world units from it to the view's side. Sounds within
 * that distance are heard fully, and beyond it they fade out over twice the
 * distance.
 *
 * The two directions tell how the view lies on the ground: the world
 * direction that points right on the screen and the one that points up the
 * screen, away from the viewer, each of length one. A listener that leaves
 * both at zero hears as the front view shows the world, x to the right and
 * y away, so an isometric view, which turns the ground, must set them.
 */
typedef struct Listener {
    float x;
    float y;
    float reach;
    float rightX;
    float rightY;
    float awayX;
    float awayY;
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
 * brings its own mix, so it plays at the master volume and the volume of
 * SOUND_VIDEO alone.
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
    /* The channels of every rendered frame, 2, 4, 6 or 8, in SDL's order of each layout. */
    uint32_t channels;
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

/* Starts a mixer in stereo with every volume full and nothing playing. */
void mixerCreate(Mixer* mixer);

/*
 * Returns the layout that the mixer renders for a device of the channels:
 * stereo for one to three channels, quad for four or five, 5.1 for six or
 * seven and 7.1 for eight or more. The odd counts carry a low-frequency or
 * centre channel that a layout of the next lower size lacks, so that layout
 * is chosen and SDL places its channels on the device's.
 */
uint32_t mixerLayoutChannels(uint32_t deviceChannels);

/*
 * Renders frames of the layout of the channels from now on, which
 * mixerLayoutChannels chooses from what the device offers. SDL's orders are
 * kept: quad is front left, front right, back left, back right; 5.1 adds
 * the centre and the low-frequency channel after the front pair; 7.1 adds
 * the side pair at the end.
 */
void mixerSetChannels(Mixer* mixer, uint32_t channels);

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
 * even, and the old closes when the crossfade ends. A new music of NULL
 * fades the old one out into silence. Without music playing,
 * or with no frames, the new music starts at once. A crossfade that was
 * still under way ends at once, its old music closed.
 */
void mixerFadeToMusic(Mixer* mixer, MusicStream* music, uint32_t frames);

/*
 * Adds the next frames of every sound and the music into the buffer, which
 * holds frameCount frames of the mixer's channels interleaved, after
 * clearing it, and moves every sound on. Sounds that end are removed.
 */
void mixerRender(Mixer* mixer, float* frames, uint32_t frameCount);

/*
 * Writes the gain of a sound placed at the world point for each channel of
 * the layout at the listener, into gains of that many entries. The squares
 * of the gains add up to the square of the fade by distance, so a sound
 * keeps its loudness wherever it is panned.
 */
void mixerSpeakerGains(const Listener* listener, uint32_t channels, float x, float y, float* gains);

/* Returns the gains of a placed sound for the two channels of stereo at the listener. */
void mixerPlacedGains(const Listener* listener, float x, float y, float* left, float* right);
