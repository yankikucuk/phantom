#include "engine/video/videoDecoder.h"

#include <dav1d/dav1d.h>
#include <nestegg/nestegg.h>
#include <opus.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * dav1d keeps this function out of its public headers, but builds it for
 * its own tests and exports it; it masks the processor features that
 * dav1d may use, and zero leaves only the portable C.
 */
void dav1d_set_cpu_flags_mask(unsigned mask); // NOLINT(readability-identifier-naming)

enum {
    NO_TRACK = -1,
    /* The longest Opus packet lasts 120 milliseconds, this many frames at 48 kHz. */
    LONGEST_OPUS_FRAMES = 5760,
    /* The shortest Opus frame lasts 2.5 milliseconds, this many frames at 48 kHz. */
    SHORTEST_OPUS_FRAMES = 120,
    /* The header of an Opus stream names its channels in byte 9 and its pre-skip in bytes 10
       and 11. */
    OPUS_HEAD_SIZE = 19,
    /* The CodecPrivate of AV1, av1C, starts with four bytes before the sequence header. */
    AV1_CONFIGURATION_SIZE = 4,
    AV1_CONFIGURATION_MARKER = 0x81,
    /* The BlockAddID of the opacity in a transparent video, as for VP8 and VP9. */
    OPACITY_ADDITION = 1,
    /* Pictures of the opacity that wait for the picture of their time. */
    WAITING_OPACITY_CAPACITY = 8,
    /* A gap at the start of the sound after a seek is filled with at most this much silence. */
    LONGEST_SOUND_GAP = VIDEO_SOUND_RATE,
};

static const double NANOSECONDS_PER_SECOND = 1e9;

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
    /*
     * The decoder of a transparent video's opacity, the opacity handed out
     * last, and the opacities decoded ahead of the picture of their time.
     */
    Dav1dContext* opacities;
    Dav1dPicture currentOpacity;
    bool hasCurrentOpacity;
    Dav1dPicture waitingOpacities[WAITING_OPACITY_CAPACITY];
    uint32_t waitingOpacityCount;
    /* After a seek: picture packets wait for a key picture, and earlier pictures are dropped. */
    bool awaitingKeyPicture;
    uint64_t dropPicturesBefore;
    OpusDecoder* sound;
    uint32_t soundChannels;
    /* The frames at the start of the sound that the encoder asks to drop. */
    uint32_t preSkip;
    /*
     * The time of the next decoded frame of sound, in frames after the
     * pre-skip, which the first sound packet after the start or a seek
     * sets from its timestamp; frames before dropSoundBefore are dropped.
     */
    bool soundPositionKnown;
    int64_t soundPosition;
    int64_t dropSoundBefore;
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

void videoDecoderUseAssembly(bool used) {
    dav1d_set_cpu_flags_mask(used ? ~0U : 0U);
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
    decoder->preSkip = (uint32_t)head[10] | (uint32_t)head[11] << 8;
    if (decoder->soundChannels < 1 || decoder->soundChannels > 2) {
        return false;
    }
    int status = OPUS_OK;
    decoder->sound = opus_decoder_create(VIDEO_SOUND_RATE, (int)decoder->soundChannels, &status);
    return decoder->sound != NULL && status == OPUS_OK;
}

/*
 * Opens a dav1d decoder. The pictures use one thread for each core; the
 * opacity decodes with one picture in flight, so each packet gives its
 * picture at once and the two streams stay in step.
 */
