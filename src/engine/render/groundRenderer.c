#include "engine/render/groundRenderer.h"

#include "engine/platform/parallel.h"
#include "engine/terrain/terrainHeight.h"
#include "engine/terrain/terrainShadows.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PATH_CAPACITY = 512,
};

/* A road is cut into pieces no longer than this along its curve, in world units. */
static const float ROAD_PIECE = 0.5F;

static const float TWO_PI = 6.28318530718F;
/* Decals keep their own colours. */
static const Color WHITE = {255, 255, 255, 255};

struct GroundRenderer {
    Platform* platform;
    uint32_t width;
    uint32_t height;
    GraphicsTerrain* terrain;
    /* One colour per cell, red, green and blue, in rows from the northern edge. */
    uint8_t* cellColours;
    /* The light of every corner under the shadows of hills, kept to relight a part of it. */
    uint8_t* cornerLight;
    /* The decals of the terrain set and their textures, in the set's order. */
    uint32_t decalCount;
    TerrainDecal decals[TERRAIN_SET_MAX_DECALS];
    GraphicsTexture* decalTextures[TERRAIN_SET_MAX_DECALS];
    /* A mask that marks nothing, so decals keep their own colours. */
    GraphicsTexture* plainMask;
};

static float fixedToFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

float groundHeightAt(const Fixed* cornerHeights, uint32_t width, uint32_t height, float x,
                     float y) {
    Fixed ground =
        terrainHeightAt(cornerHeights, width, height, (Fixed)lroundf(x * (float)FIXED_ONE),
                        (Fixed)lroundf(y * (float)FIXED_ONE));
    return fixedToFloat(ground);
}

/*
 * Multiplies the colour of every pixel by its alpha. PNG files store
 * colours apart from their alpha, but the sprite batch blends colours that
 * are already multiplied, as the packed sprite pages are; without this the
 * soft edges of a decal would glow.
 */
static void premultiplyAlpha(GraphicsImage* image) {
    size_t pixelCount = (size_t)image->width * (size_t)image->height;
    for (size_t pixel = 0; pixel < pixelCount; pixel++) {
        uint8_t* bytes = image->pixels + pixel * 4;
        for (int channel = 0; channel < 3; channel++) {
            bytes[channel] = (uint8_t)((bytes[channel] * bytes[3] + 127) / 255);
        }
    }
}

/* Loads the texture of every decal of the terrain set, and the mask that decals use. */
static bool loadDecals(GroundRenderer* ground, const TerrainSet* set,
                       const ContentFolders* content) {
    uint8_t blank[4] = {0, 0, 0, 0};
    GraphicsImage plain = {blank, 1, 1};
    ground->plainMask = graphicsCreateTexture(ground->platform, &plain);
    if (ground->plainMask == NULL) {
        return false;
    }
    for (uint32_t decal = 0; decal < set->decalCount; decal++) {
        char path[PATH_CAPACITY];
        contentPath(content, set->decals[decal].texture, path, sizeof path);
        GraphicsImage image;
        if (!graphicsLoadImage(path, &image)) {
            fprintf(stderr, "phantom: the decal %s cannot be read\n", path);
            return false;
        }
        premultiplyAlpha(&image);
        ground->decalTextures[decal] = graphicsCreateTexture(ground->platform, &image);
        graphicsFreeImage(&image);
        if (ground->decalTextures[decal] == NULL) {
            return false;
        }
        ground->decals[decal] = set->decals[decal];
        ground->decalCount = decal + 1;
    }
    return true;
}

/*
 * The images of the terrain set's materials while they are read: each
 * material's texture and normal map are read by a job of their own on one
 * of the cores (platformRunInParallel), since decoding the PNG files takes
 * most of the time of creating the ground. A material without a normal map
 * keeps an image without pixels there. The paths are found beforehand, so
 * the jobs only read files.
 */
