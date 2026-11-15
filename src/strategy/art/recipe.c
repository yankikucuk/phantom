#include "strategy/art/recipe.h"

#include "engine/data/loader.h"
#include "engine/script/script.h"
#include "strategy/data/definitionsLoader.h"

#include <stdio.h>
#include <string.h>

enum {
    PLACE_CAPACITY = 160,
    FILE_NAME_CAPACITY = 96,
    LARGEST_SCALE = 8,
};

/* Reads a name that must be plain, because it becomes part of file and folder names. */
static bool readPlainName(Loader* loader, const char* place, char* name, size_t capacity) {
    if (!loaderText(loader, place, "name", name, capacity)) {
        return false;
    }
    if (!definitionsIsPlainName(name)) {
        return loaderFail(loader,
                          "%s: name must start with a small letter and hold only letters "
                          "and digits",
                          place);
    }
    return true;
}

/* A single frame needs no speed, while an animation of several frames must have one. */
static bool readAnimation(Loader* loader, const char* partPlace, uint32_t position,
                          RecipeAnimation* animation) {
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "%s animation %u", partPlace, position);
    int64_t frames = 0;
    int64_t speed = 0;
    bool valid = readPlainName(loader, place, animation->name, sizeof animation->name) &&
                 loaderInteger(loader, place, "frames", 1, RECIPE_MAX_FRAMES, &frames);
    if (valid && (frames > 1 || scriptHasField(loader->script, "framesPerSecond"))) {
        valid = loaderInteger(loader, place, "framesPerSecond", 1, 120, &speed);
    }
    animation->frameCount = (uint32_t)frames;
    animation->framesPerSecond = (uint32_t)speed;
    return valid;
}

static bool readAnimations(Loader* loader, const char* place, RecipePart* part) {
    if (!loaderOpenTable(loader, place, "animations")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count >= 1 && count <= RECIPE_MAX_ANIMATIONS;
    if (!valid) {
        loaderFail(loader, "%s: animations must list from 1 to %d animations", place,
                   RECIPE_MAX_ANIMATIONS);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "%s: animation %u must be a table", place, position);
            break;
        }
        valid = readAnimation(loader, place, position, &part->animations[position - 1]);
        scriptClose(loader->script);
    }
    scriptClose(loader->script);
    part->animationCount = count;
    return valid;
}

static bool readPart(Loader* loader, const char* recipeName, uint32_t position, RecipePart* part) {
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "recipe %s part %u", recipeName, position);
    if (!readPlainName(loader, place, part->name, sizeof part->name)) {
        return false;
    }
    if (!loaderOptionalBoolean(loader, place, "turns", false, &part->turns)) {
        return false;
    }
    return readAnimations(loader, place, part);
}

static bool readParts(Loader* loader, Recipe* recipe) {
    if (!loaderOpenTable(loader, "recipe", "parts")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count >= 1 && count <= RECIPE_MAX_PARTS;
    if (!valid) {
        loaderFail(loader, "recipe %s: parts must list from 1 to %d parts", recipe->name,
                   RECIPE_MAX_PARTS);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "recipe %s: part %u must be a table", recipe->name, position);
            break;
        }
        valid = readPart(loader, recipe->name, position, &recipe->parts[position - 1]);
        scriptClose(loader->script);
    }
    scriptClose(loader->script);
    recipe->partCount = count;
    return valid;
}

bool recipeLoad(const char* gameFolder, const char* name, Recipe* recipe, char* error,
                size_t errorCapacity) {
    *recipe = (Recipe){0};
    Loader loader;
    if (!loaderBegin(&loader, error, errorCapacity)) {
        return false;
    }
    char file[FILE_NAME_CAPACITY];
    snprintf(file, sizeof file, "models/%s.lua", name);
    snprintf(recipe->name, sizeof recipe->name, "%s", name);
    int64_t facings = 0;
    bool valid = definitionsIsPlainName(name);
    if (!valid) {
        loaderFail(&loader, "the sprite name %s is not a plain name", name);
    }
    valid = valid && loaderRun(&loader, gameFolder, file) && loaderOpenGlobal(&loader, "recipe");
    if (valid) {
        valid = loaderText(&loader, "recipe", "model", recipe->model, sizeof recipe->model) &&
                loaderInteger(&loader, "recipe", "facings", 1, RECIPE_MAX_FACINGS, &facings) &&
                readParts(&loader, recipe);
        scriptClose(loader.script);
    }
    /* The model script must lie beside the recipe, so a recipe cannot name other files. */
    if (valid && (strchr(recipe->model, '/') != NULL || strchr(recipe->model, '\\') != NULL)) {
        valid = loaderFail(&loader, "recipe %s: the model must lie in the models folder", name);
    }
    recipe->facingCount = (uint32_t)facings;
    loaderEnd(&loader);
    return valid;
}

/* Tells whether the value is a power of two. */
static bool isPowerOfTwo(int64_t value) {
    return value > 0 && (value & (value - 1)) == 0;
}

bool spriteSettingsLoad(const char* gameFolder, SpriteSettings* settings, char* error,
                        size_t errorCapacity) {
    *settings = (SpriteSettings){0};
    Loader loader;
    if (!loaderBegin(&loader, error, errorCapacity)) {
        return false;
    }
    int64_t scale = 0;
    int64_t levels = 0;
    bool valid = loaderRun(&loader, gameFolder, "game.lua") && loaderOpenGlobal(&loader, "game") &&
                 loaderOpenTable(&loader, "game", "sprites");
    if (valid) {
        valid = loaderInteger(&loader, "game sprites", "scale", 1, LARGEST_SCALE, &scale) &&
                loaderInteger(&loader, "game sprites", "levels", 1, 4, &levels);
        scriptClose(loader.script);
        scriptClose(loader.script);
    }
    if (valid && (!isPowerOfTwo(scale) || (scale >> (levels - 1)) == 0)) {
        valid = loaderFail(&loader, "game sprites: the scale must be a power of two that "
                                    "can be halved for every level after the first");
    }
    settings->scale = (uint32_t)scale;
    settings->levelCount = (uint32_t)levels;
    loaderEnd(&loader);
    return valid;
}