static bool openDav1d(Dav1dContext** context, bool lowLatency) {
    Dav1dSettings settings;
    dav1d_default_settings(&settings);
    /* Zero lets dav1d use one thread for each core. */
    settings.n_threads = 0;
    settings.max_frame_delay = lowLatency ? 1 : 0;
    settings.logger.callback = NULL;
    return dav1d_open(context, &settings) == 0;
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

static void emptyQueue(PacketQueue* queue) {
    nestegg_packet* packet = NULL;
    while ((packet = popPacket(queue)) != NULL) {
        nestegg_free_packet(packet);
    }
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

/* Appends silent frames, which fill a gap at the start of the sound after a seek. */
static void appendSilence(SoundBuffer* buffer, size_t frameCount) {
    if (frameCount == 0 || !reserveSound(buffer, frameCount)) {
        return;
    }
    memset(buffer->frames + 2 * (buffer->first + buffer->count), 0, sizeof(float) * 2 * frameCount);
    buffer->count += frameCount;
}

/*
 * Takes the position of the sound from the first packet after the start or
 * a seek. A block's time is that of its first decoded frame, which counts
 * the pre-skip, as Matroska's CodecDelay describes, so the frames of the
 * pre-skip lie before zero and are dropped like the frames before a seek's
 * time. Block times are kept in whole milliseconds, which misses a frame's
 * place by up to 24 frames, while every Opus packet starts on the grid of
 * its shortest frame, 2.5 milliseconds, counted from the stream's start;
 * the time is therefore put on that grid.
 */
static void placeSound(VideoDecoder* decoder, nestegg_packet* packet) {
    uint64_t time = 0;
    nestegg_packet_tstamp(packet, &time);
    double frames = (double)time * VIDEO_SOUND_RATE / NANOSECONDS_PER_SECOND;
    int64_t frame = (int64_t)(frames / SHORTEST_OPUS_FRAMES + 0.5) * SHORTEST_OPUS_FRAMES;
    decoder->soundPosition = frame - (int64_t)decoder->preSkip;
    decoder->soundPositionKnown = true;
    int64_t gap = decoder->soundPosition - decoder->dropSoundBefore;
    if (gap > 0) {
        appendSilence(&decoder->buffer,
                      (size_t)(gap < LONGEST_SOUND_GAP ? gap : LONGEST_SOUND_GAP));
    }
}

/* Appends the decoded frames as stereo, leaving out those before the time to drop. */
static void keepSound(VideoDecoder* decoder, const float* decoded, uint32_t frames) {
    uint32_t skipped = 0;
    if (decoder->soundPosition < decoder->dropSoundBefore) {
        int64_t early = decoder->dropSoundBefore - decoder->soundPosition;
        skipped = early < (int64_t)frames ? (uint32_t)early : frames;
    }
    decoder->soundPosition += frames;
    uint32_t kept = frames - skipped;
    SoundBuffer* buffer = &decoder->buffer;
    if (kept == 0 || !reserveSound(buffer, kept)) {
        return;
    }
    float* target = buffer->frames + 2 * (buffer->first + buffer->count);
    for (size_t frame = 0; frame < kept; frame++) {
        const float* source = decoded + (skipped + frame) * decoder->soundChannels;
        target[2 * frame] = source[0];
        target[2 * frame + 1] = decoder->soundChannels == 2 ? source[1] : source[0];
    }
    buffer->count += kept;
}

/* Decodes the sound of a packet into the buffer. */
static void decodeSound(VideoDecoder* decoder, nestegg_packet* packet) {
    if (!decoder->soundPositionKnown) {
        placeSound(decoder, packet);
    }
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
        if (frames > 0) {
            keepSound(decoder, decoded, (uint32_t)frames);
        }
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

/* Returns the first queued picture packet without taking it, reading the file as needed. */
static nestegg_packet* peekPicturePacket(VideoDecoder* decoder) {
    while (decoder->queue.count == 0) {
        if (!readPacket(decoder)) {
            return NULL;
        }
    }
    return decoder->queue.packets[decoder->queue.first].packet;
}

/* Reads a sequence header from AV1 data, which may start with the four bytes of av1C. */
static bool parseSequence(const unsigned char* data, size_t size, Dav1dSequenceHeader* sequence) {
    if (size > AV1_CONFIGURATION_SIZE && data[0] == AV1_CONFIGURATION_MARKER) {
        data += AV1_CONFIGURATION_SIZE;
        size -= AV1_CONFIGURATION_SIZE;
    }
    return size > 0 && dav1d_parse_sequence_header(sequence, data, size) == 0;
}

static uint32_t bitDepthOf(const Dav1dSequenceHeader* sequence) {
    return sequence->hbd == 0 ? 8U : (sequence->hbd == 1 ? 10U : 12U);
}

/*
 * Learns the bit depth and range of the pictures from the track's av1C,
 * or else from the first picture packet, which starts with the sequence
 * header, so the graphics card can be prepared before the first picture.
 */
static bool readPictureFormat(VideoDecoder* decoder) {
    unsigned char* data = NULL;
    size_t size = 0;
    Dav1dSequenceHeader sequence;
    bool found = nestegg_track_codec_data(decoder->demuxer, (unsigned int)decoder->pictureTrack, 0,
                                          &data, &size) == 0 &&
                 parseSequence(data, size, &sequence);
    nestegg_packet* first = found ? NULL : peekPicturePacket(decoder);
    if (first != NULL) {
        found = nestegg_packet_data(first, 0, &data, &size) == 0 &&
                parseSequence(data, size, &sequence);
    }
    if (!found || sequence.layout != DAV1D_PIXEL_LAYOUT_I420) {
        return false;
    }
    decoder->info.bitDepth = bitDepthOf(&sequence);
    decoder->info.fullRange = sequence.color_range != 0;
    return true;
}

/*
 * Prepares the opacity of a track whose AlphaMode is set: the first
 * picture packet's addition must hold an AV1 sequence of the pictures'
 * bit depth, whose brightness plane is the opacity. A track without one
 * plays as an opaque video.
 */
static bool openOpacity(VideoDecoder* decoder, unsigned int alphaMode) {
    nestegg_packet* first = alphaMode == 1 ? peekPicturePacket(decoder) : NULL;
    unsigned char* data = NULL;
    size_t size = 0;
    Dav1dSequenceHeader sequence;
    if (first == NULL ||
        nestegg_packet_additional_data(first, OPACITY_ADDITION, &data, &size) != 0 ||
        !parseSequence(data, size, &sequence)) {
        return true;
    }
    bool layoutFits =
        sequence.layout == DAV1D_PIXEL_LAYOUT_I400 || sequence.layout == DAV1D_PIXEL_LAYOUT_I420;
    if (!layoutFits || bitDepthOf(&sequence) != decoder->info.bitDepth ||
        !openDav1d(&decoder->opacities, true)) {
        return false;
    }
    decoder->info.hasAlpha = true;
    decoder->info.alphaFullRange = sequence.color_range != 0;
    return true;
}

static bool openPictures(VideoDecoder* decoder) {
    nestegg_video_params parameters;
    if (nestegg_track_video_params(decoder->demuxer, (unsigned int)decoder->pictureTrack,
                                   &parameters) != 0) {
        return false;
    }
    decoder->info.width = parameters.width;
    decoder->info.height = parameters.height;
    return readPictureFormat(decoder) && openDav1d(&decoder->pictures, false) &&
           openOpacity(decoder, parameters.alpha_mode);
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
    decoder->info.canSeek = nestegg_has_cues(decoder->demuxer) != 0;
    /* The sound opens first, because learning the pictures' format may read sound packets. */
    if (decoder->soundTrack != NO_TRACK && !openSound(decoder)) {
        fail(error, errorCapacity, path, "the sound of the video must be mono or stereo Opus");
        videoDecoderClose(decoder);
        return NULL;
    }
    decoder->info.hasSound = decoder->sound != NULL;
    if (decoder->pictureTrack == NO_TRACK || !openPictures(decoder)) {
        fail(error, errorCapacity, path,
             "the video holds no 4:2:0 AV1 pictures of 8, 10 or 12 bits that can be decoded");
        videoDecoderClose(decoder);
        return NULL;
    }
    return decoder;
}

static void releaseOpacities(VideoDecoder* decoder) {
    if (decoder->hasCurrentOpacity) {
        dav1d_picture_unref(&decoder->currentOpacity);
        decoder->hasCurrentOpacity = false;
    }
    for (uint32_t number = 0; number < decoder->waitingOpacityCount; number++) {
        dav1d_picture_unref(&decoder->waitingOpacities[number]);
    }
    decoder->waitingOpacityCount = 0;
}

void videoDecoderClose(VideoDecoder* decoder) {
    if (decoder == NULL) {
        return;
    }
    if (decoder->hasCurrent) {
        dav1d_picture_unref(&decoder->current);
    }
    releaseOpacities(decoder);
    dav1d_data_unref(&decoder->pending);
    emptyQueue(&decoder->queue);
    free(decoder->queue.packets);
    if (decoder->pictures != NULL) {
        dav1d_close(&decoder->pictures);
    }
    if (decoder->opacities != NULL) {
        dav1d_close(&decoder->opacities);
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

/* Keeps an opacity that dav1d gave out until the picture of its time asks for it. */
static void keepOpacity(VideoDecoder* decoder, const Dav1dPicture* opacity) {
    if (decoder->waitingOpacityCount == WAITING_OPACITY_CAPACITY) {
        dav1d_picture_unref(&decoder->waitingOpacities[0]);
        memmove(decoder->waitingOpacities, decoder->waitingOpacities + 1,
                sizeof(Dav1dPicture) * (WAITING_OPACITY_CAPACITY - 1));
        decoder->waitingOpacityCount--;
    }
    decoder->waitingOpacities[decoder->waitingOpacityCount++] = *opacity;
}

static void takeOpacities(VideoDecoder* decoder) {
    Dav1dPicture opacity = {0};
    while (dav1d_get_picture(decoder->opacities, &opacity) == 0) {
        keepOpacity(decoder, &opacity);
        opacity = (Dav1dPicture){0};
    }
}

/* Hands the opacity of a picture packet to its decoder, if the video is transparent. */
static void decodeOpacity(VideoDecoder* decoder, nestegg_packet* packet, uint64_t time) {
    unsigned char* data = NULL;
    size_t size = 0;
    if (decoder->opacities == NULL ||
        nestegg_packet_additional_data(packet, OPACITY_ADDITION, &data, &size) != 0 || size == 0) {
        return;
    }
    Dav1dData input = {0};
    uint8_t* target = dav1d_data_create(&input, size);
    if (target == NULL) {
        return;
    }
    memcpy(target, data, size);
    input.m.timestamp = (int64_t)time;
    while (input.sz > 0) {
        int result = dav1d_send_data(decoder->opacities, &input);
        if (result != DAV1D_ERR(EAGAIN)) {
            break;
        }
        takeOpacities(decoder);
    }
    dav1d_data_unref(&input);
    takeOpacities(decoder);
}

/*
 * Moves the next picture packet into the pending data, reading the file as
 * needed. After a seek, packets that hold no key picture are skipped until
 * one does, because the pictures before it are gone.
 */
static bool nextPictureData(VideoDecoder* decoder) {
    nestegg_packet* packet = NULL;
    for (;;) {
        if (peekPicturePacket(decoder) == NULL) {
            return false;
        }
        packet = popPacket(&decoder->queue);
        bool predicted = nestegg_packet_has_keyframe(packet) == NESTEGG_PACKET_HAS_KEYFRAME_FALSE;
        if (!decoder->awaitingKeyPicture || !predicted) {
            break;
        }
        nestegg_free_packet(packet);
    }
    decoder->awaitingKeyPicture = false;
    unsigned char* data = NULL;
    size_t size = 0;
    uint64_t time = 0;
    bool copied = nestegg_packet_data(packet, 0, &data, &size) == 0 &&
                  nestegg_packet_tstamp(packet, &time) == 0;
    uint8_t* target = copied ? dav1d_data_create(&decoder->pending, size) : NULL;
    if (target != NULL) {
        memcpy(target, data, size);
        decoder->pending.m.timestamp = (int64_t)time;
        decodeOpacity(decoder, packet, time);
    }
    nestegg_free_packet(packet);
    return target != NULL;
}

/*
 * Finds the opacity of the picture's time among those waiting, dropping
 * older ones; without one, the opacity handed out last stays.
 */
static const Dav1dPicture* opacityFor(VideoDecoder* decoder, int64_t time) {
    uint32_t used = 0;
    while (used < decoder->waitingOpacityCount &&
           decoder->waitingOpacities[used].m.timestamp <= time) {
        Dav1dPicture* candidate = &decoder->waitingOpacities[used];
        used++;
        if (candidate->m.timestamp == time) {
            if (decoder->hasCurrentOpacity) {
                dav1d_picture_unref(&decoder->currentOpacity);
            }
            decoder->currentOpacity = *candidate;
            decoder->hasCurrentOpacity = true;
            *candidate = (Dav1dPicture){0};
        } else {
            dav1d_picture_unref(candidate);
        }
    }
    memmove(decoder->waitingOpacities, decoder->waitingOpacities + used,
            sizeof(Dav1dPicture) * (decoder->waitingOpacityCount - used));
    decoder->waitingOpacityCount -= used;
    if (!decoder->hasCurrentOpacity || decoder->currentOpacity.m.timestamp != time) {
        return NULL;
    }
    const Dav1dPicture* opacity = &decoder->currentOpacity;
    bool fits = opacity->p.w == (int)decoder->info.width &&
                opacity->p.h == (int)decoder->info.height &&
                (uint32_t)opacity->p.bpc == decoder->info.bitDepth;
    return fits ? opacity : NULL;
}

static void handOut(VideoDecoder* decoder, const Dav1dPicture* decoded, VideoPicture* picture) {
    *picture = (VideoPicture){
        .width = (uint32_t)decoded->p.w,
        .height = (uint32_t)decoded->p.h,
        .planes = {decoded->data[0], decoded->data[1], decoded->data[2], NULL},
        .strides = {decoded->stride[0], decoded->stride[1], decoded->stride[1], 0},
        .time = decoded->m.timestamp > 0 ? (uint64_t)decoded->m.timestamp : 0,
    };
    const Dav1dPicture* opacity =
        decoder->opacities != NULL ? opacityFor(decoder, decoded->m.timestamp) : NULL;
    if (opacity != NULL) {
        picture->planes[3] = opacity->data[0];
        picture->strides[3] = opacity->stride[0];
    }
}

/* Takes a decoded picture from dav1d, or returns its code: EAGAIN when it needs data. */
static int takePicture(VideoDecoder* decoder, VideoPicture* picture) {
    Dav1dPicture decoded = {0};
    int result = dav1d_get_picture(decoder->pictures, &decoded);
    if (result != 0) {
        return result;
    }
    if (decoded.p.layout != DAV1D_PIXEL_LAYOUT_I420 ||
        (uint32_t)decoded.p.bpc != decoder->info.bitDepth) {
        dav1d_picture_unref(&decoded);
        return DAV1D_ERR(EINVAL);
    }
    decoder->current = decoded;
    decoder->hasCurrent = true;
    handOut(decoder, &decoded, picture);
    return 0;
}

/*
 * Asks dav1d for a picture and feeds it data until it has one. Once the
 * file has no more data, dav1d hands out the pictures that it still holds
 * when it is asked again without new data, which is how it drains.
 */
static bool decodePicture(VideoDecoder* decoder, VideoPicture* picture) {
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

static void releaseCurrent(VideoDecoder* decoder) {
    if (decoder->hasCurrent) {
        dav1d_picture_unref(&decoder->current);
        decoder->hasCurrent = false;
    }
}

/* Decodes the next picture, dropping those before the time that a seek went to. */
bool videoDecoderNextPicture(VideoDecoder* decoder, VideoPicture* picture) {
    for (;;) {
        releaseCurrent(decoder);
        if (!decodePicture(decoder, picture)) {
            return false;
        }
        if (picture->time >= decoder->dropPicturesBefore) {
            decoder->dropPicturesBefore = 0;
            return true;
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

bool videoDecoderSeek(VideoDecoder* decoder, uint64_t time) {
    if (!decoder->info.canSeek ||
        nestegg_track_seek(decoder->demuxer, (unsigned int)decoder->pictureTrack, time) != 0) {
        return false;
    }
    /* Everything decoded or read before the seek belongs to the old place. */
    releaseCurrent(decoder);
    releaseOpacities(decoder);
    dav1d_data_unref(&decoder->pending);
    emptyQueue(&decoder->queue);
    dav1d_flush(decoder->pictures);
    if (decoder->opacities != NULL) {
        dav1d_flush(decoder->opacities);
    }
    decoder->endOfFile = false;
    decoder->awaitingKeyPicture = true;
    decoder->dropPicturesBefore = time;
    decoder->buffer.first = 0;
    decoder->buffer.count = 0;
    if (decoder->sound != NULL) {
        opus_decoder_ctl(decoder->sound, OPUS_RESET_STATE);
    }
    decoder->soundPositionKnown = false;
    decoder->dropSoundBefore =
        (int64_t)((double)time * VIDEO_SOUND_RATE / NANOSECONDS_PER_SECOND + 0.5);
    return true;
}
