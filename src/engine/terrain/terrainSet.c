#include "engine/terrain/terrainSet.h"

#include "engine/data/loader.h"

#include <stdio.h>
#include <string.h>

enum {
    PLACE_CAPACITY = 96,
    FILE_NAME_CAPACITY = 96,
};

/*
 * A texture must lie inside the game folder, so a terrain set cannot name
 * an arbitrary file on the player's machine.
 */
static bool staysInsideFolder(const char* path) {
    return path[0] != '/' && path[0] != '\\' && strstr(path, "..") == NULL &&
           strchr(path, ':') == NULL;
}

/* Returns the number of the class of the name, or -1 when the names lack it. */
static int32_t findClass(const TerrainClassNames* classes, const char* name) {
    for (uint32_t index = 0; index < classes->count; index++) {
        if (strcmp(classes->names[index], name) == 0) {
            return (int32_t)index;
        }
    }
    return -1;
}

static bool readMaterial(Loader* loader, const TerrainClassNames* classes, uint32_t position,
                         TerrainMaterial* material) {
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "material %u", position);
    char className[DEFINITIONS_NAME_CAPACITY];
    bool valid =
        loaderText(loader, place, "name", material->name, sizeof material->name) &&
        loaderText(loader, place, "texture", material->texture, sizeof material->texture) &&
        loaderText(loader, place, "class", className, sizeof className) &&
        loaderPositive(loader, place, "scale", &material->scale) &&
        loaderOptionalText(loader, place, "normalMap", material->normalMap,
                           sizeof material->normalMap);
    if (!valid) {
        return false;
    }
    if (!staysInsideFolder(material->texture) || !staysInsideFolder(material->normalMap)) {
        return loaderFail(loader, "%s: the texture must lie inside the game folder", place);
    }
    int32_t terrainClass = findClass(classes, className);
    if (terrainClass < 0) {
        return loaderFail(loader, "%s: the terrain class %s does not exist", place, className);
    }
    material->terrainClass = (uint8_t)terrainClass;
    return true;
}

static bool readMaterials(Loader* loader, const TerrainClassNames* classes, TerrainSet* set) {
    if (!loaderOpenTable(loader, "terrain set", "materials")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count >= 1 && count <= TERRAIN_SET_MAX_MATERIALS;
    if (!valid) {
        loaderFail(loader, "terrain set: materials must list from 1 to %d materials",
                   TERRAIN_SET_MAX_MATERIALS);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "terrain set: material %u must be a table", position);
            break;
        }
        valid = readMaterial(loader, classes, position, &set->materials[position - 1]);
        scriptClose(loader->script);
    }
    set->materialCount = count;
    scriptClose(loader->script);
    return valid;
}

static bool readDecal(Loader* loader, uint32_t position, TerrainDecal* decal) {
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "decal %u", position);
    bool valid = loaderText(loader, place, "name", decal->name, sizeof decal->name) &&
                 loaderText(loader, place, "texture", decal->texture, sizeof decal->texture) &&
                 loaderPositive(loader, place, "width", &decal->width) &&
                 loaderPositive(loader, place, "length", &decal->length);
    if (valid && !staysInsideFolder(decal->texture)) {
        return loaderFail(loader, "%s: the texture must lie inside the game folder", place);
    }
    return valid;
}

/* Reads the optional list of decals, whose names must differ. */
static bool readDecals(Loader* loader, TerrainSet* set) {
    if (!scriptHasField(loader->script, "decals")) {
        return true;
    }
    if (!loaderOpenTable(loader, "terrain set", "decals")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count <= TERRAIN_SET_MAX_DECALS;
    if (!valid) {
        loaderFail(loader, "terrain set: decals must list at most %d decals",
                   TERRAIN_SET_MAX_DECALS);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "terrain set: decal %u must be a table", position);
            break;
        }
        valid = readDecal(loader, position, &set->decals[position - 1]);
        scriptClose(loader->script);
        set->decalCount = position;
        if (valid &&
            terrainSetFindDecal(set, set->decals[position - 1].name) != (int32_t)position - 1) {
            valid = loaderFail(loader, "terrain set: the decal %s is listed twice",
                               set->decals[position - 1].name);
        }
    }
    scriptClose(loader->script);
    return valid;
}

int32_t terrainSetFindDecal(const TerrainSet* set, const char* name) {
    for (uint32_t index = 0; index < set->decalCount; index++) {
        if (strcmp(set->decals[index].name, name) == 0) {
            return (int32_t)index;
        }
    }
    return -1;
}

/* Every terrain class needs a material, or some cells would have no appearance. */
static bool coversEveryClass(Loader* loader, const TerrainClassNames* classes,
                             const TerrainSet* set) {
    for (uint32_t terrainClass = 0; terrainClass < classes->count; terrainClass++) {
        bool covered = false;
        for (uint32_t material = 0; material < set->materialCount; material++) {
            covered |= set->materials[material].terrainClass == terrainClass;
        }
        if (!covered) {
            return loaderFail(loader, "terrain set: no material stands for the terrain class %s",
                              classes->names[terrainClass]);
        }
    }
    return true;
}

static bool readTerrainSet(Loader* loader, const TerrainClassNames* classes, TerrainSet* set) {
    if (!loaderOpenGlobal(loader, "terrainSet")) {
        return false;
    }
    bool valid = loaderPositive(loader, "terrain set", "borderNoise", &set->borderNoise) &&
                 readMaterials(loader, classes, set) && readDecals(loader, set);
    scriptClose(loader->script);
    if (valid && set->borderNoise > FIXED_ONE) {
        return loaderFail(loader, "terrain set: borderNoise must not be greater than 1");
    }
    return valid && coversEveryClass(loader, classes, set);
}

/* A set's name becomes part of a file name, so it may only hold letters and digits. */
static bool isPlainName(const char* name) {
    size_t length = strlen(name);
    for (size_t index = 0; index < length; index++) {
        char character = name[index];
        bool letter =
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
        if (!letter && !(character >= '0' && character <= '9')) {
            return false;
        }
    }
    return length > 0 && length < DEFINITIONS_NAME_CAPACITY;
}

bool terrainSetLoad(const ContentFolders* content, const char* name,
                    const TerrainClassNames* classes, TerrainSet* set, char* error,
                    size_t errorCapacity) {
    *set = (TerrainSet){0};
    if (!isPlainName(name)) {
        snprintf(error, errorCapacity, "the terrain set name %s must be letters and digits", name);
        return false;
    }
    snprintf(set->name, sizeof set->name, "%s", name);
    char file[FILE_NAME_CAPACITY];
    snprintf(file, sizeof file, "terrain/%s.lua", name);
    Loader loader;
    bool loaded = loaderBegin(&loader, error, errorCapacity) &&
                  loaderRun(&loader, contentFolderOf(content, file), file) &&
                  readTerrainSet(&loader, classes, set);
    loaderEnd(&loader);
    return loaded;
}

uint32_t terrainSetMaterialOf(const TerrainSet* set, uint8_t terrainClass) {
    for (uint32_t material = 0; material < set->materialCount; material++) {
        if (set->materials[material].terrainClass == terrainClass) {
            return material;
        }
    }
    return 0;
}
