#include "engine/video/videoDecoder.h"

#include <dav1d/dav1d.h>
#include <nestegg/nestegg.h>
#include <opus.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    NO_TRACK = -1,
    /* The longest Opus packet lasts 120 milliseconds, this many frames at 48 kHz. */
    LONGEST_OPUS_FRAMES = 5760,
    /* The header of an Opus stream names its channels in byte 9 and its pre-skip in bytes 10
       and 11. */
    OPUS_HEAD_SIZE = 19,
};

/* A picture packet that was read while the sound was wanted. */
typedef struct QueuedPacket {
    nestegg_packet* packet;
} QueuedPacket;

/* A growing ring of the queued picture packets. */
typedef struct PacketQueue {
    QueuedPacket* packets;
    uint32_t first;
    uint32_t count;
    uint32_t capacity;
} PacketQueue;

/* Decoded stereo frames that wait to be read, in one growing buffer. */
typedef struct SoundBuffer {
    float* frames;
    size_t first;
    size_t count;
    size_t capacity;
} SoundBuffer;

struct VideoDecoder {
    FILE* file;
    nestegg* demuxer;
    int pictureTrack;
    int soundTrack;
    VideoInfo info;
    Dav1dContext* pictures;
    /* The picture handed out last, which stays valid until the next one. */
    Dav1dPicture current;
    bool hasCurrent;
    /* Data that dav1d could not take yet, which goes in again first. */
    Dav1dData pending;
    PacketQueue queue;
    bool endOfFile;
    OpusDecoder* sound;
    uint32_t soundChannels;
    /* The frames at the start of the sound that the encoder asks to drop. */
    uint32_t preSkipLeft;
    SoundBuffer buffer;
};

static int64_t readFile(void* buffer, size_t length, void* userdata) {
    FILE* file = userdata;
    size_t read = fread(buffer, 1, length, file);
    if (read == 0) {
        return ferror(file) ? -1 : 0;
    }
    return (int64_t)read;
}

static int seekFile(int64_t offset, int whence, void* userdata) {
    int origin =
        whence == NESTEGG_SEEK_SET ? SEEK_SET : (whence == NESTEGG_SEEK_CUR ? SEEK_CUR : SEEK_END);
    return fseek(userdata, (long)offset, origin) == 0 ? 0 : -1;
}

static int64_t tellFile(void* userdata) {
    return ftell(userdata);
}

static bool fail(char* error, size_t errorCapacity, const char* path, const char* message) {
    snprintf(error, errorCapacity, "%s: %s", path, message);
    return false;
}

/* Finds the first AV1 track and the first Opus track. */
static void findTracks(VideoDecoder* decoder) {
    decoder->pictureTrack = NO_TRACK;
    decoder->soundTrack = NO_TRACK;
    unsigned int trackCount = 0;
    nestegg_track_count(decoder->demuxer, &trackCount);
    for (unsigned int track = 0; track < trackCount; track++) {
        int codec = nestegg_track_codec_id(decoder->demuxer, track);
        if (codec == NESTEGG_CODEC_AV1 && decoder->pictureTrack == NO_TRACK) {
            decoder->pictureTrack = (int)track;
        } else if (codec == NESTEGG_CODEC_OPUS && decoder->soundTrack == NO_TRACK) {
            decoder->soundTrack = (int)track;
        }
    }
}

/* Opens the Opus decoder from the stream's header, which names its channels and pre-skip. */
static bool openSound(VideoDecoder* decoder) {
    unsigned char* head = NULL;
    size_t size = 0;
    if (nestegg_track_codec_data(decoder->demuxer, (unsigned int)decoder->soundTrack, 0, &head,
                                 &size) != 0 ||
        size < OPUS_HEAD_SIZE || memcmp(head, "OpusHead", 8) != 0) {
        return false;
    }
    decoder->soundChannels = head[9];
    decoder->preSkipLeft = (uint32_t)head[10] | (uint32_t)head[11] << 8;
    if (decoder->soundChannels < 1 || decoder->soundChannels > 2) {
        return false;
    }
    int status = OPUS_OK;
    decoder->sound = opus_decoder_create(VIDEO_SOUND_RATE, (int)decoder->soundChannels, &status);
    return decoder->sound != NULL && status == OPUS_OK;
}

static bool openPictures(VideoDecoder* decoder) {
    nestegg_video_params parameters;
    if (nestegg_track_video_params(decoder->demuxer, (unsigned int)decoder->pictureTrack,
                                   &parameters) != 0) {
        return false;
    }
    decoder->info.width = parameters.width;
    decoder->info.height = parameters.height;
    Dav1dSettings settings;
    dav1d_default_settings(&settings);
    /* Zero lets dav1d use one thread for each core. */
    settings.n_threads = 0;
    settings.logger.callback = NULL;
    return dav1d_open(&decoder->pictures, &settings) == 0;
}

