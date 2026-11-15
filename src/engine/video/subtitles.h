#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The subtitles of a video, read from an SRT file, as the owner decided:
 * one file per language beside the video, such as videos/tour.en.srt, so
 * a video is never encoded again when it is translated. SRT is what
 * translators' tools write: numbered blocks of a time range in the form
 * 00:00:01,000 --> 00:00:05,000 followed by up to a few lines of text and
 * an empty line. The text is UTF-8; the lines of a block are joined with a
 * space, because the interface wraps them to its own width.
 */

enum {
    SUBTITLE_TEXT_CAPACITY = 256,
    SUBTITLE_ERROR_CAPACITY = 256,
};

typedef struct Subtitle {
    /* The time range in nanoseconds from the start of the video. */
    uint64_t start;
    uint64_t end;
    char text[SUBTITLE_TEXT_CAPACITY];
} Subtitle;

typedef struct Subtitles {
    uint32_t count;
    Subtitle* entries;
} Subtitles;

/*
 * Reads an SRT file. It returns false and writes the reason, with the line
 * number, when the file cannot be read or a block is malformed.
 */
bool subtitlesLoad(const char* path, Subtitles* subtitles, char* error, size_t errorCapacity);

/* Frees the subtitles. */
void subtitlesRelease(Subtitles* subtitles);

/* Returns the text shown at the time, or NULL when no subtitle shows then. */
const char* subtitlesAt(const Subtitles* subtitles, uint64_t time);
