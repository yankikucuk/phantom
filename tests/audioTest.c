/*
 * Decodes sounds and mixes them. A FLAC fixture, a WAV file at half the
 * mixer's rate and an Opus file made by libopusenc must all decode to
 * 48 kHz with their length and level kept, and music must stream and loop.
 * The mixer must pan placed sounds across the view and let them fade
 * beyond it, apply the volumes, hear at most MIXER_AUDIBLE sounds with the
 * highest priorities first, merge a sound that starts again at once in the
 * same place, remove sounds that end and give way when too many play.
 */

#include "check.h"
#include "engine/sound/mixer.h"

#include <opusenc.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    /* A tenth of a second of stereo holds this many samples. */
    TENTH_OF_A_SECOND = 2 * SOUND_RATE / 10,
};

static const char* const FLAC_TONE = PHANTOM_FIXTURE_FOLDER "/sounds/tone.flac";
static const char* const WAV_PATH = PHANTOM_TEST_OUTPUT "/audioTestTone.wav";
static const char* const OPUS_PATH = PHANTOM_TEST_OUTPUT "/audioTestTone.opus";

static bool near(float value, float expected, float tolerance) {
    return fabsf(value - expected) <= tolerance;
}

static float peakOf(const float* samples, size_t count) {
    float peak = 0.0F;
    for (size_t index = 0; index < count; index++) {
        peak = fmaxf(peak, fabsf(samples[index]));
    }
    return peak;
}

/* The fixture is a quarter second of a 440 Hz tone at 48 kHz, mono, at 12000 of 32768. */
static void testFlac(void) {
    Sound sound;
    char error[SOUND_ERROR_CAPACITY];
    CHECK(soundLoad(FLAC_TONE, &sound, error, sizeof error));
    CHECK(sound.channels == 1 && sound.frameCount == 12000);
    CHECK(near(peakOf(sound.samples, sound.frameCount), 12000.0F / 32768.0F, 0.01F));
    soundRelease(&sound);
    CHECK(!soundLoad(PHANTOM_FIXTURE_FOLDER "/sounds/missing.flac", &sound, error, sizeof error));
    CHECK(!soundLoad(PHANTOM_FIXTURE_FOLDER "/sounds/tone.mp3", &sound, error, sizeof error));
    CHECK(strstr(error, "only .flac, .wav and .opus") != NULL);
}

static void writeLittle(FILE* file, uint32_t value, int bytes) {
    for (int index = 0; index < bytes; index++) {
        fputc((int)(value >> (8 * index)) & 0xff, file);
    }
}

/* A WAV file at 24 kHz is resampled to twice as many frames, its level kept. */
static void testWavResampling(void) {
    FILE* file = fopen(WAV_PATH, "wb");
    CHECK(file != NULL);
    uint32_t frames = 2400;
    fwrite("RIFF", 1, 4, file);
    writeLittle(file, 36 + frames * 4, 4);
    fwrite("WAVEfmt ", 1, 8, file);
    writeLittle(file, 16, 4);
    writeLittle(file, 1, 2);
    writeLittle(file, 2, 2);
    writeLittle(file, 24000, 4);
    writeLittle(file, 24000 * 4, 4);
    writeLittle(file, 4, 2);
    writeLittle(file, 16, 2);
    fwrite("data", 1, 4, file);
    writeLittle(file, frames * 4, 4);
    for (uint32_t frame = 0; frame < frames; frame++) {
        writeLittle(file, (uint32_t)(int16_t)8192, 2);
        writeLittle(file, (uint32_t)(int16_t)-8192, 2);
    }
    fclose(file);
    Sound sound;
    char error[SOUND_ERROR_CAPACITY];
    CHECK(soundLoad(WAV_PATH, &sound, error, sizeof error));
    CHECK(sound.channels == 2 && sound.frameCount == 4800);
    /* The middle lies beyond the ringing of the filter at the sudden start and end. */
    CHECK(near(sound.samples[4800], 0.25F, 0.001F) && near(sound.samples[4801], -0.25F, 0.001F));
    soundRelease(&sound);
}

/* One second of a 440 Hz stereo tone, encoded by libopusenc as the packaging tool does. */
static void writeOpusTone(void) {
    int status = 0;
    OggOpusComments* comments = ope_comments_create();
    OggOpusEnc* encoder = ope_encoder_create_file(OPUS_PATH, comments, SOUND_RATE, 2, 0, &status);
    CHECK(encoder != NULL && status == OPE_OK);
    float block[480 * 2];
    for (uint32_t frame = 0; frame < SOUND_RATE; frame += 480) {
        for (uint32_t offset = 0; offset < 480; offset++) {
            float value = 0.3F * sinf(6.2831853F * 440.0F * (float)(frame + offset) / SOUND_RATE);
            block[(size_t)2 * offset] = value;
            block[2 * offset + 1] = value;
        }
        CHECK(ope_encoder_write_float(encoder, block, 480) == OPE_OK);
    }
    CHECK(ope_encoder_drain(encoder) == OPE_OK);
    ope_encoder_destroy(encoder);
    ope_comments_destroy(comments);
}

