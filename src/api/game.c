#include "phantom/game.h"

#include "strategy/application/application.h"
#include "strategy/application/gamePanels.h"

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

/* Tells whether an opponent's name holds from 1 to 31 letters and digits. */
static int isOpponentName(const char* name) {
    if (!isGiven(name) || strlen(name) >= 32) {
        return 0;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        int plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                    (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return 0;
        }
    }
    return 1;
}

/* Checks the opponents of the description: each has a plain name of its own. */
static int describesOpponents(const PhantomGame* game) {
    if (game->opponentCount < 0 || (game->opponentCount > 0 && game->opponents == NULL)) {
        fprintf(stderr, "phantom: the game's opponents are missing\n");
        return 0;
    }
    for (int number = 0; number < game->opponentCount; number++) {
        const char* name = game->opponents[number].name;
        if (!isOpponentName(name)) {
            fprintf(stderr,
                    "phantom: opponent %d of the game needs a name of 1 to 31 letters and digits\n",
                    number + 1);
            return 0;
        }
        for (int earlier = 0; earlier < number; earlier++) {
            if (strcmp(game->opponents[earlier].name, name) == 0) {
                fprintf(stderr, "phantom: the game has two opponents named %s\n", name);
                return 0;
            }
        }
    }
    if (game->computerOpponent != NULL && !isOpponentName(game->computerOpponent)) {
        fprintf(stderr, "phantom: the computer opponent's name may only hold letters and digits\n");
        return 0;
    }
    return 1;
}

/* Returns the opponent that fills slots: the one the game names, its first, or the script. */
static const char* computerOpponentOf(const PhantomGame* game) {
    if (game->computerOpponent != NULL) {
        return game->computerOpponent;
    }
    return game->opponentCount > 0 ? game->opponents[0].name : "standard";
}

/*
 * Checks the game's components and systems, as the definitions will lay
 * them out, so a mistake shows at start rather than when a match loads.
 */
static int describesSimulation(const PhantomGame* game) {
    unsigned allParts = PHANTOM_MOD_DEFINITIONS | PHANTOM_MOD_MAPS | PHANTOM_MOD_MISSIONS |
                        PHANTOM_MOD_OPPONENTS | PHANTOM_MOD_BEHAVIOURS;
    if ((game->modding & ~allParts) != 0) {
        fprintf(stderr, "phantom: the game opens a part to mods that does not exist\n");
        return 0;
    }
    if (game->componentCount < 0 || game->systemCount < 0) {
        fprintf(stderr, "phantom: the game's components or systems are missing\n");
        return 0;
    }
    SimulationCode code = {
        .components = game->components,
        .componentCount = (uint32_t)game->componentCount,
        .systems = game->systems,
        .systemCount = (uint32_t)game->systemCount,
    };
    ComponentLayout layout;
    char error[256];
    if (!gameComponentsLayOut(&code, &layout, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return 0;
    }
    return 1;
}

/* Checks that every panel has a handler, and that there are no more than the window can hold. */
static int describesPanels(const PhantomGame* game) {
    if (game->panelCount < 0 || game->panelCount > GAME_PANELS_MAX ||
        (game->panelCount > 0 && game->panels == NULL)) {
        fprintf(stderr, "phantom: the game's panels are missing or more than %d\n",
                GAME_PANELS_MAX);
        return 0;
    }
    for (int number = 0; number < game->panelCount; number++) {
        if (!isGiven(game->panels[number].name) || game->panels[number].onDescribe == NULL) {
            fprintf(stderr, "phantom: panel %d of the game needs a name and onDescribe\n",
                    number + 1);
            return 0;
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
    return describesMissions(game) && describesOpponents(game) && describesSimulation(game) &&
           describesPanels(game);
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
                .opponents = game->opponents,
                .opponentCount = (uint32_t)game->opponentCount,
                .modding = game->modding,
                .panels = game->panels,
                .panelCount = (uint32_t)game->panelCount,
                .simulation =
                    {
                        .components = game->components,
                        .componentCount = (uint32_t)game->componentCount,
                        .systems = game->systems,
                        .systemCount = (uint32_t)game->systemCount,
                    },
            },
        .computerOpponent = computerOpponentOf(game),
    };
    return applicationRun(&application, argumentCount, arguments);
}
