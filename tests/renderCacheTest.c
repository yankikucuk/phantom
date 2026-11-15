/*
 * Tests the render cache of the art tool without Blender. A model whose
 * script, recipe and settings are unchanged is current and would be
 * skipped, while a change to any of them, a missing stamp or a missing
 * file makes it render again. The key also covers the committed recipes
 * of the test game, which must load.
 */

#include "engine/art/renderCache.h"
#include "check.h"
#include "strategy/art/recipe.h"
#include "strategy/art/spritePackage.h"

#include <stdio.h>
#include <string.h>

#define FOLDER PHANTOM_TEST_OUTPUT "/renderCache"

static void writeText(const char* path, const char* text) {
    FILE* file = fopen(path, "w");
    CHECK(file != NULL);
    fputs(text, file);
    fclose(file);
}

/* Builds the key over the model script and the recipe, with one view setting. */
static uint64_t keyOf(uint32_t pitch) {
    StateHash key = renderKeyBegin();
    CHECK(renderKeyAddFile(&key, FOLDER "/model.py"));
    CHECK(renderKeyAddFile(&key, FOLDER "/model.lua"));
    renderKeyAddNumber(&key, pitch);
    return key.value;
}

static void testUnchangedModelIsSkipped(void) {
    CHECK(packageMakeFolders(FOLDER));
    const char* stamp = FOLDER "/stamp.txt";
    remove(stamp);
    writeText(FOLDER "/model.py", "def buildModel():\n    pass\n");
    writeText(FOLDER "/model.lua", "recipe = { facings = 8 }\n");
    uint64_t key = keyOf(45);
    CHECK(!renderCacheIsCurrent(stamp, key));
    CHECK(renderCacheStore(stamp, key));
    CHECK(renderCacheIsCurrent(stamp, keyOf(45)));

    /* Another view setting, a changed recipe or a changed model each need a new render. */
    CHECK(!renderCacheIsCurrent(stamp, keyOf(30)));
    writeText(FOLDER "/model.lua", "recipe = { facings = 16 }\n");
    CHECK(!renderCacheIsCurrent(stamp, keyOf(45)));
    writeText(FOLDER "/model.lua", "recipe = { facings = 8 }\n");
    CHECK(renderCacheIsCurrent(stamp, keyOf(45)));
    writeText(FOLDER "/model.py", "def buildModel():\n    return\n");
    CHECK(!renderCacheIsCurrent(stamp, keyOf(45)));

    /* Bytes moved from the end of one file to the start of the next change the key too. */
    writeText(FOLDER "/model.py", "ab");
    writeText(FOLDER "/model.lua", "c");
    uint64_t before = keyOf(45);
    writeText(FOLDER "/model.py", "a");
    writeText(FOLDER "/model.lua", "bc");
    CHECK(keyOf(45) != before);

    StateHash missing = renderKeyBegin();
    CHECK(!renderKeyAddFile(&missing, FOLDER "/absent.py"));
    remove(stamp);
    CHECK(!renderCacheIsCurrent(stamp, key));
}

static void testRecipesOfTheTestGame(void) {
    char error[256];
    Recipe tank;
    CHECK(recipeLoad(PHANTOM_GAME_FOLDER, "tank", &tank, error, sizeof error));
    CHECK(strcmp(tank.model, "tank.py") == 0 && tank.facingCount == 32 && tank.partCount == 2);
    CHECK(!tank.parts[0].turns && tank.parts[1].turns);
    Recipe rifleman;
    CHECK(recipeLoad(PHANTOM_GAME_FOLDER, "rifleman", &rifleman, error, sizeof error));
    CHECK(rifleman.facingCount == 16 && rifleman.parts[0].animationCount == 2);
    CHECK(rifleman.parts[0].animations[1].frameCount == 8);
    SpriteSettings settings;
    CHECK(spriteSettingsLoad(PHANTOM_GAME_FOLDER, &settings, error, sizeof error));
    CHECK(settings.scale == 4 && settings.levelCount == 3);
    /* A name that could leave the models folder is refused before any file is read. */
    CHECK(!recipeLoad(PHANTOM_GAME_FOLDER, "../game", &tank, error, sizeof error));
    CHECK(strstr(error, "not a plain name") != NULL);
}

int main(void) {
    testUnchangedModelIsSkipped();
    testRecipesOfTheTestGame();
    return EXIT_SUCCESS;
}
