/*
 * The packaging tool phantomPack prepares a game for release. Its first
 * command turns the game's FLAC and WAV masters into the Opus files that a
 * released game holds, as docs/decisions/audio.md decides:
 *
 *   phantomPack sounds [--game folder]
 *
 * It runs from the repository root, where the game folder defaults to
 * games/proving, and encodes only the masters that changed since its last
 * run. The engine plays the masters while they are there and the Opus
 * files of packed/ once they are gone, so a release leaves the masters out.
 */

#include "engine/pack/soundPacking.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ERROR_CAPACITY = 512,
};

static void printUsage(void) {
    fprintf(stderr, "usage: phantomPack sounds [--game folder]\n");
}

int main(int argumentCount, char** arguments) {
    const char* gameFolder = "games/proving";
    if (argumentCount < 2 || strcmp(arguments[1], "sounds") != 0) {
        printUsage();
        return EXIT_FAILURE;
    }
    for (int index = 2; index < argumentCount; index += 2) {
        if (strcmp(arguments[index], "--game") != 0 || index + 1 >= argumentCount) {
            printUsage();
            return EXIT_FAILURE;
        }
        gameFolder = arguments[index + 1];
    }
    SoundPackReport report;
    char error[ERROR_CAPACITY];
    if (!soundPackGame(gameFolder, &report, error, sizeof error)) {
        fprintf(stderr, "phantomPack: %s\n", error);
        return EXIT_FAILURE;
    }
    printf("sounds: %u encoded, %u unchanged\n", report.encoded, report.skipped);
    return EXIT_SUCCESS;
}