VideoDecoder* videoDecoderOpen(const char* path, char* error, size_t errorCapacity) {
    VideoDecoder* decoder = calloc(1, sizeof *decoder);
    if (decoder == NULL) {
        fail(error, errorCapacity, path, "there is not enough memory for the video");
        return NULL;
    }
    decoder->file = fopen(path, "rb");
    nestegg_io io = {readFile, seekFile, tellFile, decoder->file};
    if (decoder->file == NULL || nestegg_init(&decoder->demuxer, io, NULL, -1) != 0) {
        fail(error, errorCapacity, path, "the video cannot be read as a WebM file");
        videoDecoderClose(decoder);
        return NULL;
    }
    findTracks(decoder);
    nestegg_duration(decoder->demuxer, &decoder->info.duration);
    if (decoder->pictureTrack == NO_TRACK || !openPictures(decoder)) {
        fail(error, errorCapacity, path, "the video holds no AV1 pictures that can be decoded");
        videoDecoderClose(decoder);
        return NULL;
    }
    if (decoder->soundTrack != NO_TRACK && !openSound(decoder)) {
        fail(error, errorCapacity, path, "the sound of the video must be mono or stereo Opus");
        videoDecoderClose(decoder);
        return NULL;
    }
    decoder->info.hasSound = decoder->sound != NULL;
    return decoder;
}

void videoDecoderClose(VideoDecoder* decoder) {
    if (decoder == NULL) {
        return;
    }
    if (decoder->hasCurrent) {
        dav1d_picture_unref(&decoder->current);
    }
    dav1d_data_unref(&decoder->pending);
    for (uint32_t number = 0; number < decoder->queue.count; number++) {
        uint32_t slot = (decoder->queue.first + number) % decoder->queue.capacity;
        nestegg_free_packet(decoder->queue.packets[slot].packet);
    }
    free(decoder->queue.packets);
    if (decoder->pictures != NULL) {
        dav1d_close(&decoder->pictures);
    }
    if (decoder->sound != NULL) {
        opus_decoder_destroy(decoder->sound);
    }
    if (decoder->demuxer != NULL) {
        nestegg_destroy(decoder->demuxer);
    }
    if (decoder->file != NULL) {
        fclose(decoder->file);
    }
    free(decoder->buffer.frames);
    free(decoder);
}

VideoInfo videoDecoderInfo(const VideoDecoder* decoder) {
    return decoder->info;
}

static bool pushPacket(PacketQueue* queue, nestegg_packet* packet) {
    if (queue->count == queue->capacity) {
        uint32_t capacity = queue->capacity > 0 ? queue->capacity * 2 : 32;
        QueuedPacket* grown = malloc(sizeof(QueuedPacket) * capacity);
        if (grown == NULL) {
            return false;
        }
        for (uint32_t number = 0; number < queue->count; number++) {
            grown[number] = queue->packets[(queue->first + number) % queue->capacity];
        }
        free(queue->packets);
        queue->packets = grown;
        queue->first = 0;
        queue->capacity = capacity;
    }
    queue->packets[(queue->first + queue->count) % queue->capacity].packet = packet;
    queue->count++;
    return true;
}

static nestegg_packet* popPacket(PacketQueue* queue) {
    if (queue->count == 0) {
        return NULL;
    }
    nestegg_packet* packet = queue->packets[queue->first].packet;
    queue->first = (queue->first + 1) % queue->capacity;
    queue->count--;
    return packet;
}

/* Makes room in the sound buffer for the given number of frames more. */
static bool reserveSound(SoundBuffer* buffer, size_t frameCount) {
    if (buffer->first > 0 && buffer->first + buffer->count + frameCount > buffer->capacity) {
        memmove(buffer->frames, buffer->frames + 2 * buffer->first,
                sizeof(float) * 2 * buffer->count);
        buffer->first = 0;
    }
    if (buffer->count + frameCount <= buffer->capacity) {
        return true;
    }
    size_t capacity = buffer->capacity > 0 ? buffer->capacity * 2 : (size_t)VIDEO_SOUND_RATE;
    while (capacity < buffer->count + frameCount) {
        capacity *= 2;
    }
    float* grown = realloc(buffer->frames, sizeof(float) * 2 * capacity);
    if (grown == NULL) {
        return false;
    }
    buffer->frames = grown;
    buffer->capacity = capacity;
    return true;
}

/* Decodes the sound of a packet into the buffer as stereo, dropping the pre-skip. */
static void decodeSound(VideoDecoder* decoder, nestegg_packet* packet) {
    unsigned int chunks = 0;
    nestegg_packet_count(packet, &chunks);
    for (unsigned int chunk = 0; chunk < chunks; chunk++) {
        unsigned char* data = NULL;
        size_t size = 0;
        float decoded[LONGEST_OPUS_FRAMES * 2];
        if (nestegg_packet_data(packet, chunk, &data, &size) != 0) {
            continue;
        }
        int frames = opus_decode_float(decoder->sound, data, (opus_int32)size, decoded,
                                       LONGEST_OPUS_FRAMES, 0);
        uint32_t skipped = 0;
        if (frames > 0) {
            skipped =
                decoder->preSkipLeft < (uint32_t)frames ? decoder->preSkipLeft : (uint32_t)frames;
            decoder->preSkipLeft -= skipped;
        }
        uint32_t kept = frames > 0 ? (uint32_t)frames - skipped : 0;
        SoundBuffer* buffer = &decoder->buffer;
        if (kept == 0 || !reserveSound(buffer, kept)) {
            continue;
        }
        float* target = buffer->frames + 2 * (buffer->first + buffer->count);
        for (size_t frame = 0; frame < kept; frame++) {
            const float* source = decoded + (skipped + frame) * decoder->soundChannels;
            target[2 * frame] = source[0];
            target[2 * frame + 1] = decoder->soundChannels == 2 ? source[1] : source[0];
        }
        buffer->count += kept;
    }
}

