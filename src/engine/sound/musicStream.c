#include "engine/sound/musicStream.h"

#include "engine/sound/sound.h"

#include <dr_flac.h>
#include <dr_wav.h>
#include <opusfile.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    /* A mono file is read in blocks of this many frames and then spread to both channels. */
    MONO_BLOCK = 1024,
};

typedef enum MusicKind {
    MUSIC_FLAC,
    MUSIC_WAV,
    MUSIC_OPUS,
} MusicKind;

struct MusicStream {
    MusicKind kind;
    uint32_t channels;
    drflac* flac;
    bool wavOpen;
    drwav wav;
    OggOpusFile* opus;
};

static bool endsWith(const char* text, const char* ending) {
    size_t length = strlen(text);
    size_t endingLength = strlen(ending);
    return length >= endingLength && strcmp(text + length - endingLength, ending) == 0;
}

/* Opens the decoder for the file's kind and reads its rate and channels. */
static bool openDecoder(MusicStream* stream, const char* path, uint32_t* rate) {
    if (endsWith(path, ".flac")) {
        stream->kind = MUSIC_FLAC;
        stream->flac = drflac_open_file(path, NULL);
        if (stream->flac == NULL) {
            return false;
        }
        *rate = stream->flac->sampleRate;
        stream->channels = stream->flac->channels;
        return true;
    }
    if (endsWith(path, ".wav")) {
        stream->kind = MUSIC_WAV;
        stream->wavOpen = drwav_init_file(&stream->wav, path, NULL);
        if (!stream->wavOpen) {
            return false;
        }
        *rate = stream->wav.sampleRate;
        stream->channels = stream->wav.channels;
        return true;
    }
    if (endsWith(path, ".opus")) {
        stream->kind = MUSIC_OPUS;
        stream->opus = op_open_file(path, NULL);
        *rate = SOUND_RATE;
        /* opusfile gives stereo for every file through op_read_float_stereo. */
        stream->channels = 2;
        return stream->opus != NULL;
    }
    return false;
}

MusicStream* musicStreamOpen(const char* path, char* error, size_t errorCapacity) {
    MusicStream* stream = calloc(1, sizeof *stream);
    uint32_t rate = 0;
    if (stream == NULL || !openDecoder(stream, path, &rate)) {
        snprintf(error, errorCapacity, "%s: the music cannot be opened", path);
        musicStreamClose(stream);
        return NULL;
    }
    if (rate != SOUND_RATE || stream->channels < 1 || stream->channels > 2) {
        snprintf(error, errorCapacity, "%s: music must be mono or stereo at 48 kHz", path);
        musicStreamClose(stream);
        return NULL;
    }
    return stream;
}

void musicStreamClose(MusicStream* stream) {
    if (stream == NULL) {
        return;
    }
    if (stream->flac != NULL) {
        drflac_close(stream->flac);
    }
    if (stream->wavOpen) {
        drwav_uninit(&stream->wav);
    }
    if (stream->opus != NULL) {
        op_free(stream->opus);
    }
    free(stream);
}

/* Reads frames in the file's own channels and returns how many came, zero at the end. */
static uint32_t readFrames(MusicStream* stream, float* frames, uint32_t frameCount) {
    switch (stream->kind) {
    case MUSIC_FLAC:
        return (uint32_t)drflac_read_pcm_frames_f32(stream->flac, frameCount, frames);
    case MUSIC_WAV:
        return (uint32_t)drwav_read_pcm_frames_f32(&stream->wav, frameCount, frames);
    case MUSIC_OPUS: {
        int read = op_read_float_stereo(stream->opus, frames, (int)(frameCount * 2));
        return read > 0 ? (uint32_t)read : 0;
    }
    }
    return 0;
}

static bool rewindStream(MusicStream* stream) {
    switch (stream->kind) {
    case MUSIC_FLAC:
        return drflac_seek_to_pcm_frame(stream->flac, 0);
    case MUSIC_WAV:
        return drwav_seek_to_pcm_frame(&stream->wav, 0);
    case MUSIC_OPUS:
        return op_pcm_seek(stream->opus, 0) == 0;
    }
    return false;
}

/* Reads up to the count of stereo frames, spreading a mono file to both channels. */
static uint32_t readStereo(MusicStream* stream, float* frames, uint32_t frameCount) {
    if (stream->channels == 2) {
        return readFrames(stream, frames, frameCount);
    }
    float mono[MONO_BLOCK];
    uint32_t wanted = frameCount < MONO_BLOCK ? frameCount : MONO_BLOCK;
    uint32_t read = readFrames(stream, mono, wanted);
    for (size_t frame = 0; frame < read; frame++) {
        frames[2 * frame] = mono[frame];
        frames[2 * frame + 1] = mono[frame];
    }
    return read;
}

void musicStreamRead(MusicStream* stream, float* frames, uint32_t frameCount) {
    size_t written = 0;
    bool rewound = false;
    while (written < frameCount) {
        uint32_t read = readStereo(stream, frames + 2 * written, frameCount - (uint32_t)written);
        written += read;
        rewound = read > 0 ? false : rewound;
        if (read == 0) {
            /* A piece that gives nothing right after a rewind is broken. */
            if (rewound || !rewindStream(stream)) {
                break;
            }
            rewound = true;
        }
    }
    memset(frames + 2 * written, 0, sizeof(float) * 2 * (frameCount - written));
}
