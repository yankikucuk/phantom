#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The player's own settings, kept in settings.lua in the player's folder
 * for the game, beside the saved games. The file is Lua like every other
 * data file of the engine and is read in the same sandbox. It holds the
 * volumes, each a whole percent from 0 to 100, and the language of the
 * subtitles, as a short code such as "en" or "tr", and the keys that the
 * player bound to the game's actions, by the actions' and the keys' names:
 *
 *   settings = {
 *       language = "en",
 *       volume = { master = 80, music = 60, effects = 100, voice = 100, interface = 100,
 *                  video = 100 },
 *       keys = {
 *           { action = "attackMove", key = "A" },
 *           { action = "gameMenu", key = "F10" },
 *       },
 *   }
 *
 * The first start writes the file with these defaults, so a player finds
 * it and can change it; a missing value keeps its default. The settings
 * know no actions: a binding names whatever action the game has, and an
 * action without one keeps the game's default key (engine/ui/keyBindings.h).
 */

/* The volumes in their order in the file. */
typedef enum SettingsVolume {
    SETTINGS_VOLUME_MASTER,
    SETTINGS_VOLUME_MUSIC,
    SETTINGS_VOLUME_EFFECTS,
    SETTINGS_VOLUME_VOICE,
    SETTINGS_VOLUME_INTERFACE,
    /* The sound of videos, which came in the tenth milestone; older files keep its default. */
    SETTINGS_VOLUME_VIDEO,
    SETTINGS_VOLUME_COUNT,
} SettingsVolume;

enum {
    SETTINGS_LANGUAGE_CAPACITY = 8,
    /* The settings bind at most this many actions, each by names of at most these bytes. */
    SETTINGS_MAX_BINDINGS = 32,
    SETTINGS_ACTION_CAPACITY = 32,
    SETTINGS_KEY_CAPACITY = 16,
};

/* A key bound to an action, both by name. */
typedef struct SettingsBinding {
    char action[SETTINGS_ACTION_CAPACITY];
    char key[SETTINGS_KEY_CAPACITY];
} SettingsBinding;

typedef struct GameSettings {
    uint32_t volumes[SETTINGS_VOLUME_COUNT];
    char language[SETTINGS_LANGUAGE_CAPACITY];
    uint32_t bindingCount;
    SettingsBinding bindings[SETTINGS_MAX_BINDINGS];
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

/* Returns the name of the key bound to the action, or NULL when the settings bind none. */
const char* settingsBinding(const GameSettings* settings, const char* action);

/*
 * Binds the key of the name to the action, replacing an earlier binding.
 * It returns false when the settings already bind as many actions as they
 * can hold, or a name is too long.
 */
bool settingsBind(GameSettings* settings, const char* action, const char* key);