typedef struct MaterialImages {
    uint32_t count;
    char paths[TERRAIN_SET_MAX_MATERIALS][PATH_CAPACITY];
    char normalPaths[TERRAIN_SET_MAX_MATERIALS][PATH_CAPACITY];
    bool read[TERRAIN_SET_MAX_MATERIALS];
    bool normalRead[TERRAIN_SET_MAX_MATERIALS];
    GraphicsImage* images;
    GraphicsImage* normals;
} MaterialImages;

/* Reads the texture and the normal map of one material; a job of platformRunInParallel. */
static void readMaterial(void* context, uint32_t material) {
    MaterialImages* reading = context;
    reading->read[material] =
        graphicsLoadImage(reading->paths[material], &reading->images[material]);
    reading->normalRead[material] =
        reading->normalPaths[material][0] == '\0' ||
        graphicsLoadImage(reading->normalPaths[material], &reading->normals[material]);
}

/* Tells whether an image is as large as the first material's, as the texture of layers needs. */
static bool sizeFits(const GraphicsImage* image, const GraphicsImage* first, const char* path) {
    if (image->pixels == NULL || (image->width == first->width && image->height == first->height)) {
        return true;
    }
    fprintf(stderr, "phantom: %s must be as large as the first material's image\n", path);
    return false;
}

/*
 * Loads the image and the normal map of every material that names one.
 * All of them must have the size of the first material's image, since they
 * share one texture of layers each. The caller frees the images, also when
 * this fails.
 */
static bool loadMaterialImages(const TerrainSet* set, const ContentFolders* content,
                               GraphicsImage* images, GraphicsImage* normals) {
    MaterialImages reading = {.count = set->materialCount, .images = images, .normals = normals};
    for (uint32_t material = 0; material < set->materialCount; material++) {
        const TerrainMaterial* definition = &set->materials[material];
        contentPath(content, definition->texture, reading.paths[material], PATH_CAPACITY);
        if (definition->normalMap[0] != '\0') {
            contentPath(content, definition->normalMap, reading.normalPaths[material],
                        PATH_CAPACITY);
        }
    }
    platformRunInParallel(readMaterial, &reading, set->materialCount);
    for (uint32_t material = 0; material < set->materialCount; material++) {
        if (!reading.read[material]) {
            fprintf(stderr, "phantom: the material %s cannot be read\n", reading.paths[material]);
            return false;
        }
        if (!reading.normalRead[material]) {
            fprintf(stderr, "phantom: the normal map %s cannot be read\n",
                    reading.normalPaths[material]);
            return false;
        }
        if (!sizeFits(&images[material], &images[0], reading.paths[material]) ||
            !sizeFits(&normals[material], &images[0], reading.normalPaths[material])) {
            return false;
        }
    }
    return true;
}

/* Returns the height of a corner in world units, the nearest corner of the map for one beyond it.
 */
static float cornerHeight(const Fixed* cornerHeights, uint32_t mapWidth, uint32_t mapHeight,
                          int64_t column, int64_t row) {
    column = column < 0 ? 0 : (column > (int64_t)mapWidth ? (int64_t)mapWidth : column);
    row = row < 0 ? 0 : (row > (int64_t)mapHeight ? (int64_t)mapHeight : row);
    return fixedToFloat(cornerHeights[(size_t)row * ((size_t)mapWidth + 1) + (size_t)column]);
}

/*
 * Writes the normal of a corner, of length one: the slopes come from the
 * heights of its four neighbours by central differences, the usual
 * normals of a height field, so the shading changes smoothly from corner
 * to corner. At the map's edges the corner itself stands in for the
 * missing neighbour.
 */