static void testOpus(void) {
    writeOpusTone();
    Sound sound;
    char error[SOUND_ERROR_CAPACITY];
    CHECK(soundLoad(OPUS_PATH, &sound, error, sizeof error));
    CHECK(sound.channels == 2 && sound.frameCount == SOUND_RATE);
    CHECK(near(peakOf(sound.samples + TENTH_OF_A_SECOND, TENTH_OF_A_SECOND), 0.3F, 0.03F));
    soundRelease(&sound);
}

/* Music streams in stereo and starts again at the end; a mono piece reaches both sides. */
static void testMusic(void) {
    char error[SOUND_ERROR_CAPACITY];
    const char* pieces[] = {FLAC_TONE, OPUS_PATH};
    for (size_t number = 0; number < 2; number++) {
        MusicStream* stream = musicStreamOpen(pieces[number], error, sizeof error);
        CHECK(stream != NULL);
        size_t frames = 3 * SOUND_RATE / 2;
        float* buffer = malloc(sizeof(float) * 2 * frames);
        CHECK(buffer != NULL);
        musicStreamRead(stream, buffer, (uint32_t)frames);
        /* The last tenth of a second lies after the first loop of either piece. */
        float tail = peakOf(buffer + 2 * frames - TENTH_OF_A_SECOND, TENTH_OF_A_SECOND);
        CHECK(tail > 0.2F);
        CHECK(near(buffer[2000], buffer[2001], 0.05F));
        free(buffer);
        musicStreamClose(stream);
    }
    CHECK(musicStreamOpen(WAV_PATH, error, sizeof error) == NULL);
    CHECK(strstr(error, "48 kHz") != NULL);
}

/* Returns the loudest sample of the next frames that the mixer renders. */
static float renderedPeak(Mixer* mixer, uint32_t frames) {
    float* buffer = malloc(sizeof(float) * 2 * frames);
    CHECK(buffer != NULL);
    mixerRender(mixer, buffer, frames);
    float peak = peakOf(buffer, (size_t)2 * frames);
    free(buffer);
    return peak;
}

/*
 * A crossfade starts with the old piece at its full level and ends with the
 * new one alone, after which the old piece is closed; without music playing,
 * the new piece starts at once.
 */
static void testCrossfade(void) {
    char error[SOUND_ERROR_CAPACITY];
    Mixer* mixer = malloc(sizeof *mixer);
    CHECK(mixer != NULL);
    mixerCreate(mixer);
    MusicStream* reference = musicStreamOpen(FLAC_TONE, error, sizeof error);
    CHECK(reference != NULL);
    mixerSetMusic(mixer, reference);
    float tonePeak = renderedPeak(mixer, TENTH_OF_A_SECOND);
    mixerSetMusic(mixer, NULL);

    mixerFadeToMusic(mixer, musicStreamOpen(FLAC_TONE, error, sizeof error), SOUND_RATE / 5);
    CHECK(mixer->music != NULL && mixer->fadingMusic == NULL);
    mixerFadeToMusic(mixer, musicStreamOpen(OPUS_PATH, error, sizeof error), SOUND_RATE / 5);
    CHECK(mixer->fadingMusic != NULL);
    CHECK(near(renderedPeak(mixer, SOUND_RATE / 100), tonePeak, 0.1F));
    renderedPeak(mixer, SOUND_RATE / 5);
    CHECK(mixer->fadingMusic == NULL);
    CHECK(near(renderedPeak(mixer, TENTH_OF_A_SECOND), 0.3F, 0.05F));
    mixerDestroy(mixer);
    free(mixer);
}

/* A sound of the given length whose every sample holds the value. */
static Sound constantSound(uint32_t frameCount, float value) {
    Sound sound = {malloc(sizeof(float) * frameCount), frameCount, 1};
    CHECK(sound.samples != NULL);
    for (uint32_t frame = 0; frame < frameCount; frame++) {
        sound.samples[frame] = value;
    }
    return sound;
}

