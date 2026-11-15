#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The sound part of the packaging tool, as audio.md decides: it turns
 * every FLAC and WAV master in a game folder into an Ogg Opus file at
 * 48 kHz, which is what a released game holds. A master at
 * games/proving/assets/sounds/click.flac becomes
 * games/proving/packed/assets/sounds/click.opus, where the engine looks
 * when the master is missing.
 *
 * Only masters that changed since the last run are encoded again. The
 * file packed/sounds.txt keeps one line per master, the checksum of its
 * bytes and its path, and a master whose checksum is unchanged and whose
 * Opus file exists is skipped. Folders named packed are never searched.
 */

/* What a run of the packer did. */
typedef struct SoundPackReport {
    uint32_t encoded;
    uint32_t skipped;
} SoundPackReport;

/*
 * Packs the sounds of the game folder. Mono masters are encoded at 64
 * kilobits per second and stereo masters at 128, which the listener cannot
 * tell from the master for effects and music. It returns false and writes
 * the reason into the error buffer when a master cannot be read or an Opus
 * file cannot be written; the files packed until then stay.
 */
bool soundPackGame(const char* gameFolder, SoundPackReport* report, char* error,
                   size_t errorCapacity);
