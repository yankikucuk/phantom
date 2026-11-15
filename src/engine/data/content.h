#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The folders that a game's assets are found in: the game's own folder
 * first, then the folders of the mods in their load order. A file is taken
 * from the last folder that holds it, so a mod both adds assets and
 * replaces the game's. Every asset that the engine reads, such as
 * textures, terrain sets, fonts, sprites, sounds and videos, is looked up
 * here by its path relative to a game folder, such as
 * "textures/grass.png".
 */

enum {
    /* The game's folder and the folders of at most sixteen mods. */
    CONTENT_MAX_FOLDERS = 17,
    CONTENT_PATH_CAPACITY = 1024,
};

typedef struct ContentFolders {
    uint32_t count;
    /* The folders, which must outlive the list; the first is the game's. */
    const char* folders[CONTENT_MAX_FOLDERS];
} ContentFolders;

/* Returns the list that holds only the game's folder. */
ContentFolders contentOfGame(const char* gameFolder);

/* Returns the game's own folder, where what no mod may replace is found. */
const char* contentGameFolder(const ContentFolders* content);

/*
 * Returns the folder that holds the relative path: the last folder that
 * has the file, or the game's folder when none has it, so a missing file
 * is reported with the game's path.
 */
const char* contentFolderOf(const ContentFolders* content, const char* relative);

/*
 * Writes the full path of the relative path, from the folder that
 * contentFolderOf chooses. It returns false when the path does not fit.
 */
bool contentPath(const ContentFolders* content, const char* relative, char* path, size_t capacity);
