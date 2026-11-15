#pragma once

#include "engine/core/fixedPoint.h"
#include "engine/data/content.h"
#include "engine/data/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The props of a game, as terrain.md describes: decorative objects such
 * as rocks, wrecks and plants that maps place and that have no effect on
 * the game. They are written in Lua in the game's props.lua, which a game
 * without props may leave out. Each prop names the sprite that phantomArt
 * renders for it, and the radius in cells that the editor and the
 * placeholder use. Only the renderer, the editor and phantomArt read them.
 */

enum {
    PROP_SET_MAX_PROPS = 32,
};

typedef struct PropDefinition {
    char name[DEFINITIONS_NAME_CAPACITY];
    char sprite[DEFINITIONS_NAME_CAPACITY];
    Fixed radius;
} PropDefinition;

typedef struct PropSet {
    uint32_t count;
    PropDefinition props[PROP_SET_MAX_PROPS];
} PropSet;

/*
 * Loads the props of the game folder; a game without props.lua has none.
 * It returns false and writes the reason when the file is malformed.
 */
bool propSetLoad(const ContentFolders* content, PropSet* set, char* error, size_t errorCapacity);

/* Returns the prop of the name, or -1 when the set has none of that name. */
int32_t propSetFind(const PropSet* set, const char* name);