static void cornerNormal(const Fixed* cornerHeights, uint32_t mapWidth, uint32_t mapHeight,
                         int64_t column, int64_t row, float normal[3]) {
    float west = cornerHeight(cornerHeights, mapWidth, mapHeight, column - 1, row);
    float east = cornerHeight(cornerHeights, mapWidth, mapHeight, column + 1, row);
    float south = cornerHeight(cornerHeights, mapWidth, mapHeight, column, row - 1);
    float north = cornerHeight(cornerHeights, mapWidth, mapHeight, column, row + 1);
    float spanX = (column > 0 && column < (int64_t)mapWidth) ? 2.0F : 1.0F;
    float spanY = (row > 0 && row < (int64_t)mapHeight) ? 2.0F : 1.0F;
    float slopeX = (east - west) / spanX;
    float slopeY = (north - south) / spanY;
    float length = sqrtf(slopeX * slopeX + slopeY * slopeY + 1.0F);
    normal[0] = -slopeX / length;
    normal[1] = -slopeY / length;
    normal[2] = 1.0F / length;
}

/* Returns the normals of the corners of a region of cells, three numbers each, or NULL. */
static float* cornerNormals(const Fixed* cornerHeights, uint32_t mapWidth, uint32_t mapHeight,
                            GraphicsCellRegion region) {
    size_t columns = (size_t)region.width + 1;
    size_t rows = (size_t)region.height + 1;
    float* normals = malloc(sizeof(float) * 3 * columns * rows);
    for (size_t row = 0; normals != NULL && row < rows; row++) {
        for (size_t column = 0; column < columns; column++) {
            cornerNormal(cornerHeights, mapWidth, mapHeight, (int64_t)region.left + (int64_t)column,
                         (int64_t)region.bottom + (int64_t)row,
                         normals + (row * columns + column) * 3);
        }
    }
    return normals;
}

/* Converts the corner heights of a region of cells to the floats of the mesh. */
static float* convertHeights(const Fixed* cornerHeights, uint32_t mapWidth,
                             GraphicsCellRegion region) {
    size_t columns = (size_t)region.width + 1;
    size_t rows = (size_t)region.height + 1;
    float* heights = malloc(sizeof(float) * columns * rows);
    for (size_t row = 0; heights != NULL && row < rows; row++) {
        const Fixed* source =
            cornerHeights + (region.bottom + row) * ((size_t)mapWidth + 1) + region.left;
        for (size_t column = 0; column < columns; column++) {
            heights[row * columns + column] = fixedToFloat(source[column]);
        }
    }
    return heights;
}

/* Returns the average colour of an image, from every seventh pixel. */
static void averageColour(const GraphicsImage* image, float colour[3]) {
    float totals[3] = {0.0F, 0.0F, 0.0F};
    size_t count = 0;
    size_t pixelCount = (size_t)image->width * (size_t)image->height;
    for (size_t pixel = 0; pixel < pixelCount; pixel += 7) {
        for (int channel = 0; channel < 3; channel++) {
            totals[channel] += (float)image->pixels[pixel * 4 + (size_t)channel];
        }
        count++;
    }
    for (int channel = 0; channel < 3; channel++) {
        colour[channel] = count > 0 ? totals[channel] / (float)count : 0.0F;
    }
}

/* Gives every cell the colours of the materials, mixed by the weights at its middle. */
static bool mixCellColours(GroundRenderer* ground, const TerrainSet* set,
                           const GraphicsImage* images, const TerrainWeights* weights) {
    float colours[TERRAIN_SET_MAX_MATERIALS][3];
    for (uint32_t material = 0; material < set->materialCount; material++) {
        averageColour(&images[material], colours[material]);
    }
    ground->cellColours = malloc((size_t)ground->width * ground->height * 3);
    if (ground->cellColours == NULL) {
        return false;
    }
    size_t layerBytes = (size_t)weights->width * weights->height * 4;
    uint32_t middle = weights->weightsPerCell / 2;
    for (uint32_t y = 0; y < ground->height; y++) {
        for (uint32_t x = 0; x < ground->width; x++) {
            size_t sampleRow = (size_t)y * weights->weightsPerCell + middle;
            size_t sampleColumn = (size_t)x * weights->weightsPerCell + middle;
            size_t sample = sampleRow * weights->width + sampleColumn;
            float mixed[3] = {0.0F, 0.0F, 0.0F};
            float total = 0.0F;
            for (uint32_t material = 0; material < set->materialCount; material++) {
                /* Each layer of the weights holds four materials, one per channel. */
                size_t layer = material / 4;
                size_t byte = layer * layerBytes + sample * 4 + material % 4;
                float weight = (float)weights->bytes[byte];
                total += weight;
                for (int channel = 0; channel < 3; channel++) {
                    mixed[channel] += colours[material][channel] * weight;
                }
            }
            /* Row 0 is the southern edge, which a picture shows at its bottom. */
            size_t row = (size_t)(ground->height - 1 - y);
            uint8_t* colour = &ground->cellColours[(row * ground->width + x) * 3];
            for (int channel = 0; channel < 3; channel++) {
                colour[channel] = (uint8_t)(total > 0.0F ? mixed[channel] / total : 0.0F);
            }
        }
    }
    return true;
}

