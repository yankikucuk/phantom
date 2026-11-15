/*
 * Tests the render cache of the art tool without Blender. A model whose
 * script, recipe and settings are unchanged is current and would be
 * skipped, while a change to any of them, a missing stamp or a missing
 * file makes it render again, as does another Blender version or view. The
 * test also loads the committed recipes of the test game, with the pivot
 * of the tank's turret, and refuses pivots where they do not belong.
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
    /* The turret turns about a pivot 0.12 cells ahead of the hull's middle; the hull has none. */
    CHECK(tank.parts[1].pivotX == fixedFromRatio(12, 100) && tank.parts[1].pivotY == 0);
    CHECK(recipePartHasPivot(&tank.parts[1]) && !recipePartHasPivot(&tank.parts[0]));
    CHECK(recipePartHasShadows(&tank, 0) && recipePartHasShadows(&tank, 1));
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

/* Only a turning part may have a pivot, and it must lie near the model. */
static void testPivots(void) {
    CHECK(packageMakeFolders(FOLDER "/models"));
    char error[256];
    Recipe recipe;
    writeText(FOLDER "/models/fixed.lua",
              "recipe = { model = \"fixed.py\", facings = 8, parts = {\n"
              "  { name = \"body\", pivot = { x = 0.1, y = 0 },\n"
              "    animations = { { name = \"idle\", frames = 1 } } } } }\n");
    CHECK(!recipeLoad(FOLDER, "fixed", &recipe, error, sizeof error));
    CHECK(strstr(error, "only a part that turns may have a pivot") != NULL);
    writeText(FOLDER "/models/far.lua",
              "recipe = { model = \"far.py\", facings = 8, parts = {\n"
              "  { name = \"body\", animations = { { name = \"idle\", frames = 1 } } },\n"
              "  { name = \"gun\", turns = true, pivot = { x = 0, y = -9 },\n"
              "    animations = { { name = \"idle\", frames = 1 } } } } }\n");
    CHECK(!recipeLoad(FOLDER, "far", &recipe, error, sizeof error));
    CHECK(strstr(error, "within 8 cells") != NULL);
    writeText(FOLDER "/models/near.lua",
              "recipe = { model = \"near.py\", facings = 8, parts = {\n"
              "  { name = \"body\", animations = { { name = \"idle\", frames = 1 } } },\n"
              "  { name = \"gun\", turns = true, pivot = { x = -0.25, y = 0.5 },\n"
              "    animations = { { name = \"idle\", frames = 1 } } } } }\n");
    CHECK(recipeLoad(FOLDER, "near", &recipe, error, sizeof error));
    CHECK(recipe.parts[1].pivotX == -FIXED_ONE / 4 && recipe.parts[1].pivotY == FIXED_ONE / 2);
}

/* The Blender version and the view name each change the key, and texts in a row stay apart. */
static void testTextsInTheKey(void) {
    StateHash first = renderKeyBegin();
    renderKeyAddText(&first, "Blender 5.3.0");
    renderKeyAddText(&first, "front");
    StateHash second = renderKeyBegin();
    renderKeyAddText(&second, "Blender 5.3.1");
    renderKeyAddText(&second, "front");
    StateHash third = renderKeyBegin();
    renderKeyAddText(&third, "Blender 5.3.0");
    renderKeyAddText(&third, "isometric");
    StateHash moved = renderKeyBegin();
    renderKeyAddText(&moved, "Blender 5.3.0f");
    renderKeyAddText(&moved, "ront");
    CHECK(first.value != second.value && first.value != third.value);
    CHECK(first.value != moved.value);
}

/* The art tool works on the game's own view unless both are asked for. */
static void testViews(void) {
    CHECK(packageIncludesView(PACKAGE_BOTH_VIEWS, VIEW_FRONT));
    CHECK(packageIncludesView(PACKAGE_BOTH_VIEWS, VIEW_ISOMETRIC));
    CHECK(packageIncludesView(PACKAGE_FRONT_VIEW, VIEW_FRONT));
    CHECK(!packageIncludesView(PACKAGE_FRONT_VIEW, VIEW_ISOMETRIC));
    CHECK(packageIncludesView(PACKAGE_ISOMETRIC_VIEW, VIEW_ISOMETRIC));
    CHECK(!packageIncludesView(PACKAGE_ISOMETRIC_VIEW, VIEW_FRONT));
}

int main(void) {
    testUnchangedModelIsSkipped();
    testRecipesOfTheTestGame();
    testPivots();
    testTextsInTheKey();
    testViews();
    return EXIT_SUCCESS;
}
