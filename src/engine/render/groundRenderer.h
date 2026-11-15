#pragma once

#include "engine/data/content.h"

#include "engine/core/angle.h"
#include "engine/core/fixedPoint.h"
#include "engine/platform/graphics.h"
#include "engine/platform/platform.h"
#include "engine/render/camera.h"
#include "engine/render/spriteBatch.h"
#include "engine/terrain/roadCurve.h"
#include "engine/terrain/terrainSet.h"
#include "engine/terrain/terrainWeights.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The ground of a map on the graphics card, as an engine service that any
 * scene stands on: the height field with the blended materials of its
 * terrain set, the set's decals, and one colour per cell for minimaps. It
 * knows nothing of what stands on the ground; a scene draws that on top.
 * The terrain itself is drawn by the graphics layer with each frame, from
 * groundRendererTerrain; decals go into the scene's sprite batch.
 */
typedef struct GroundRenderer GroundRenderer;

/*
 * Uploads the ground of a map: the cells with their classes and painted
 * weights, and the heights of their corners, (width + 1) * (height + 1)
 * of them as terrainHeight.h lays them down. It loads the textures of the
 * set's materials and decals from the content folders. It returns NULL and
 * says why on the standard error when a texture is missing or the
 * graphics card refuses the upload.
 */
GroundRenderer* groundRendererCreate(Platform* platform, const TerrainCells* cells,
                                     const Fixed* cornerHeights, const TerrainSet* set,
                                     const ContentFolders* content);

void groundRendererDestroy(GroundRenderer* ground);

/*
 * Uploads the corner heights and the painted weights of a region of cells
 * again, after an editor changed them; the cells must have painted
 * weights. It returns false when the upload fails or memory runs out.
 */
bool groundRendererRefresh(GroundRenderer* ground, const TerrainCells* cells,
                           const Fixed* cornerHeights, GraphicsCellRegion region);

/*
 * Returns the cells of a map of the size that the camera may show, with
 * room for ground up to the given height to rise into the view from below,
 * which is what the terrain's chunks are culled against.
 */
GraphicsCellRegion groundRendererVisibleCells(const Camera* camera, uint32_t mapWidth,
                                              uint32_t mapHeight, float highest);

/* Returns the terrain that the graphics layer draws under every frame. */
GraphicsTerrain* groundRendererTerrain(const GroundRenderer* ground);

/*
 * Returns one colour per cell, red, green and blue, mixed from the average
 * colours of the materials by the weights at the cell's middle, in rows
 * from the northern edge, as a picture of the map shows them.
 */
const uint8_t* groundRendererCellColours(const GroundRenderer* ground);

/* Returns the number of the terrain set's decal of the name, or -1 when the set has none. */
int32_t groundRendererFindDecal(const GroundRenderer* ground, const char* name);

/* Returns the terrain set's decal of the number, which must be below the set's decal count. */
const TerrainDecal* groundRendererDecal(const GroundRenderer* ground, uint32_t number);

/* Where a decal lies: its middle, its turn and its scale, in world units. */
typedef struct GroundPlacement {
    float x;
    float y;
    Angle angle;
    float scale;
} GroundPlacement;

/*
 * Lays a decal of the terrain set on the ground into the sprite batch. It
 * is cut into pieces of about a cell, so it follows the hills of the corner
 * heights, and each piece shows its part of the texture, which runs along
 * the decal's length from left to right and across its width from top to
 * bottom.
 */
void groundRendererDrawDecal(const GroundRenderer* ground, SpriteBatch* batch, const Camera* camera,
                             const Fixed* cornerHeights, uint32_t number,
                             GroundPlacement placement);

/*
 * Lays a decal of the terrain set along the curve through the points
 * (engine/terrain/roadCurve.h) into the sprite batch, as a road. Its
 * texture runs along the curve, repeating every decal's length times the
 * scale, and spans the decal's width times the scale across it, from the
 * curve's left at the top of the texture to its right at the bottom. The
 * band is cut into pieces of about half a cell along the curve and a cell
 * across, so it follows the hills, and pieces outside the camera's view
 * are left out.
 */
void groundRendererDrawRoad(const GroundRenderer* ground, SpriteBatch* batch, const Camera* camera,
                            const Fixed* cornerHeights, uint32_t number, const CurvePoint* points,
                            uint32_t pointCount, float scale);

/*
 * Returns the height of the ground at a place, from corner heights of a
 * map of the size, as terrainHeightAt finds it, in floating point for
 * drawing.
 */
float groundHeightAt(const Fixed* cornerHeights, uint32_t width, uint32_t height, float x, float y);
