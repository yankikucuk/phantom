#include "engine/data/settings.h"

#include "engine/data/loader.h"

#include <stdio.h>
#include <string.h>

enum {
    PATH_CAPACITY = 1024,
};

static const char* const VOLUME_NAMES[SETTINGS_VOLUME_COUNT] = {
    "master", "music", "effects", "voice", "interface",
};

GameSettings settingsDefaults(void) {
    return (GameSettings){{80, 60, 100, 100, 100}, "en"};
}

bool settingsWrite(const char* folder, const GameSettings* settings) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%ssettings.lua", folder);
    FILE* file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    fprintf(file,
            "-- The player's settings. Volumes are whole percents from 0 to 100, and the\n"
            "-- language chooses the subtitles of videos.\n"
            "settings = {\n    language = \"%s\",\n    volume = {\n",
            settings->language);
    for (uint32_t volume = 0; volume < SETTINGS_VOLUME_COUNT; volume++) {
        fprintf(file, "        %s = %u,\n", VOLUME_NAMES[volume], settings->volumes[volume]);
    }
    fprintf(file, "    },\n}\n");
    return fclose(file) == 0;
}

/* Reads the volumes from the open table settings, keeping the defaults of missing ones. */
static bool readVolumes(Loader* loader, GameSettings* settings) {
    if (!scriptHasField(loader->script, "volume")) {
        return true;
    }
    if (!loaderOpenTable(loader, "settings", "volume")) {
        return false;
    }
    bool valid = true;
    for (uint32_t volume = 0; valid && volume < SETTINGS_VOLUME_COUNT; volume++) {
        if (scriptHasField(loader->script, VOLUME_NAMES[volume])) {
            int64_t percent = 0;
            valid =
                loaderInteger(loader, "settings.volume", VOLUME_NAMES[volume], 0, 100, &percent);
            settings->volumes[volume] = (uint32_t)percent;
        }
    }
    scriptClose(loader->script);
    return valid;
}

/* Reads the language, a short code of letters, keeping the default when it is missing. */
static bool readLanguage(Loader* loader, GameSettings* settings) {
    if (!scriptHasField(loader->script, "language")) {
        return true;
    }
    char language[SETTINGS_LANGUAGE_CAPACITY];
    if (!loaderText(loader, "settings", "language", language, sizeof language)) {
        return false;
    }
    for (const char* letter = language; *letter != '\0'; letter++) {
        if (*letter < 'a' || *letter > 'z') {
            return loaderFail(loader, "settings: language must be a short code of small letters");
        }
    }
    if (language[0] == '\0') {
        return loaderFail(loader, "settings: language must not be empty");
    }
    snprintf(settings->language, sizeof settings->language, "%s", language);
    return true;
}

bool settingsLoad(const char* folder, GameSettings* settings, char* error, size_t errorCapacity) {
    *settings = settingsDefaults();
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%ssettings.lua", folder);
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        if (!settingsWrite(folder, settings)) {
            snprintf(error, errorCapacity, "%s cannot be written", path);
            return false;
        }
        return true;
    }
    fclose(file);
    Loader loader;
    if (!loaderBegin(&loader, error, errorCapacity)) {
        return false;
    }
    /* The loader adds its own separator, so the folder's is taken off. */
    char trimmed[PATH_CAPACITY];
    snprintf(trimmed, sizeof trimmed, "%s", folder);
    size_t length = strlen(trimmed);
    if (length > 1 && (trimmed[length - 1] == '/' || trimmed[length - 1] == '\\')) {
        trimmed[length - 1] = '\0';
    }
    bool valid = loaderRun(&loader, trimmed, "settings.lua") &&
                 loaderOpenGlobal(&loader, "settings") && readLanguage(&loader, settings) &&
                 readVolumes(&loader, settings);
    loaderEnd(&loader);
    if (!valid) {
        *settings = settingsDefaults();
    }
    return valid;
}
