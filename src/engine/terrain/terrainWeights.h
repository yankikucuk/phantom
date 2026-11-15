#pragma once

#include "engine/terrain/terrainSet.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The material weights of a map, laid out as the material section of
 * terrain.bin will hold them. The map chooses how many weight samples a
 * cell has along each edge, two or four. The weights of four materials
 * share one layer, so every sample of a layer has four bytes, one per
 * material, and the layers follow each other. Samples are stored row by
 * row from the southern edge, like the cells.
 *
 * Until the map editor paints weights, they are generated from the cell
 * layer, so every map that has terrain classes also has an appearance.
 */
/*
 * The parts of a map that its weights come from: the size, the terrain
 * class of every cell row by row from the southern edge, the number of
 * weight samples per cell along each edge, and the weights that the map
 * editor painted, with their number of layers, or NULL when it painted
 * none.
 */
typedef struct TerrainCells {
    uint32_t width;
    uint32_t height;
    const uint8_t* classes;
    uint32_t weightsPerCell;
    const uint8_t* paintedWeights;
    uint32_t paintedLayers;
} TerrainCells;

typedef struct TerrainWeights {
    uint32_t weightsPerCell;
    /* The picture of one layer has this many samples along each edge. */
    uint32_t width;
    uint32_t height;
    uint32_t layerCount;
    uint8_t* bytes;
} TerrainWeights;

/*
 * Generates the weights from the terrain classes of the cells. Each
 * sample takes the material that stands for its cell's class, and a box of
 * one cell around each sample then softens the borders, so a border
 * between two materials spans about one cell. It returns false when memory
 * runs out. The weights own their bytes until terrainWeightsRelease.
 */
bool terrainWeightsGenerate(const TerrainCells* cells, const TerrainSet* set,
                            TerrainWeights* weights);

/*
 * Takes the weights that the map editor painted, or generates them from
 * the cells when there are none or they belong to a terrain set
 * with another number of materials. It returns false when memory runs out.
 */
bool terrainWeightsOfCells(const TerrainCells* cells, const TerrainSet* set,
                           TerrainWeights* weights);

/* Frees the bytes of the weights. */
void terrainWeightsRelease(TerrainWeights* weights);
