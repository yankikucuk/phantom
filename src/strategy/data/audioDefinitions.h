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

typedef struct AudioDefinitions {
    SoundChoice entities[DEFINITIONS_MAX_ENTITY_TYPES][ENTITY_SOUND_COUNT];
    SoundChoice game[GAME_SOUND_COUNT];
    uint32_t musicCount;
    MusicPiece music[AUDIO_MAX_MUSIC];
} AudioDefinitions;

/* Returns the Lua name of an entity sound, such as "fire". */
const char* audioEntitySoundName(EntitySound sound);

/* Returns the Lua name of a game sound, such as "buildingReady". */
const char* audioGameSoundName(GameSound sound);

/*
 * Reads the game's audio.lua, or the one of the last mod that brings one. A game without the file
 * has no sounds, which is no error. It returns false and writes the reason when the file is
 * malformed, names an entity type that the definitions lack or a path that leaves the game folder.
 */
bool audioDefinitionsLoad(const ContentFolders* content, const GameDefinitions* definitions,
                          AudioDefinitions* audio, char* error, size_t errorCapacity);
