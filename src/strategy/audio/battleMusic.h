#pragma once

#include "strategy/data/audioDefinitions.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Music that follows the battle, as audio.lua's battleMusic describes it.
 * The audio measures, on every tick, how fiercely the local player is
 * fought: how many of its entities lost health and how many shots,
 * landings and deaths it heard near its forces. A sum of points that fades
 * by half over a half-life keeps that measure, and the levels of the
 * battle music, from the calmest to the fiercest, choose the music: a
 * level is entered at once when the measure reaches it, as battles break
 * out suddenly, and is left for a calmer one only after the measure has
 * stayed below its bound for a while, so the music does not flap while a
 * battle flares and dies down.
 *
 * It reads only what the snapshot shows the player and lies outside the
 * simulation, so it may use floating point and changes nothing in the
 * game. Missions that choose music with mission.playMusic take precedence,
 * which gameAudio.c decides.
 */

/* What one tick showed of the battle around the local player. */
typedef struct BattleObservation {
    /* The player's entities that lost health since the tick before. */
    uint32_t attacked;
    /* The shots, landings and deaths heard near the player's forces. */
    uint32_t combat;
} BattleObservation;

/*
 * The memory that the observation needs: every entity's health on the
 * tick before, by the index of its handle, as the interface keeps it for
 * the minimap's signals.
 */
typedef struct BattleWatch {
    uint32_t tick;
    bool watched;
    Handle entities[WORLD_MAX_ENTITIES];
    Fixed healths[WORLD_MAX_ENTITIES];
} BattleWatch;

/* Where the music stands: the measure, the level that plays and the next piece of each level. */
typedef struct BattleMood {
    float measure;
    uint32_t level;
    /* The ticks that the measure has stayed below the bound of the level that plays. */
    uint32_t calmTicks;
    uint32_t nextPieces[AUDIO_MAX_BATTLE_LEVELS];
} BattleMood;

/*
 * Reads the battle of the tick from the snapshot: the local player's
 * entities that lost health since the tick before, which counts only when
 * the snapshot follows the one before, and the shots, landings and deaths
 * that the player hears (its own, or seen under the fog of war; without a
 * view, all) within the distance of one of its entities.
 */
BattleObservation battleObserve(BattleWatch* watch, const WorldSnapshot* snapshot,
                                const VisibilityView* visibility, uint8_t localPlayer,
                                float nearCells);

/* Starts at the calmest level with nothing measured. */
void battleMoodStart(BattleMood* mood);

/*
 * Adds the observation of a tick to the measure, after the measure has
 * faded by a tick, and moves between levels. It returns true when the
 * level changed, after which battleMoodNextPiece tells what to play.
 */
bool battleMoodStep(BattleMood* mood, const BattleMusic* music, BattleObservation observation);

/* Returns the number of the piece of music that the level that plays takes next, in turn. */
uint32_t battleMoodNextPiece(BattleMood* mood, const BattleMusic* music);
