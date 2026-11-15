#pragma once

#include "engine/data/content.h"

/*
 * The content folders of a single game folder, as the loaders of assets
 * take them. Each call fills a list of its own from a small ring, so a
 * test may hold a few at once.
 */
static inline const ContentFolders* testContent(const char* gameFolder) {
    static ContentFolders lists[4];
    static unsigned next = 0;
    ContentFolders* list = &lists[next++ % 4];
    *list = contentOfGame(gameFolder);
    return list;
}