/* Returns the light of every corner under the shadows of hills, which the caller frees. */
static uint8_t* castShadows(const Fixed* cornerHeights, uint32_t width, uint32_t height) {
    uint8_t* light = malloc(((size_t)width + 1) * ((size_t)height + 1));
    if (light != NULL) {
        terrainCastShadows(cornerHeights, width, height, light);
    }
    return light;
}

/* Uploads the terrain. The images, weights and heights are only needed until then. */
static bool uploadTerrain(GroundRenderer* ground, const TerrainCells* cells,
                          const Fixed* cornerHeights, const TerrainSet* set,
                          const ContentFolders* content) {
    GraphicsImage images[TERRAIN_SET_MAX_MATERIALS] = {0};
    GraphicsImage normalImages[TERRAIN_SET_MAX_MATERIALS] = {0};
    TerrainWeights weights = {0};
    GraphicsCellRegion whole = {0, 0, cells->width, cells->height};
    float* heights = convertHeights(cornerHeights, cells->width, whole);
    float* normals = cornerNormals(cornerHeights, cells->width, cells->height, whole);
    uint8_t* light = castShadows(cornerHeights, cells->width, cells->height);
    bool ready = heights != NULL && normals != NULL && light != NULL &&
                 loadMaterialImages(set, content, images, normalImages) &&
                 terrainWeightsOfCells(cells, set, &weights) &&
                 mixCellColours(ground, set, images, &weights);
    if (ready) {
        GraphicsTerrainInfo info = {
            .width = cells->width,
            .height = cells->height,
            .cornerHeights = heights,
            .cornerNormals = normals,
            .materialCount = set->materialCount,
            .materialImages = images,
            .normalImages = normalImages,
            .weightsPerCell = weights.weightsPerCell,
            .weights = weights.bytes,
            .noiseStrength = fixedToFloat(set->borderNoise),
            .cornerLight = light,
        };
        for (uint32_t material = 0; material < set->materialCount; material++) {
            info.materialScales[material] = fixedToFloat(set->materials[material].scale);
        }
        ground->terrain = graphicsCreateTerrain(ground->platform, &info);
        ready = ground->terrain != NULL;
    }
    for (uint32_t material = 0; material < set->materialCount; material++) {
        graphicsFreeImage(&images[material]);
        graphicsFreeImage(&normalImages[material]);
    }
    terrainWeightsRelease(&weights);
    free(heights);
    free(normals);
    /* The light is kept, so a change of the heights relights only the corners it shades. */
    ground->cornerLight = light;
    return ready;
}

GroundRenderer* groundRendererCreate(Platform* platform, const TerrainCells* cells,
                                     const Fixed* cornerHeights, const TerrainSet* set,
                                     const ContentFolders* content) {
    GroundRenderer* ground = calloc(1, sizeof *ground);
    if (ground == NULL) {
        return NULL;
    }
    ground->platform = platform;
    ground->width = cells->width;
    ground->height = cells->height;
    if (!uploadTerrain(ground, cells, cornerHeights, set, content) ||
        !loadDecals(ground, set, content)) {
        groundRendererDestroy(ground);
        return NULL;
    }
    return ground;
}

