#include "phantom/game.h"

#include "strategy/application/application.h"

#include <stdio.h>
#include <stdlib.h>

/* Tells whether a text of the description is given and not empty. */
static int isGiven(const char* text) {
    return text != NULL && text[0] != '\0';
}

/* Checks the description, and writes what is wrong with it to the standard error. */
static int describesGame(const PhantomGame* game) {
    if (game == NULL) {
        fprintf(stderr, "phantom: phantomRun needs the description of a game\n");
        return 0;
    }
    if (game->interfaceVersion != PHANTOM_VERSION_MAJOR) {
        fprintf(stderr,
                "phantom: the game was written for version %d of the interface, "
                "but this engine has version %d\n",
                game->interfaceVersion, PHANTOM_VERSION_MAJOR);
        return 0;
    }
    if (!isGiven(game->name) || !isGiven(game->version) || !isGiven(game->dataFolder) ||
        !isGiven(game->defaultMap)) {
        fprintf(stderr, "phantom: the game's description needs a name, a version, "
                        "a data folder and a default map\n");
        return 0;
    }
    return 1;
}

int phantomRun(const PhantomGame* game, int argumentCount, char** arguments) {
    if (!describesGame(game)) {
        return EXIT_FAILURE;
    }
    ApplicationGame application = {
        .name = game->name,
        .version = game->version,
        .dataFolder = game->dataFolder,
        .defaultMap = game->defaultMap,
    };
    return applicationRun(&application, argumentCount, arguments);
}
