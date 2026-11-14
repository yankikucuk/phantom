#pragma once

#include "simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * What a running mission shows the players: its title, its objectives, its
 * latest messages and the outcome for every player. The mission script
 * changes this status through its actions, and the interface reads it to
 * draw the objectives, the messages and the end of the mission. It holds
 * no Lua types, so the interface can read it without the script host.
 *
 * Texts are UTF-8, as the script wrote them, cut to their capacity at the
 * end of a whole character.
 */

enum {
    MISSION_TEXT_CAPACITY = 160,
    MISSION_KEY_CAPACITY = 32,
    MISSION_MAX_OBJECTIVES = 8,
    /* The status keeps this many of the latest messages, and older ones give way. */
    MISSION_MAX_MESSAGES = 4,
};

/* The states of an objective. */
typedef enum MissionObjectiveState {
    MISSION_OBJECTIVE_OPEN,
    MISSION_OBJECTIVE_DONE,
    MISSION_OBJECTIVE_FAILED,
} MissionObjectiveState;

/* An objective, which the script names by its key and describes by its text. */
typedef struct MissionObjective {
    char key[MISSION_KEY_CAPACITY];
    char text[MISSION_TEXT_CAPACITY];
    uint8_t state;
} MissionObjective;

/* A message, which shows from the tick it was given until the tick it ends. */
typedef struct MissionMessage {
    char text[MISSION_TEXT_CAPACITY];
    uint32_t shownTick;
    uint32_t endTick;
} MissionMessage;

/* The outcome of a mission for one player. */
typedef enum MissionOutcome {
    MISSION_UNDECIDED,
    MISSION_WON,
    MISSION_LOST,
} MissionOutcome;

/*
 * The status of a mission. The messages are in the order in which they
 * were given, the newest last. The mission is over as soon as the script
 * has decided the outcome of any player, and the first outcome of a player
 * stays.
 */
typedef struct MissionStatus {
    char title[MISSION_TEXT_CAPACITY];
    uint32_t objectiveCount;
    MissionObjective objectives[MISSION_MAX_OBJECTIVES];
    uint32_t messageCount;
    MissionMessage messages[MISSION_MAX_MESSAGES];
    uint8_t outcomes[WORLD_MAX_PLAYERS];
    bool over;
} MissionStatus;
