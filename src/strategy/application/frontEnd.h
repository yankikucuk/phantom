#pragma once

#include "engine/data/content.h"
#include "engine/data/settings.h"
#include "engine/platform/platform.h"
#include "engine/ui/keyBindings.h"
#include "strategy/data/mapList.h"
#include "strategy/match/match.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The front end of a strategy game: the menus a player meets before and
 * between matches, built from the engine's menus and widgets, as decision
 * 60 of the project decides. The main menu leads to a skirmish, whose map,
 * computer opponents and fog of war the player chooses, to the missions,
 * the campaigns, the saved games, a multiplayer game hosted or joined, the
 * settings, and out of the game.
 */

enum {
    FRONT_END_TEXT_CAPACITY = 128,
    FRONT_END_MAX_OPPONENT_NAMES = 16,
};

typedef enum FrontEndChoice {
    /* The player left the game. */
    FRONT_END_QUIT,
    /* A match starts from the result's match settings. */
    FRONT_END_PLAY,
    /* A multiplayer game is hosted on the port, or joined at the address. */
    FRONT_END_HOST,
    FRONT_END_JOIN,
    /* A campaign starts, or goes on from the player's progress. */
    FRONT_END_CAMPAIGN,
} FrontEndChoice;

/* What the front end needs to know of the game. */
typedef struct FrontEndSetup {
    Platform* platform;
    const GameDefinitions* definitions;
    const char* gameFolder;
    const ContentFolders* content;
    /* The player's folder for the game, ending in a separator, where saved games lie. */
    const char* saveFolder;
    /* The player's settings, which the settings screen changes and writes into the folder. */
    GameSettings* settings;
    /* The keys of the interface's actions, which the settings screen rebinds. */
    KeyBindings* keys;
    /* The computer opponents that skirmishes offer, the first chosen by default. */
    const char* opponentNames[FRONT_END_MAX_OPPONENT_NAMES];
    uint32_t opponentCount;
    /* The campaigns of the game, which campaign.h finds, by file name and title. */
    uint32_t campaignCount;
    const char* campaignNames[FRONT_END_MAX_OPPONENT_NAMES];
    const char* campaignTitles[FRONT_END_MAX_OPPONENT_NAMES];
} FrontEndSetup;

typedef struct FrontEndResult {
    FrontEndChoice choice;
    /* The match to play, whose texts point into this result. */
    MatchSettings match;
    char mapName[MAP_NAME_CAPACITY];
    char loadPath[FRONT_END_TEXT_CAPACITY * 4];
    /* The player's name, and the port or the address of a multiplayer game. */
    char playerName[FRONT_END_TEXT_CAPACITY];
    uint16_t port;
    char address[FRONT_END_TEXT_CAPACITY];
    /* The campaign that the player chose. */
    char campaign[FRONT_END_TEXT_CAPACITY];
} FrontEndResult;

/*
 * Shows the menus until the player chooses something to play or leaves,
 * and writes the choice into the result. The match settings it fills name
 * the game folder of the setup; the caller adds the game's code and mods.
 */
void frontEndRun(const FrontEndSetup* setup, FrontEndResult* result);

/*
 * The front end frame by frame, as frontEndRun drives it from the window's
 * events and tests drive it from input of their own. The result belongs to
 * the caller and must outlive the front end.
 */
typedef struct FrontEnd FrontEnd;

/* Creates the front end at its main menu. It returns NULL when the fonts cannot be loaded. */
FrontEnd* frontEndCreate(const FrontEndSetup* setup, FrontEndResult* result);

/* Answers one frame of input and draws it. It returns true once the player has chosen. */
bool frontEndFrame(FrontEnd* front, const PlatformInput* input);

void frontEndDestroy(FrontEnd* front);
