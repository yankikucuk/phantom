/*
 * The packaging tool phantomPack prepares a game for release. Its first
 * command turns the game's FLAC and WAV masters into the Opus files that a
 * released game holds, as docs/decisions/audio.md decides:
 *
 *   phantomPack sounds [--game folder]
 *
 * Its second command packs a mod's folder into the .phm file that players
 * give a game with --mod, after checking the mod's manifest:
 *
 *   phantomPack mod <folder> <file.phm>
 *
 * The game folder defaults to the current folder. It encodes only the masters that changed since
 * its last run. The engine plays the masters while they are there and the Opus files of packed/
 * once they are gone, so a release leaves the masters out.
 */

#include "engine/pack/soundPacking.h"
#include "strategy/data/mods.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ERROR_CAPACITY = 512,
};

static void printUsage(void) {
    fprintf(stderr, "usage: phantomPack sounds [--game folder]\n"
                    "       phantomPack mod <folder> <file.phm>\n");
}

/* Packs the mod in the folder into a .phm file that players give the game with --mod. */
static int packMod(const char* folder, const char* path) {
    char error[ERROR_CAPACITY];
    if (!modsPack(folder, path, error, sizeof error)) {
        fprintf(stderr, "phantomPack: %s\n", error);
        return EXIT_FAILURE;
    }
    printf("mod: packed %s into %s\n", folder, path);
    return EXIT_SUCCESS;
}

int main(int argumentCount, char** arguments) {
    const char* gameFolder = ".";
    if (argumentCount == 4 && strcmp(arguments[1], "mod") == 0) {
        return packMod(arguments[2], arguments[3]);
    }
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
