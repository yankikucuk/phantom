/*
 * Loads the terrain set of the proving ground and generates the material
 * weights of its map. Deep inside an area the weight of its material is
 * full, the weights at every sample add up to one, a border between two
 * materials is softened over about one cell, and a terrain set with a
 * name that could leave the terrain folder is refused.
 */

#include "check.h"
#include "engine/terrain/terrainSet.h"
#include "engine/terrain/terrainWeights.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapLoader.h"
#include "testContent.h"

#include <stdio.h>
#include <string.h>

typedef struct Fixture {
    GameDefinitions definitions;
    GameMap map;
    TerrainSet set;
} Fixture;

static void loadFixture(Fixture* fixture) {
    char error[256];
    CHECK(definitionsLoad(PHANTOM_GAME_FOLDER, &fixture->definitions, error, sizeof error));
    CHECK(mapLoad(PHANTOM_GAME_FOLDER, "crossing", &fixture->definitions, &fixture->map, error,
                  sizeof error));
    bool loaded =
        definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), fixture->map.terrainSet,
                                  &fixture->definitions, &fixture->set, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
}

/* Returns the weight of a material at a sample, from 0 to 255. */
static uint32_t weightAt(const TerrainWeights* weights, uint32_t material, uint32_t x, uint32_t y) {
    size_t layerSize = (size_t)weights->width * weights->height * 4;
    size_t sample = (size_t)y * weights->width + x;
    return weights->bytes[(material / 4) * layerSize + sample * 4 + material % 4];
}

static void testTerrainSet(void) {
    Fixture fixture;
    loadFixture(&fixture);
    const TerrainSet* set = &fixture.set;
    CHECK(strcmp(fixture.map.terrainSet, "highland") == 0 && fixture.map.weightsPerCell == 4);
    CHECK(set->materialCount == 3);
    CHECK(strcmp(set->materials[1].name, "stones") == 0);
    CHECK(strcmp(set->materials[1].texture, "textures/grayStones.png") == 0);
    uint8_t rock = (uint8_t)definitionsFindTerrainClass(&fixture.definitions, "rock");
    CHECK(set->materials[1].terrainClass == rock);
    CHECK(terrainSetMaterialOf(set, rock) == 1);
    CHECK(set->materials[0].scale == 10 * FIXED_ONE);
    CHECK(strcmp(set->materials[1].normalMap, "textures/grayStonesNormal.png") == 0);
    mapRelease(&fixture.map);
}

/* A material may leave out its normal map, but one that names a file outside the folder is refused.
 */
static void testNormalMaps(void) {
    TerrainClassNames classes = {1, {"ground"}};
    const ContentFolders* content = testContent(PHANTOM_FIXTURE_FOLDER "/terrainLook");
    TerrainSet set;
    char error[256];
    bool loaded = terrainSetLoad(content, "plain", &classes, &set, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    CHECK(set.materials[0].normalMap[0] == '\0');
    CHECK(!terrainSetLoad(content, "escaping", &classes, &set, error, sizeof error));
    CHECK(strstr(error, "inside the game folder") != NULL);
}

static void testUnsafeName(void) {
    Fixture fixture;
    loadFixture(&fixture);
    char error[256];
    TerrainSet set;
    CHECK(!definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), "../highland",
                                     &fixture.definitions, &set, error, sizeof error));
    CHECK(strstr(error, "letters and digits") != NULL);
    mapRelease(&fixture.map);
}

static void testGeneratedWeights(void) {
    Fixture fixture;
    loadFixture(&fixture);
    TerrainWeights weights;
    TerrainCells cells = mapTerrainCells(&fixture.map);
    CHECK(terrainWeightsGenerate(&cells, &fixture.set, &weights));
    CHECK(weights.width == 48 * 4 && weights.height == 32 * 4 && weights.layerCount == 1);

    /* The cell (2, 2) lies in open ground, and (23, 26) in the middle of a cliff. */
    CHECK(weightAt(&weights, 0, 2 * 4 + 1, 2 * 4 + 1) == 255);
    CHECK(weightAt(&weights, 2, 23 * 4 + 1, 26 * 4 + 1) == 255);

    for (uint32_t y = 0; y < weights.height; y++) {
        for (uint32_t x = 0; x < weights.width; x++) {
            uint32_t total = 0;
            for (uint32_t material = 0; material < fixture.set.materialCount; material++) {
                total += weightAt(&weights, material, x, y);
            }
            CHECK(total >= 253 && total <= 257);
        }
    }

    /*
     * Rock starts at the column x = 21 of the southern row. The samples on
     * either side of that border share the two materials, and those half a
     * cell away belong to one material alone.
     */
    uint32_t border = 21 * 4;
    CHECK(weightAt(&weights, 1, border, 0) > 0 && weightAt(&weights, 0, border, 0) > 0);
    CHECK(weightAt(&weights, 1, border - 1, 0) > 0 && weightAt(&weights, 0, border - 1, 0) > 0);
    CHECK(weightAt(&weights, 0, border - 3, 0) == 255);
    CHECK(weightAt(&weights, 1, border + 2, 0) == 255);
    terrainWeightsRelease(&weights);

    /* With two weights per cell, the pictures are half as large. */
    fixture.map.weightsPerCell = 2;
    cells = mapTerrainCells(&fixture.map);
    CHECK(terrainWeightsGenerate(&cells, &fixture.set, &weights));
    CHECK(weights.width == 96 && weights.height == 64);
    CHECK(weightAt(&weights, 2, 23 * 2, 26 * 2) == 255);
    terrainWeightsRelease(&weights);
    mapRelease(&fixture.map);
}

int main(void) {
    testTerrainSet();
    testNormalMaps();
    testUnsafeName();
    testGeneratedWeights();
    return EXIT_SUCCESS;
}
