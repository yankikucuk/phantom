#include "engine/video/subtitles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    LINE_CAPACITY = 512,
};

static const uint64_t NANOSECONDS_PER_MILLISECOND = 1000000;

/* Removes the line break at the end of a line, of Windows or of Unix. */
static void trimLine(char* line) {
    size_t length = strlen(line);
    while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) {
        line[--length] = '\0';
    }
}

/* Reads a whole number of one to the given count of digits and moves the text past it. */
static bool readDigits(const char** text, uint32_t mostDigits, uint32_t* value) {
    uint32_t digits = 0;
    *value = 0;
    while (digits < mostDigits && **text >= '0' && **text <= '9') {
        *value = *value * 10 + (uint32_t)(**text - '0');
        (*text)++;
        digits++;
    }
    return digits > 0;
}

/* Reads a separator character and moves the text past it. */
static bool readSeparator(const char** text, char separator) {
    if (**text != separator) {
        return false;
    }
    (*text)++;
    return true;
}

/* Reads a time such as 00:01:02,500 and returns it in nanoseconds. */
static bool readTime(const char* text, uint64_t* time) {
    uint32_t hours = 0;
    uint32_t minutes = 0;
    uint32_t seconds = 0;
    uint32_t milliseconds = 0;
    bool valid = readDigits(&text, 3, &hours) && readSeparator(&text, ':') &&
                 readDigits(&text, 2, &minutes) && readSeparator(&text, ':') &&
                 readDigits(&text, 2, &seconds) && readSeparator(&text, ',') &&
                 readDigits(&text, 3, &milliseconds);
    if (!valid || minutes > 59 || seconds > 59) {
        return false;
    }
    uint64_t total =
        ((uint64_t)hours * 3600 + (uint64_t)minutes * 60 + seconds) * 1000 + milliseconds;
    *time = total * NANOSECONDS_PER_MILLISECOND;
    return true;
}

/* Reads the line of a block's time range. */
static bool readRange(const char* line, Subtitle* subtitle) {
    const char* arrow = strstr(line, "-->");
    return arrow != NULL && readTime(line, &subtitle->start) &&
           readTime(arrow + 3 + strspn(arrow + 3, " "), &subtitle->end) &&
           subtitle->end > subtitle->start;
}

/* Adds a line of text to the subtitle, joined to the previous one with a space. */
static void appendText(Subtitle* subtitle, const char* line) {
    size_t used = strlen(subtitle->text);
    snprintf(subtitle->text + used, sizeof subtitle->text - used, "%s%s", used > 0 ? " " : "",
             line);
}

static bool addEntry(Subtitles* subtitles, uint32_t* capacity, const Subtitle* entry) {
    if (subtitles->count == *capacity) {
        uint32_t grown = *capacity > 0 ? *capacity * 2 : 32;
        Subtitle* entries = realloc(subtitles->entries, sizeof(Subtitle) * grown);
        if (entries == NULL) {
            return false;
        }
        subtitles->entries = entries;
        *capacity = grown;
    }
    subtitles->entries[subtitles->count++] = *entry;
    return true;
}

/* The steps of a block: its number, its time range, then its lines of text until an empty line. */
typedef enum BlockStep {
    STEP_NUMBER,
    STEP_RANGE,
    STEP_TEXT,
} BlockStep;

bool subtitlesLoad(const char* path, Subtitles* subtitles, char* error, size_t errorCapacity) {
    *subtitles = (Subtitles){0};
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        snprintf(error, errorCapacity, "%s cannot be read", path);
        return false;
    }
    char line[LINE_CAPACITY];
    uint32_t lineNumber = 0;
    uint32_t capacity = 0;
    BlockStep step = STEP_NUMBER;
    Subtitle entry = {0};
    bool valid = true;
    while (valid && fgets(line, sizeof line, file) != NULL) {
        lineNumber++;
        trimLine(line);
        /* A byte order mark may open the file. */
        char* text = lineNumber == 1 && strncmp(line, "\xEF\xBB\xBF", 3) == 0 ? line + 3 : line;
        if (step == STEP_NUMBER && text[0] != '\0') {
            step = STEP_RANGE;
        } else if (step == STEP_RANGE) {
            entry = (Subtitle){0};
            valid = readRange(text, &entry);
            step = STEP_TEXT;
        } else if (step == STEP_TEXT && text[0] != '\0') {
            appendText(&entry, text);
        } else if (step == STEP_TEXT) {
            valid = addEntry(subtitles, &capacity, &entry);
            step = STEP_NUMBER;
        }
    }
    if (valid && step == STEP_TEXT) {
        valid = addEntry(subtitles, &capacity, &entry);
    }
    fclose(file);
    if (!valid) {
        snprintf(error, errorCapacity, "%s: line %u holds no valid time range", path, lineNumber);
        subtitlesRelease(subtitles);
    }
    return valid;
}

void subtitlesRelease(Subtitles* subtitles) {
    free(subtitles->entries);
    *subtitles = (Subtitles){0};
}

const char* subtitlesAt(const Subtitles* subtitles, uint64_t time) {
    for (uint32_t number = 0; number < subtitles->count; number++) {
        const Subtitle* subtitle = &subtitles->entries[number];
        if (time >= subtitle->start && time < subtitle->end) {
            return subtitle->text;
        }
    }
    return NULL;
}