void groundRendererDestroy(GroundRenderer* ground) {
    if (ground == NULL) {
        return;
    }
    graphicsDestroyTerrain(ground->platform, ground->terrain);
    for (uint32_t decal = 0; decal < ground->decalCount; decal++) {
        graphicsDestroyTexture(ground->platform, ground->decalTextures[decal]);
    }
    graphicsDestroyTexture(ground->platform, ground->plainMask);
    free(ground->cellColours);
    free(ground->cornerLight);
    free(ground);
}

/* Returns the region grown by one cell on every side, within the map. */
static GraphicsCellRegion growRegion(GraphicsCellRegion region, uint32_t mapWidth,
                                     uint32_t mapHeight) {
    uint32_t left = region.left > 0 ? region.left - 1 : 0;
    uint32_t bottom = region.bottom > 0 ? region.bottom - 1 : 0;
    uint32_t right = region.left + region.width + 1;
    uint32_t top = region.bottom + region.height + 1;
    right = right < mapWidth ? right : mapWidth;
    top = top < mapHeight ? top : mapHeight;
    return (GraphicsCellRegion){left, bottom, right - left, top - bottom};
}

bool groundRendererRefresh(GroundRenderer* ground, const TerrainCells* cells,
                           const Fixed* cornerHeights, GraphicsCellRegion region) {
    /* A corner's normal follows its neighbours, so the corners around the change turn too. */
    GraphicsCellRegion turned = growRegion(region, cells->width, cells->height);
    float* heights = convertHeights(cornerHeights, cells->width, turned);
    float* normals = cornerNormals(cornerHeights, cells->width, cells->height, turned);
    /* A hill's shadow reaches beyond the region it was raised in, as far as shadows reach. */
    terrainRecastShadows(cornerHeights, cells->width, cells->height, region.left, region.bottom,
                         region.width, region.height, ground->cornerLight);
    const uint8_t* light = ground->cornerLight;
    bool refreshed =
        heights != NULL && normals != NULL &&
        graphicsUpdateTerrainHeights(ground->platform, ground->terrain, heights, normals, turned) &&
        graphicsUpdateTerrainLight(ground->platform, ground->terrain, light) &&
        cells->paintedWeights != NULL &&
        graphicsUpdateTerrainWeights(ground->platform, ground->terrain, cells->paintedWeights,
                                     region);
    free(heights);
    free(normals);
    return refreshed;
}

GraphicsCellRegion groundRendererVisibleCells(const Camera* camera, uint32_t mapWidth,
                                              uint32_t mapHeight, float highest) {
    /* High ground below the view's bottom edge appears inside it, raised by its height. */
    float below = highest * camera->pixelsPerHeight;
    ScreenPoint corners[4] = {
        {0.0F, 0.0F},
        {camera->viewWidth, 0.0F},
        {0.0F, camera->viewHeight + below},
        {camera->viewWidth, camera->viewHeight + below},
    };
    float left = (float)mapWidth;
    float right = 0.0F;
    float bottom = (float)mapHeight;
    float top = 0.0F;
    for (int corner = 0; corner < 4; corner++) {
        float x = 0.0F;
        float y = 0.0F;
        (void)cameraPickGround(camera, corners[corner], &x, &y);
        left = fminf(left, x);
        right = fmaxf(right, x);
        bottom = fminf(bottom, y);
        top = fmaxf(top, y);
    }
    /* A cell of margin keeps the edges' half cells in. */
    int32_t first = (int32_t)floorf(left) - 1;
    int32_t last = (int32_t)ceilf(right) + 1;
    int32_t low = (int32_t)floorf(bottom) - 1;
    int32_t high = (int32_t)ceilf(top) + 1;
    first = first < 0 ? 0 : first;
    low = low < 0 ? 0 : low;
    last = last > (int32_t)mapWidth ? (int32_t)mapWidth : last;
    high = high > (int32_t)mapHeight ? (int32_t)mapHeight : high;
    if (last <= first || high <= low) {
        /* Nothing of the map is in view; one cell keeps the region from meaning the whole map. */
        return (GraphicsCellRegion){0, 0, 1, 1};
    }
    return (GraphicsCellRegion){(uint32_t)first, (uint32_t)low, (uint32_t)(last - first),
                                (uint32_t)(high - low)};
}