static void testPanning(void) {
    Listener listener = {10.0F, 10.0F, 5.0F};
    float left = 0.0F;
    float right = 0.0F;
    mixerPlacedGains(&listener, 10.0F, 10.0F, &left, &right);
    CHECK(near(left, right, 0.001F) && near(left * left + right * right, 1.0F, 0.001F));
    mixerPlacedGains(&listener, 5.0F, 10.0F, &left, &right);
    CHECK(near(left, 1.0F, 0.001F) && near(right, 0.0F, 0.001F));
    mixerPlacedGains(&listener, 15.0F, 10.0F, &left, &right);
    CHECK(near(left, 0.0F, 0.001F) && near(right, 1.0F, 0.001F));
    /* Halfway through the fade, a sound beyond the view is at half strength. */
    mixerPlacedGains(&listener, 10.0F, 20.0F, &left, &right);
    CHECK(near(left * left + right * right, 0.25F, 0.001F));
    mixerPlacedGains(&listener, 10.0F, 30.0F, &left, &right);
    CHECK(left == 0.0F && right == 0.0F);
}

static void testVolumesAndEnding(Mixer* mixer) {
    Sound sound = constantSound(100, 0.5F);
    mixer->volumes[SOUND_INTERFACE] = 0.5F;
    mixer->master = 0.5F;
    SoundStart start = {.sound = &sound, .category = SOUND_INTERFACE, .volume = 1.0F};
    CHECK(mixerPlay(mixer, &start));
    float frames[2 * 64];
    mixerRender(mixer, frames, 64);
    CHECK(near(frames[0], 0.125F, 0.0001F) && near(frames[1], 0.125F, 0.0001F));
    mixerRender(mixer, frames, 64);
    CHECK(near(frames[70], 0.125F, 0.0001F) && frames[72] == 0.0F);
    CHECK(mixer->voiceCount == 0);
    mixer->volumes[SOUND_INTERFACE] = 1.0F;
    mixer->master = 1.0F;
    soundRelease(&sound);
}

/* Forty sounds play, but only the thirty-two of the highest priority are heard. */
static void testAudibleLimit(Mixer* mixer) {
    Sound sounds[40];
    for (uint32_t number = 0; number < 40; number++) {
        sounds[number] = constantSound(1000, 0.01F);
        SoundStart start = {.sound = &sounds[number],
                            .category = SOUND_EFFECTS,
                            .priority = number < 8 ? 0 : 1,
                            .volume = number < 8 ? 50.0F : 1.0F};
        CHECK(mixerPlay(mixer, &start));
    }
    float frames[2 * 16];
    mixerRender(mixer, frames, 16);
    /* The eight loud sounds have the lowest priority, so they are the ones left out. */
    CHECK(near(frames[0], 0.32F, 0.0001F));
    CHECK(mixer->voiceCount == 40);
    for (uint32_t number = 0; number < 40; number++) {
        soundRelease(&sounds[number]);
    }
    mixer->voiceCount = 0;
}

static void testMergingAndGivingWay(Mixer* mixer) {
    Sound shot = constantSound(SOUND_RATE, 0.1F);
    SoundStart start = {.sound = &shot,
                        .category = SOUND_EFFECTS,
                        .volume = 1.0F,
                        .placed = true,
                        .x = 4.0F,
                        .y = 4.0F};
    CHECK(mixerPlay(mixer, &start));
    CHECK(!mixerPlay(mixer, &start));
    start.x = 20.0F;
    CHECK(mixerPlay(mixer, &start));
    float frames[2 * 1024];
    for (uint32_t block = 0; block < 3; block++) {
        mixerRender(mixer, frames, 1024);
    }
    start.x = 4.0F;
    CHECK(mixerPlay(mixer, &start));
    mixer->voiceCount = 0;

    for (uint32_t number = 0; number < MIXER_MAX_VOICES; number++) {
        mixer->voices[number] = (MixerVoice){{.sound = &shot}, number, 0};
    }
    mixer->voiceCount = MIXER_MAX_VOICES;
    start.x = 100.0F;
    CHECK(mixerPlay(mixer, &start));
    CHECK(mixer->voiceCount == MIXER_MAX_VOICES);
    CHECK(mixer->voices[MIXER_MAX_VOICES - 1].cursor == 0 &&
          mixer->voices[MIXER_MAX_VOICES - 1].start.x == 100.0F);
    mixer->voiceCount = 0;
    soundRelease(&shot);
}

int main(void) {
    testFlac();
    testWavResampling();
    testOpus();
    testMusic();
    testCrossfade();
    testPanning();
    Mixer* mixer = malloc(sizeof *mixer);
    CHECK(mixer != NULL);
    mixerCreate(mixer);
    testVolumesAndEnding(mixer);
    testAudibleLimit(mixer);
    testMergingAndGivingWay(mixer);
    mixerDestroy(mixer);
    free(mixer);
    return EXIT_SUCCESS;
}