/*
 * Reads the next packet of the file: sound is decoded at once, pictures
 * are queued. It returns false at the end of the file.
 */
static bool readPacket(VideoDecoder* decoder) {
    if (decoder->endOfFile) {
        return false;
    }
    nestegg_packet* packet = NULL;
    if (nestegg_read_packet(decoder->demuxer, &packet) <= 0) {
        decoder->endOfFile = true;
        return false;
    }
    unsigned int track = 0;
    nestegg_packet_track(packet, &track);
    if ((int)track == decoder->pictureTrack && pushPacket(&decoder->queue, packet)) {
        return true;
    }
    if ((int)track == decoder->soundTrack && decoder->sound != NULL) {
        decodeSound(decoder, packet);
    }
    nestegg_free_packet(packet);
    return true;
}

/* Moves the next picture packet into the pending data, reading the file as needed. */
static bool nextPictureData(VideoDecoder* decoder) {
    while (decoder->queue.count == 0) {
        if (!readPacket(decoder)) {
            return false;
        }
    }
    nestegg_packet* packet = popPacket(&decoder->queue);
    unsigned char* data = NULL;
    size_t size = 0;
    uint64_t time = 0;
    bool copied = nestegg_packet_data(packet, 0, &data, &size) == 0 &&
                  nestegg_packet_tstamp(packet, &time) == 0;
    uint8_t* target = copied ? dav1d_data_create(&decoder->pending, size) : NULL;
    if (target != NULL) {
        memcpy(target, data, size);
        decoder->pending.m.timestamp = (int64_t)time;
    }
    nestegg_free_packet(packet);
    return target != NULL;
}

static void handOut(const Dav1dPicture* decoded, VideoPicture* picture) {
    *picture = (VideoPicture){
        .width = (uint32_t)decoded->p.w,
        .height = (uint32_t)decoded->p.h,
        .planes = {decoded->data[0], decoded->data[1], decoded->data[2]},
        .strides = {decoded->stride[0], decoded->stride[1], decoded->stride[1]},
        .time = decoded->m.timestamp > 0 ? (uint64_t)decoded->m.timestamp : 0,
    };
}

/* Takes a decoded picture from dav1d, or returns its code: EAGAIN when it needs data. */
static int takePicture(VideoDecoder* decoder, VideoPicture* picture) {
    Dav1dPicture decoded = {0};
    int result = dav1d_get_picture(decoder->pictures, &decoded);
    if (result != 0) {
        return result;
    }
    if (decoded.p.layout != DAV1D_PIXEL_LAYOUT_I420 || decoded.p.bpc != 8) {
        dav1d_picture_unref(&decoded);
        return DAV1D_ERR(EINVAL);
    }
    decoder->current = decoded;
    decoder->hasCurrent = true;
    handOut(&decoded, picture);
    return 0;
}

/*
 * Asks dav1d for a picture and feeds it data until it has one. Once the
 * file has no more data, dav1d hands out the pictures that it still holds
 * when it is asked again without new data, which is how it drains.
 */
bool videoDecoderNextPicture(VideoDecoder* decoder, VideoPicture* picture) {
    if (decoder->hasCurrent) {
        dav1d_picture_unref(&decoder->current);
        decoder->hasCurrent = false;
    }
    for (;;) {
        int result = takePicture(decoder, picture);
        if (result != DAV1D_ERR(EAGAIN)) {
            return result == 0;
        }
        if (decoder->pending.sz == 0 && !nextPictureData(decoder)) {
            return takePicture(decoder, picture) == 0;
        }
        result = dav1d_send_data(decoder->pictures, &decoder->pending);
        if (result < 0 && result != DAV1D_ERR(EAGAIN)) {
            return false;
        }
    }
}

uint32_t videoDecoderReadSound(VideoDecoder* decoder, float* frames, uint32_t frameCount) {
    SoundBuffer* buffer = &decoder->buffer;
    while (decoder->sound != NULL && buffer->count < frameCount && readPacket(decoder)) {
    }
    uint32_t count = buffer->count < frameCount ? (uint32_t)buffer->count : frameCount;
    memcpy(frames, buffer->frames + 2 * buffer->first, sizeof(float) * 2 * count);
    buffer->first += count;
    buffer->count -= count;
    return count;
}
