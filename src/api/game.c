#include "phantom/game.h"

#include "strategy/application/application.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Tells whether a text of the description is given and not empty. */
static int isGiven(const char* text) {
    return text != NULL && text[0] != '\0';
}

/* Tells whether a mission's name fits the names that maps give, at most 31 bytes. */
static int isMissionName(const char* name) {
    return isGiven(name) && strlen(name) < 32;
}

/* Checks the missions of the description: each has a name of its own. */
static int describesMissions(const PhantomGame* game) {
    if (game->missionCount < 0 || (game->missionCount > 0 && game->missions == NULL)) {
        fprintf(stderr, "phantom: the game's missions are missing\n");
        return 0;
    }
    for (int number = 0; number < game->missionCount; number++) {
        const char* name = game->missions[number].name;
        if (!isMissionName(name)) {
            fprintf(stderr, "phantom: mission %d of the game needs a name of 1 to 31 bytes\n",
                    number + 1);
            return 0;
        }
        for (int earlier = 0; earlier < number; earlier++) {
            if (strcmp(game->missions[earlier].name, name) == 0) {
                fprintf(stderr, "phantom: the game has two missions named %s\n", name);
                return 0;
            }
        }
    }
    return 1;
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
    return describesMissions(game);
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
        .code =
            {
                .name = game->name,
                .version = game->version,
                .missions = game->missions,
                .missionCount = (uint32_t)game->missionCount,
            },
    };
    return applicationRun(&application, argumentCount, arguments);
}
