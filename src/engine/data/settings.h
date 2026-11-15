#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The player's own settings, kept in settings.lua in the player's folder
 * for the game, beside the saved games. The file is Lua like every other
 * data file of the engine and is read in the same sandbox. It holds the
 * volumes, each a whole percent from 0 to 100, and the language of the
 * subtitles, as a short code such as "en" or "tr":
 *
 *   settings = {
 *       language = "en",
 *       volume = { master = 80, music = 60, effects = 100, voice = 100, interface = 100 },
 *   }
 *
 * The first start writes the file with these defaults, so a player finds
 * it and can change it; a missing value keeps its default.
 */

/* The volumes in their order in the file. */
typedef enum SettingsVolume {
    SETTINGS_VOLUME_MASTER,
    SETTINGS_VOLUME_MUSIC,
    SETTINGS_VOLUME_EFFECTS,
    SETTINGS_VOLUME_VOICE,
    SETTINGS_VOLUME_INTERFACE,
    SETTINGS_VOLUME_COUNT,
} SettingsVolume;

enum {
    SETTINGS_LANGUAGE_CAPACITY = 8,
};

typedef struct GameSettings {
    uint32_t volumes[SETTINGS_VOLUME_COUNT];
    char language[SETTINGS_LANGUAGE_CAPACITY];
} GameSettings;

/* Returns the settings that a first start writes. */
GameSettings settingsDefaults(void);

/*
 * Reads settings.lua from the folder, whose path ends in a separator, or
 * writes it with the defaults when it does not exist. It returns false and
 * writes the reason when the file is malformed or cannot be written; the
 * settings then hold the defaults.
 */
bool settingsLoad(const char* folder, GameSettings* settings, char* error, size_t errorCapacity);

/* Writes the settings into settings.lua in the folder. It returns false when that fails. */
bool settingsWrite(const char* folder, const GameSettings* settings);
