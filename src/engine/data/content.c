#include "engine/data/content.h"

#include <stdio.h>

ContentFolders contentOfGame(const char* gameFolder) {
    return (ContentFolders){.count = 1, .folders = {gameFolder}};
}

const char* contentGameFolder(const ContentFolders* content) {
    return content->folders[0];
}

/* Tells whether a file can be opened for reading. */
static bool fileExists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

const char* contentFolderOf(const ContentFolders* content, const char* relative) {
    char path[CONTENT_PATH_CAPACITY];
    for (uint32_t number = content->count; number > 1; number--) {
        const char* folder = content->folders[number - 1];
        int written = snprintf(path, sizeof path, "%s/%s", folder, relative);
        if (written > 0 && (size_t)written < sizeof path && fileExists(path)) {
            return folder;
        }
    }
    return content->folders[0];
}

bool contentPath(const ContentFolders* content, const char* relative, char* path, size_t capacity) {
    int written = snprintf(path, capacity, "%s/%s", contentFolderOf(content, relative), relative);
    return written > 0 && (size_t)written < capacity;
}
