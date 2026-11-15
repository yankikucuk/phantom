#pragma once

#include "engine/core/stateHash.h"
#include "engine/data/content.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The mods of a run, as docs/decisions/engineSdk.md and decision 58 of the
 * project describe. A mod is a folder whose mod.lua names it and lists
 * everything it brings:
 *
 *   mod = {
 *       name = "heavyTanks",                -- letters and digits
 *       version = "1.0.0",
 *       interface = 1,                      -- the Lua interfaces it needs (luaInterface.h)
 *       requires = { "otherMod" },          -- mods that must load before it
 *       definitions = { "tanks.lua" },      -- run after the game's, in the same state
 *       maps = { "dunes" },                 -- maps/<name>/ or maps/<name>.phx
 *       opponents = { "rusher" },           -- opponents/<name>.lua
 *       behaviours = { "regeneration.lua" }, -- behaviours/<file>
 *       assets = { "textures", "terrain/desert.lua", "sprites" }
 *   }
 *
 * Assets are files or whole folders of the mod, such as textures, terrain
 * sets, sounds, music, fonts, videos and the sprites that phantomArt packs
 * for the mod. The engine finds every asset through the content folders,
 * the game's and the mods' (content.h), so a mod adds assets and replaces
 * the game's of the same path. They only change how the game looks and
 * sounds, so they stay out of the mod's hash.
 *
 * A .phm file is such a folder packed as a zip; it is unpacked into a
 * folder of its own before use. The mods load in the order they are
 * given. A mod may only use the parts that the game opens to mods, and a
 * map that holds a mission.lua uses the part of missions as well.
 */

enum {
    MODS_MAX = 16,
    MOD_NAME_CAPACITY = 32,
    MOD_VERSION_CAPACITY = 32,
    MOD_PATH_CAPACITY = 512,
    MOD_FILE_CAPACITY = 64,
    /* A mod lists at most this many entries of each kind. */
    MOD_MAX_ENTRIES = 16,
};

typedef char ModEntry[MOD_FILE_CAPACITY];

typedef struct Mod {
    char name[MOD_NAME_CAPACITY];
    char version[MOD_VERSION_CAPACITY];
    /* The folder of the mod, unpacked when it came as a .phm file. */
    char folder[MOD_PATH_CAPACITY];
    /* The parts of the game that the mod changes, as the PhantomModdingPart values. */
    uint32_t parts;
    uint32_t definitionCount;
    ModEntry definitions[MOD_MAX_ENTRIES];
    uint32_t mapCount;
    ModEntry maps[MOD_MAX_ENTRIES];
    uint32_t opponentCount;
    ModEntry opponents[MOD_MAX_ENTRIES];
    uint32_t behaviourCount;
    ModEntry behaviours[MOD_MAX_ENTRIES];
    uint32_t assetCount;
    ModEntry assets[MOD_MAX_ENTRIES];
    /* The hash of the manifest and every file that the mod brings. */
    uint64_t hash;
} Mod;

typedef struct ModSet {
    uint32_t count;
    Mod mods[MODS_MAX];
} ModSet;

/*
 * Loads the mods of the paths in their order: folders, or .phm files,
 * which are unpacked into the unpack folder. It checks every manifest, the
 * order of the requirements and the parts against the ones allowed, and
 * returns false with the reason otherwise.
 */
bool modsLoad(ModSet* mods, const char* const* paths, uint32_t count, const char* unpackFolder,
              uint32_t allowedParts, char* error, size_t errorCapacity);

/*
 * Returns the folder that holds the map of the name in maps/: the last mod
 * that brings it, or else the game folder. The mods may be NULL.
 */
const char* modsMapSource(const ModSet* mods, const char* gameFolder, const char* mapName);

/*
 * Writes the path of the Lua opponent of the name: the last mod that
 * brings it, or else the game folder's opponents/<name>.lua.
 */
void modsOpponentPath(const ModSet* mods, const char* gameFolder, const char* name, char* path,
                      size_t capacity);

/*
 * Returns the content folders of the game and the mods, in their order,
 * where assets are found (content.h). The mods may be NULL; the folders'
 * names must outlive the list.
 */
ContentFolders modsContent(const ModSet* mods, const char* gameFolder);

/* Adds the mods to a hash: their number and every mod's name, version and hash. */
void modsHash(StateHash* hash, const ModSet* mods);

/*
 * Packs the mod in the folder into a .phm file, after checking its
 * manifest like modsLoad. It returns false with the reason when that fails.
 */
bool modsPack(const char* folder, const char* path, char* error, size_t errorCapacity);