GraphicsTerrain* groundRendererTerrain(const GroundRenderer* ground) {
    return ground->terrain;
}

const uint8_t* groundRendererCellColours(const GroundRenderer* ground) {
    return ground->cellColours;
}

int32_t groundRendererFindDecal(const GroundRenderer* ground, const char* name) {
    for (uint32_t decal = 0; decal < ground->decalCount; decal++) {
        if (strcmp(ground->decals[decal].name, name) == 0) {
            return (int32_t)decal;
        }
    }
    return -1;
}

const TerrainDecal* groundRendererDecal(const GroundRenderer* ground, uint32_t number) {
    return &ground->decals[number];
}

void groundRendererDrawDecal(const GroundRenderer* ground, SpriteBatch* batch, const Camera* camera,
                             const Fixed* cornerHeights, uint32_t number,
                             GroundPlacement placement) {
    const TerrainDecal* kind = &ground->decals[number];
    spriteBatchUseTextures(batch, ground->decalTextures[number], ground->plainMask);
    float length = fixedToFloat(kind->length) * placement.scale;
    float width = fixedToFloat(kind->width) * placement.scale;
    float angle = (float)placement.angle * TWO_PI / 65536.0F;
    float alongX = cosf(angle);
    float alongY = sinf(angle);
    uint32_t piecesAlong = (uint32_t)fmaxf(1.0F, ceilf(length));
    uint32_t piecesAcross = (uint32_t)fmaxf(1.0F, ceilf(width));
    for (uint32_t across = 0; across < piecesAcross; across++) {
        for (uint32_t along = 0; along < piecesAlong; along++) {
            float first[2] = {(float)along / (float)piecesAlong,
                              (float)across / (float)piecesAcross};
            float last[2] = {(float)(along + 1) / (float)piecesAlong,
                             (float)(across + 1) / (float)piecesAcross};
            /* A texture coordinate (u, v) lies u along the length and v across, from the left. */
            float corners[4][2] = {
                {first[0], first[1]}, {last[0], first[1]}, {last[0], last[1]}, {first[0], last[1]}};
            ScreenPoint screen[4];
            for (int corner = 0; corner < 4; corner++) {
                float forward = (corners[corner][0] - 0.5F) * length;
                float side = (0.5F - corners[corner][1]) * width;
                float x = placement.x + alongX * forward - alongY * side;
                float y = placement.y + alongY * forward + alongX * side;
                float z = groundHeightAt(cornerHeights, ground->width, ground->height, x, y);
                screen[corner] = cameraToScreen(camera, x, y, z);
            }
            AtlasRegion region = {first[0], first[1], last[0], last[1]};
            spriteBatchAddQuad(batch, screen, region, WHITE, WHITE);
        }
    }
}

/* The points of a road's curve and the way to its left at each, as the pieces of a road need them.
 */
typedef struct RoadBand {
    const CurvePoint* samples;
    uint32_t count;
    float width;
} RoadBand;

/* Returns the direction to the left of the curve at a sample, of length one. */
static CurvePoint leftOf(const RoadBand* band, uint32_t sample) {
    CurvePoint before = band->samples[sample > 0 ? sample - 1 : 0];
    CurvePoint after = band->samples[sample + 1 < band->count ? sample + 1 : sample];
    float alongX = after.x - before.x;
    float alongY = after.y - before.y;
    float length = hypotf(alongX, alongY);
    if (length <= 0.0F) {
        return (CurvePoint){0.0F, 1.0F};
    }
    return (CurvePoint){-alongY / length, alongX / length};
}

