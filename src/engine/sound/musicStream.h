#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Music that is decoded while it plays, as audio.md decides, because a
 * piece of several minutes would take tens of megabytes in memory. A
 * stream reads FLAC, WAV or Ogg Opus files, always gives stereo frames at
 * 48 kHz and starts again from the beginning when the piece ends. FLAC and
 * WAV music must be recorded at 48 kHz, because streaming leaves no room
 * for resampling; Opus is always at 48 kHz.
 */
typedef struct MusicStream MusicStream;

/*
 * Opens a piece of music. It returns NULL and writes the reason into the
 * error buffer when the file cannot be opened, is not at 48 kHz or has
 * neither one nor two channels. The caller closes it with musicStreamClose.
 */
MusicStream* musicStreamOpen(const char* path, char* error, size_t errorCapacity);

/* Closes the file and frees the stream. */
void musicStreamClose(MusicStream* stream);

/*
 * Writes the next frames of the piece into the buffer as interleaved
 * stereo, going back to the beginning at its end. A piece that cannot be
 * read any further gives silence.
 */
void musicStreamRead(MusicStream* stream, float* frames, uint32_t frameCount);
