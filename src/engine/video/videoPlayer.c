#include "engine/video/videoPlayer.h"

#include <stdio.h>
#include <stdlib.h>

static const double NANOSECONDS_PER_SECOND = 1e9;

struct VideoPlayer {
    Platform* platform;
    VideoDecoder* decoder;
    VideoInfo info;
    GraphicsVideo* picture;
    bool pictureUploaded;
    uint32_t picturesShown;
    /* The next picture, already decoded but not yet due; its planes stay valid until the next. */
    VideoPicture next;
    bool hasNext;
    bool picturesEnded;
    Subtitles subtitles;
    double soundLatency;
    /* The frames of sound that the mixer has taken, which set the clock while the sound plays. */
    uint64_t soundFramesTaken;
    bool soundPlays;
    bool soundEnded;
    /* The time that the caller reported, which sets the clock without sound. */
    double reportedTime;
};

static void takeNextPicture(VideoPlayer* player) {
    player->hasNext = videoDecoderNextPicture(player->decoder, &player->next);
    player->picturesEnded = !player->hasNext;
}

VideoPlayer* videoPlayerOpen(Platform* platform, const char* videoPath, const char* subtitlePath,
                             double soundLatency, char* error, size_t errorCapacity) {
    VideoPlayer* player = calloc(1, sizeof *player);
    if (player == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the video");
        return NULL;
    }
    player->platform = platform;
    player->soundLatency = soundLatency;
    player->decoder = videoDecoderOpen(videoPath, error, errorCapacity);
    if (player->decoder == NULL) {
        free(player);
        return NULL;
    }
    player->info = videoDecoderInfo(player->decoder);
    player->soundEnded = !player->info.hasSound;
    if (platform != NULL) {
        player->picture = graphicsCreateVideo(platform, player->info.width, player->info.height);
        if (player->picture == NULL) {
            snprintf(error, errorCapacity, "%s: the pictures cannot go to the graphics card",
                     videoPath);
            videoPlayerClose(player);
            return NULL;
        }
    }
    char subtitleError[SUBTITLE_ERROR_CAPACITY];
    if (subtitlePath != NULL &&
        !subtitlesLoad(subtitlePath, &player->subtitles, subtitleError, sizeof subtitleError)) {
        player->subtitles = (Subtitles){0};
    }
    takeNextPicture(player);
    return player;
}

void videoPlayerClose(VideoPlayer* player) {
    if (player == NULL) {
        return;
    }
    if (player->picture != NULL) {
        graphicsDestroyVideo(player->platform, player->picture);
    }
    subtitlesRelease(&player->subtitles);
    videoDecoderClose(player->decoder);
    free(player);
}

static uint32_t readSound(void* owner, float* frames, uint32_t frameCount) {
    VideoPlayer* player = owner;
    player->soundPlays = true;
    uint32_t read = videoDecoderReadSound(player->decoder, frames, frameCount);
    player->soundFramesTaken += read;
    player->soundEnded = read < frameCount;
    return read;
}

MixerStream videoPlayerSoundStream(VideoPlayer* player) {
    return (MixerStream){readSound, player};
}

double videoPlayerTime(const VideoPlayer* player) {
    if (!player->soundPlays || player->soundEnded) {
        return player->reportedTime;
    }
    double heard = (double)player->soundFramesTaken / VIDEO_SOUND_RATE - player->soundLatency;
    return heard > 0.0 ? heard : 0.0;
}

void videoPlayerAdvance(VideoPlayer* player, double seconds) {
    /* Once the sound has ended, the reported time carries on from where the sound left off. */
    if (player->soundPlays && !player->soundEnded) {
        player->reportedTime = videoPlayerTime(player);
    } else {
        player->reportedTime += seconds;
    }
    uint64_t now = (uint64_t)(videoPlayerTime(player) * NANOSECONDS_PER_SECOND);
    /*
     * Every due picture is uploaded in turn, because its planes last only
     * until the next is decoded; a video that fell behind thus catches up
     * within one frame, and the latest due picture is the one that shows.
     */
    while (player->hasNext && player->next.time <= now) {
        player->picturesShown++;
        if (player->picture != NULL) {
            graphicsUpdateVideo(player->platform, player->picture, player->next.planes,
                                player->next.strides);
            player->pictureUploaded = true;
        }
        takeNextPicture(player);
    }
}

bool videoPlayerFinished(const VideoPlayer* player) {
    return player->picturesEnded && (player->soundEnded || !player->soundPlays);
}

const GraphicsVideo* videoPlayerPicture(const VideoPlayer* player) {
    return player->pictureUploaded ? player->picture : NULL;
}

void videoPlayerSize(const VideoPlayer* player, uint32_t* width, uint32_t* height) {
    *width = player->info.width;
    *height = player->info.height;
}

const char* videoPlayerSubtitle(const VideoPlayer* player) {
    return subtitlesAt(&player->subtitles,
                       (uint64_t)(videoPlayerTime(player) * NANOSECONDS_PER_SECOND));
}

uint32_t videoPlayerPicturesShown(const VideoPlayer* player) {
    return player->picturesShown;
}