/* Returns where a point of the band lies on the screen: at a sample, a share across from the left.
 */
static ScreenPoint bandPoint(const GroundRenderer* ground, const Camera* camera,
                             const Fixed* cornerHeights, const RoadBand* band, uint32_t sample,
                             float across) {
    CurvePoint left = leftOf(band, sample);
    float side = (0.5F - across) * band->width;
    float x = band->samples[sample].x + left.x * side;
    float y = band->samples[sample].y + left.y * side;
    float z = groundHeightAt(cornerHeights, ground->width, ground->height, x, y);
    return cameraToScreen(camera, x, y, z);
}

/* Tells whether a quad on the screen lies wholly beyond one edge of the camera's view. */
static bool outsideView(const Camera* camera, const ScreenPoint corners[4]) {
    bool left = true;
    bool right = true;
    bool above = true;
    bool below = true;
    for (int corner = 0; corner < 4; corner++) {
        left &= corners[corner].x < 0.0F;
        right &= corners[corner].x > camera->viewWidth;
        above &= corners[corner].y < 0.0F;
        below &= corners[corner].y > camera->viewHeight;
    }
    return left || right || above || below;
}

void groundRendererDrawRoad(const GroundRenderer* ground, SpriteBatch* batch, const Camera* camera,
                            const Fixed* cornerHeights, uint32_t number, const CurvePoint* points,
                            uint32_t pointCount, float scale) {
    const TerrainDecal* kind = &ground->decals[number];
    float repeat = fixedToFloat(kind->length) * scale;
    float width = fixedToFloat(kind->width) * scale;
    /* The pieces of one repeat of the texture end exactly where the next repeat begins. */
    uint32_t piecesPerRepeat = (uint32_t)fmaxf(1.0F, ceilf(repeat / ROAD_PIECE));
    float spacing = repeat / (float)piecesPerRepeat;
    float length = roadCurveLength(points, pointCount);
    uint32_t capacity = (uint32_t)ceilf(length / spacing) + 2;
    CurvePoint* samples = length > 0.0F ? malloc(sizeof(CurvePoint) * capacity) : NULL;
    if (samples == NULL) {
        return;
    }
    RoadBand band = {samples, roadCurveSample(points, pointCount, spacing, samples, capacity),
                     width};
    uint32_t piecesAcross = (uint32_t)fmaxf(1.0F, ceilf(width));
    spriteBatchUseTextures(batch, ground->decalTextures[number], ground->plainMask);
    for (uint32_t sample = 0; sample + 1 < band.count; sample++) {
        float step = hypotf(samples[sample + 1].x - samples[sample].x,
                            samples[sample + 1].y - samples[sample].y);
        float firstAlong = (float)(sample % piecesPerRepeat) / (float)piecesPerRepeat;
        float lastAlong = firstAlong + step / repeat;
        for (uint32_t across = 0; across < piecesAcross; across++) {
            float firstAcross = (float)across / (float)piecesAcross;
            float lastAcross = (float)(across + 1) / (float)piecesAcross;
            /* Clockwise from the corner that shows the region's top left, as for decals. */
            ScreenPoint screen[4] = {
                bandPoint(ground, camera, cornerHeights, &band, sample, firstAcross),
                bandPoint(ground, camera, cornerHeights, &band, sample + 1, firstAcross),
                bandPoint(ground, camera, cornerHeights, &band, sample + 1, lastAcross),
                bandPoint(ground, camera, cornerHeights, &band, sample, lastAcross),
            };
            if (outsideView(camera, screen)) {
                continue;
            }
            AtlasRegion region = {firstAlong, firstAcross, lastAlong, lastAcross};
            spriteBatchAddQuad(batch, screen, region, WHITE, WHITE);
        }
    }
    free(samples);
}
