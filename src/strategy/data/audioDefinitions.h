#pragma once

#include "engine/data/content.h"

#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Which sound the audio plays for what, read from a game's audio.lua. The
 * simulation never sees these definitions: they only change what the
 * player hears, so they stay out of the definitions hash, like the fonts.
 * Paths are relative to a game folder and may not leave it; they are found
 * in the content folders, so a mod may bring or replace sounds.
 */

enum {
    AUDIO_PATH_CAPACITY = 128,
    /* A sound may name this many files, which are played in turn. */
    AUDIO_MAX_VARIANTS = 4,
    AUDIO_MAX_MUSIC = 16,
    AUDIO_NAME_CAPACITY = 32,
    /* Music that follows the battle has at most this many levels, the calmest first. */
    AUDIO_MAX_BATTLE_LEVELS = 4,
};

/* The sounds of an entity type, by what makes them. */
typedef enum EntitySound {
    ENTITY_SOUND_FIRE,
    ENTITY_SOUND_DEATH,
    ENTITY_SOUND_SELECT,
    ENTITY_SOUND_MOVE,
    ENTITY_SOUND_ATTACK,
    /* Where a projectile of the entity's weapon lands. */
    ENTITY_SOUND_IMPACT,
    ENTITY_SOUND_COUNT,
} EntitySound;

/* The sounds of the game itself. */
typedef enum GameSound {
    GAME_SOUND_BUILDING_PLACED,
    GAME_SOUND_BUILDING_READY,
    GAME_SOUND_UNIT_READY,
    GAME_SOUND_CLICK,
    GAME_SOUND_CANNOT,
    /* The local player's units or buildings came under attack somewhere. */
    GAME_SOUND_UNDER_ATTACK,
    GAME_SOUND_COUNT,
} GameSound;

/* One sound: no file, one file or a few that are played in turn. */
typedef struct SoundChoice {
    uint32_t count;
    char paths[AUDIO_MAX_VARIANTS][AUDIO_PATH_CAPACITY];
} SoundChoice;

typedef struct MusicPiece {
    char name[AUDIO_NAME_CAPACITY];
    char path[AUDIO_PATH_CAPACITY];
} MusicPiece;

/*
 * One level of music that follows the battle: the pieces that play in turn
 * while the battle is this fierce, as numbers of the game's music. Every
 * level after the calmest is entered when the battle's measure reaches
 * enter, and left for a calmer one only after the measure has stayed below
 * leave for lingerTicks, so the music does not change back and forth while
 * a battle flares and dies down.
 */
typedef struct BattleLevel {
    uint32_t pieceCount;
    uint8_t pieces[AUDIO_MAX_VARIANTS];
    float enter;
    float leave;
    uint32_t lingerTicks;
} BattleLevel;

/*
 * Music that follows the battle around the local player, from audio.lua's
 * battleMusic table. The battle is measured in points: every one of the
 * player's entities that loses health on a tick adds attackedPoints, and
 * every shot, landing and death that the player hears within nearCells of
 * the player's forces adds combatPoints; on every tick the sum keeps
 * keepPerTick of itself, so it halves over the half-life that audio.lua
 * gives in seconds. A game without the table has no levels.
 */
typedef struct BattleMusic {
    uint32_t levelCount;
    BattleLevel levels[AUDIO_MAX_BATTLE_LEVELS];
    float attackedPoints;
    float combatPoints;
    float nearCells;
    float keepPerTick;
} BattleMusic;

typedef struct AudioDefinitions {
    SoundChoice entities[DEFINITIONS_MAX_ENTITY_TYPES][ENTITY_SOUND_COUNT];
    SoundChoice game[GAME_SOUND_COUNT];
    uint32_t musicCount;
    MusicPiece music[AUDIO_MAX_MUSIC];
    BattleMusic battle;
} AudioDefinitions;

/* Returns the Lua name of an entity sound, such as "fire". */
const char* audioEntitySoundName(EntitySound sound);

/* Returns the Lua name of a game sound, such as "buildingReady". */
const char* audioGameSoundName(GameSound sound);

/*
 * Reads the game's audio.lua, or the one of the last mod that brings one. A game without the file
 * has no sounds, which is no error. It returns false and writes the reason when the file is
 * malformed, names an entity type that the definitions lack or a path that leaves the game folder,
 * or when its battle music names a piece that the music lacks or levels out of order.
 */
bool audioDefinitionsLoad(const ContentFolders* content, const GameDefinitions* definitions,
                          AudioDefinitions* audio, char* error, size_t errorCapacity);
