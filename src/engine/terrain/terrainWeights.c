#include "engine/terrain/terrainWeights.h"

#include <stdlib.h>
#include <string.h>

enum {
    MATERIALS_PER_LAYER = 4,
    FULL_WEIGHT = 255,
};

/* Returns the coordinate clamped to the range from zero to the limit, which repeats the edge. */
static int32_t clampToEdge(int32_t value, int32_t limit) {
    if (value < 0) {
        return 0;
    }
    return value >= limit ? limit - 1 : value;
}

/*
 * Counts, for every sample, how many samples of the row within the radius
 * show the material. Counting a row first and a column afterwards turns
 * the box into two short sums, which keeps large maps fast.
 */
static void countAlongRows(const TerrainWeights* weights, const uint8_t* cellMaterials,
                           uint32_t mapWidth, uint8_t material, int32_t radius, uint8_t* counts) {
    int32_t width = (int32_t)weights->width;
    uint32_t perCell = weights->weightsPerCell;
    for (uint32_t row = 0; row < weights->height; row++) {
        const uint8_t* cells = cellMaterials + (size_t)(row / perCell) * mapWidth;
        for (int32_t column = 0; column < width; column++) {
            uint8_t count = 0;
            for (int32_t offset = -radius; offset <= radius; offset++) {
                uint32_t sample = (uint32_t)clampToEdge(column + offset, width);
                count += cells[sample / perCell] == material;
            }
            counts[(size_t)row * weights->width + (uint32_t)column] = count;
        }
    }
}

/* Sums the row counts of each column within the radius and stores the share as a weight. */
static void sumAlongColumns(TerrainWeights* weights, const uint8_t* counts, uint8_t material,
                            int32_t radius) {
    int32_t height = (int32_t)weights->height;
    uint32_t window = (uint32_t)(2 * radius + 1);
    uint32_t boxSize = window * window;
    size_t layerSize = (size_t)weights->width * weights->height * MATERIALS_PER_LAYER;
    uint8_t* layer = weights->bytes + (size_t)(material / MATERIALS_PER_LAYER) * layerSize;
    for (int32_t row = 0; row < height; row++) {
        for (uint32_t column = 0; column < weights->width; column++) {
            uint32_t total = 0;
            for (int32_t offset = -radius; offset <= radius; offset++) {
                uint32_t sampleRow = (uint32_t)clampToEdge(row + offset, height);
                total += counts[(size_t)sampleRow * weights->width + column];
            }
            size_t sample = (size_t)row * weights->width + column;
            layer[sample * MATERIALS_PER_LAYER + material % MATERIALS_PER_LAYER] =
                (uint8_t)((total * FULL_WEIGHT + boxSize / 2) / boxSize);
        }
    }
}

bool terrainWeightsOfCells(const TerrainCells* cells, const TerrainSet* set,
                           TerrainWeights* weights) {
    uint32_t layerCount = (set->materialCount + MATERIALS_PER_LAYER - 1) / MATERIALS_PER_LAYER;
    if (cells->paintedWeights == NULL || cells->paintedLayers != layerCount) {
        return terrainWeightsGenerate(cells, set, weights);
    }
    uint32_t perCell = cells->weightsPerCell;
    *weights = (TerrainWeights){
        .weightsPerCell = perCell,
        .width = cells->width * perCell,
        .height = cells->height * perCell,
        .layerCount = layerCount,
    };
    size_t size = (size_t)weights->width * weights->height * MATERIALS_PER_LAYER * layerCount;
    weights->bytes = malloc(size);
    if (weights->bytes == NULL) {
        return false;
    }
    memcpy(weights->bytes, cells->paintedWeights, size);
    return true;
}

bool terrainWeightsGenerate(const TerrainCells* cells, const TerrainSet* set,
                            TerrainWeights* weights) {
    uint32_t perCell = cells->weightsPerCell;
    *weights = (TerrainWeights){
        .weightsPerCell = perCell,
        .width = cells->width * perCell,
        .height = cells->height * perCell,
        .layerCount = (set->materialCount + MATERIALS_PER_LAYER - 1) / MATERIALS_PER_LAYER,
    };
    size_t sampleCount = (size_t)weights->width * weights->height;
    size_t cellCount = (size_t)cells->width * cells->height;
    weights->bytes = calloc(sampleCount * MATERIALS_PER_LAYER * weights->layerCount, 1);
    uint8_t* counts = malloc(sampleCount);
    uint8_t* cellMaterials = malloc(cellCount);
    bool generated = weights->bytes != NULL && counts != NULL && cellMaterials != NULL;
    for (size_t cell = 0; generated && cell < cellCount; cell++) {
        cellMaterials[cell] = (uint8_t)terrainSetMaterialOf(set, cells->classes[cell]);
    }
    /* The box reaches half a cell to each side, so a border is softened over one cell. */
    int32_t radius = (int32_t)perCell / 2;
    for (uint32_t material = 0; generated && material < set->materialCount; material++) {
        countAlongRows(weights, cellMaterials, cells->width, (uint8_t)material, radius, counts);
        sumAlongColumns(weights, counts, (uint8_t)material, radius);
    }
    free(counts);
    free(cellMaterials);
    if (!generated) {
        terrainWeightsRelease(weights);
    }
    return generated;
}

void terrainWeightsRelease(TerrainWeights* weights) {
    free(weights->bytes);
    weights->bytes = NULL;
}
