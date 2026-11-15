#include "strategy/render/renderer.h"

#include "engine/platform/graphics.h"
#include "engine/render/atlas.h"
#include "engine/render/spriteSheet.h"
#include "engine/terrain/propSet.h"
#include "engine/terrain/terrainHeight.h"
#include "engine/terrain/terrainWeights.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    /* A frame holds at most this many quads, which is about sixteen for every entity. */
    QUAD_CAPACITY = 65536,
    PATH_CAPACITY = 512,
};

_Static_assert(TERRAIN_SET_MAX_MATERIALS <= GRAPHICS_MAX_MATERIALS,
               "the terrain shader must be able to blend every material of a terrain set");

static const Color WHITE = {255, 255, 255, 255};
static const Color PROP_PLACEHOLDER = {120, 116, 108, 255};
static const Color OUTLINE = {16, 16, 18, 255};
static const Color FACING_MARK = {250, 250, 240, 255};
static const Color SELECTION = {250, 250, 250, 255};
static const Color HEALTH_BACK = {20, 20, 20, 220};
static const Color SHOT = {255, 236, 150, 255};
static const Color PROJECTILE = {255, 214, 120, 255};
static const Color PROJECTILE_TRAIL = {255, 190, 110, 150};
static const Color IMPACT = {255, 170, 70, 220};
static const Color FOG_NONE = {0, 0, 0, 0};
static const Color FOG_EXPLORED = {0, 0, 0, 140};
static const Color FOG_UNEXPLORED = {0, 0, 0, 255};
static const Color MINIMAP_FRAME = {255, 255, 255, 230};
static const Color BOX_FILL = {120, 220, 120, 40};
static const Color BOX_EDGE = {140, 240, 140, 255};
static const Color MOVE_MARKER = {120, 240, 120, 255};
static const Color ATTACK_MARKER = {250, 80, 70, 255};
/* The middle ring of a building is the owner's colour at three fifths of its brightness. */
static const Color DARKER = {153, 153, 153, 255};
static const uint8_t BACKGROUND[3] = {18, 20, 24};

static const Color PLACEMENT_FITS = {90, 230, 100, 120};
static const Color PLACEMENT_BLOCKED = {240, 70, 60, 130};
static const Color RALLY = {245, 240, 150, 255};
static const Color CARGO_BACK = {20, 20, 20, 220};
static const Color MARK_BACK = {14, 15, 18, 210};
static const Color PRIMARY_MARK = {250, 228, 120, 255};
static const Color UNPOWERED_MARK = {245, 92, 72, 255};
/* A building that has stopped for the lack of power is drawn this much darker. */
static const Color UNPOWERED_TINT = {120, 120, 132, 255};

/* A mark on the map keeps this much room around its word. */
static const float MARK_PADDING = 3.0F;

/* Icons face south-east, toward the viewer's right, which shows their side and front. */
static const Angle ICON_FACING = (Angle)(65536 - ANGLE_QUARTER_TURN / 2);

/*
 * A resource field is drawn as four crystals in its cell. These are their
 * places inside the cell, before each cell moves them a little of its own.
 */
static const float CRYSTAL_SPOTS[4][2] = {
    {0.28F, 0.30F},
    {0.70F, 0.26F},
    {0.30F, 0.72F},
    {0.72F, 0.70F},
};

/* A shot stays visible for this many ticks after it was fired. */
static const uint32_t SHOT_TICKS = 2;

static const float TWO_PI = 6.28318531F;

/* An entity as it appears in this frame, between the two snapshots. */
/*
 * An entity of the snapshot, or a prop of the map, as it is drawn in this
 * frame. Props are sorted by depth with the entities, so a unit passes in
 * front of a rock and behind it; a prop has no view or type, and carries
 * its definition instead.
 */
typedef struct DrawnEntity {
    const EntityView* view;
    const EntityDefinition* type;
    const PropDefinition* prop;
    /* A prop may be drawn larger or smaller than its sprite; entities keep a scale of 1. */
    float scale;
    /* The handle's index of an entity, or a number after every entity's for a prop. */
    uint32_t order;
    /* An enemy building drawn where it was last seen, which the local player does not see now. */
    bool ghost;
    /* The number of the entity's sprite in the sheet, or -1 when it is drawn as a placeholder. */
    int32_t sprite;
    float x;
    float y;
    float facing;
    /* The facings of the hull and of the turret as angles, which choose the frames of a sprite. */
    Angle facingAngle;
    Angle turretAngle;
    ScreenPoint centre;
    /* Entities lower on the screen stand nearer to the viewer and are drawn later. */
    float depth;
    /* The rectangle on the screen that encloses the entity's shape. */
    float left;
    float top;
    float right;
    float bottom;
} DrawnEntity;

struct Renderer {
    Platform* platform;
    /* The map of the frame being drawn, whose heights the marks on the ground follow. */
    const GameMap* ground;
    SpriteSheet sheet;
    /* The sprite of every entity type in the sheet, or -1 for the placeholder. */
    int32_t spriteOfType[DEFINITIONS_MAX_ENTITY_TYPES];
    /* The sprite of the projectile that every entity type fires, or -1 for a dot. */
    int32_t spriteOfProjectile[DEFINITIONS_MAX_ENTITY_TYPES];
    /* The level of the sheet that this frame draws, and the screen size of one of its pixels. */
    uint32_t level;
    float spriteScale;
    float density;
    Atlas atlas;
    GraphicsTexture* atlasColors;
    GraphicsTexture* atlasMasks;
    GraphicsTerrain* terrain;
    SpriteBatch batch;
    DrawnEntity* drawn;
    uint32_t drawnCount;
    /* The enemy buildings the local player has seen, as they were last seen. */
    uint32_t ghostCount;
    EntityView* ghosts;
    /* The place of each entity slot in the current snapshot, or -1, rebuilt every frame. */
    int32_t* viewOfSlot;
    /*
     * The cells of the map that hold resources at the start, in the order of
     * their cells, which is the order of the snapshot's amounts, with their
     * types and their starting amounts.
     */
    uint32_t fieldCount;
    uint32_t* fieldCells;
    uint8_t* fieldTypes;
    uint16_t* fieldStarts;
    uint32_t mapWidth;
    /*
     * The fonts, the texture of their glyph atlas and a mask without any
     * owner's colour for it. The texture is uploaded again whenever the
     * fonts are rasterised anew, for a new size or a new pixel density.
     */
    Fonts* fonts;
    GraphicsTexture* fontAtlas;
    GraphicsTexture* fontMask;
    /* The decals of the terrain set and their textures, in the set's order. */
    uint32_t decalCount;
    TerrainDecal decals[TERRAIN_SET_MAX_DECALS];
    GraphicsTexture* decalTextures[TERRAIN_SET_MAX_DECALS];
    /*
     * The decal that every entity type's projectile leaves where it lands,
     * or -1 for none, and the projectile's splash radius, which sizes it.
     */
    int32_t craterOfType[DEFINITIONS_MAX_ENTITY_TYPES];
    Fixed craterSplash[DEFINITIONS_MAX_ENTITY_TYPES];
    /*
     * The craters laid during play, whose kind is a decal of the set, in a
     * ring that replaces the oldest once it is full; the next one goes to
     * craterNext.
     */
    MapLook craters[RENDERER_MAX_CRATERS];
    uint32_t craterCount;
    uint32_t craterNext;
    /*
     * The minimap: the colour of every cell's ground, made once from the
     * materials, and the picture on the graphics card, made from it with
     * the fields and the fog of war again whenever the snapshot is newer.
     */
    uint8_t* minimapGround;
    GraphicsImage minimapImage;
    GraphicsTexture* minimapTexture;
    uint32_t minimapTick;
    bool minimapDrawn;
    /* The props of the game and the sprite of each in the sheet, or -1 for the placeholder. */
    PropSet props;
    int32_t spriteOfProp[PROP_SET_MAX_PROPS];
};

static float fixedToFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

static float angleToRadians(Angle angle) {
    return (float)angle * TWO_PI / 65536.0F;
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

/* Loads the texture of every decal of the terrain set. */
static bool loadDecals(Renderer* renderer, const TerrainSet* set, const char* gameFolder) {
    for (uint32_t decal = 0; decal < set->decalCount; decal++) {
        char path[PATH_CAPACITY];
        snprintf(path, sizeof path, "%s/%s", gameFolder, set->decals[decal].texture);
        GraphicsImage image;
        if (!graphicsLoadImage(path, &image)) {
            return false;
        }
        premultiplyAlpha(&image);
        renderer->decalTextures[decal] = graphicsCreateTexture(renderer->platform, &image);
        graphicsFreeImage(&image);
        if (renderer->decalTextures[decal] == NULL) {
            return false;
        }
        renderer->decals[decal] = set->decals[decal];
        renderer->decalCount = decal + 1;
    }
    return true;
}

/* Loads the game's props; their sprites are matched once the sheet is loaded. */
static bool loadProps(Renderer* renderer, const char* gameFolder) {
    char error[PATH_CAPACITY];
    if (!propSetLoad(gameFolder, &renderer->props, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    return true;
}

/* Loads the image of every material. All of them must have the same size. */
static bool loadMaterialImages(const TerrainSet* set, const char* gameFolder,
                               GraphicsImage* images) {
    for (uint32_t material = 0; material < set->materialCount; material++) {
        char path[PATH_CAPACITY];
        snprintf(path, sizeof path, "%s/%s", gameFolder, set->materials[material].texture);
        if (!graphicsLoadImage(path, &images[material])) {
            return false;
        }
        if (images[material].width != images[0].width ||
            images[material].height != images[0].height) {
            fprintf(stderr, "phantom: %s must be as large as the first material's image\n", path);
            return false;
        }
    }
    return true;
}

static float* convertHeights(const GameMap* map) {
    size_t cornerCount = ((size_t)map->width + 1) * ((size_t)map->height + 1);
    float* heights = malloc(sizeof(float) * cornerCount);
    for (size_t corner = 0; heights != NULL && corner < cornerCount; corner++) {
        heights[corner] = fixedToFloat(map->cornerHeights[corner]);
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

/*
 * Makes the minimap's ground: each cell takes the colours of the
 * materials, mixed by the weights at its middle, and the picture of the
 * graphics card that the minimap is drawn from.
 */
static bool prepareMinimap(Renderer* renderer, const GameMap* map, const TerrainSet* set,
                           const GraphicsImage* images, const TerrainWeights* weights) {
    float colours[TERRAIN_SET_MAX_MATERIALS][3];
    for (uint32_t material = 0; material < set->materialCount; material++) {
        averageColour(&images[material], colours[material]);
    }
    size_t cellCount = (size_t)map->width * map->height;
    renderer->minimapGround = malloc(cellCount * 3);
    renderer->minimapImage =
        (GraphicsImage){malloc(cellCount * 4), (int)map->width, (int)map->height};
    if (renderer->minimapGround == NULL || renderer->minimapImage.pixels == NULL) {
        return false;
    }
    size_t layerBytes = (size_t)weights->width * weights->height * 4;
    uint32_t middle = weights->weightsPerCell / 2;
    for (uint32_t y = 0; y < map->height; y++) {
        for (uint32_t x = 0; x < map->width; x++) {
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
            /* The minimap shows row 0, the southern edge, at its bottom. */
            uint8_t* ground =
                &renderer->minimapGround[((size_t)(map->height - 1 - y) * map->width + x) * 3];
            for (int channel = 0; channel < 3; channel++) {
                ground[channel] = (uint8_t)(total > 0.0F ? mixed[channel] / total : 0.0F);
            }
        }
    }
    memset(renderer->minimapImage.pixels, 255, cellCount * 4);
    renderer->minimapTexture = graphicsCreateTexture(renderer->platform, &renderer->minimapImage);
    return renderer->minimapTexture != NULL;
}

/* Uploads the terrain. The images, weights and heights are only needed until then. */
static bool uploadTerrain(Renderer* renderer, const GameMap* map, const TerrainSet* set,
                          const char* gameFolder) {
    GraphicsImage images[TERRAIN_SET_MAX_MATERIALS] = {0};
    TerrainWeights weights = {0};
    TerrainCells cells = mapTerrainCells(map);
    float* heights = convertHeights(map);
    bool ready = heights != NULL && loadMaterialImages(set, gameFolder, images) &&
                 terrainWeightsOfCells(&cells, set, &weights);
    if (ready) {
        ready = prepareMinimap(renderer, map, set, images, &weights);
    }
    if (ready) {
        GraphicsTerrainInfo info = {
            .width = map->width,
            .height = map->height,
            .cornerHeights = heights,
            .materialCount = set->materialCount,
            .materialImages = images,
            .weightsPerCell = weights.weightsPerCell,
            .weights = weights.bytes,
            .noiseStrength = fixedToFloat(set->borderNoise),
        };
        for (uint32_t material = 0; material < set->materialCount; material++) {
            info.materialScales[material] = fixedToFloat(set->materials[material].scale);
        }
        renderer->terrain = graphicsCreateTerrain(renderer->platform, &info);
        ready = renderer->terrain != NULL;
    }
    for (uint32_t material = 0; material < set->materialCount; material++) {
        graphicsFreeImage(&images[material]);
    }
    terrainWeightsRelease(&weights);
    free(heights);
    return ready;
}

/* Generates the placeholder atlas and uploads it. The images in main memory are freed then. */
static bool uploadAtlas(Renderer* renderer) {
    if (!atlasGenerate(&renderer->atlas)) {
        return false;
    }
    renderer->atlasColors = graphicsCreateTexture(renderer->platform, &renderer->atlas.colors);
    renderer->atlasMasks = graphicsCreateTexture(renderer->platform, &renderer->atlas.masks);
    atlasRelease(&renderer->atlas);
    return renderer->atlasColors != NULL && renderer->atlasMasks != NULL;
}

/*
 * Finds the sprite of every entity type in the sheet. A type whose sprite
 * is missing keeps its placeholder, and the renderer says so once.
 */
/* Returns the sheet's sprite of the name, or -1 with a warning when the sheet lacks it. */
static int32_t findSprite(const Renderer* renderer, const char* name, const char* fallback) {
    int32_t sprite = renderer->sheet.loaded ? spriteIndexFind(&renderer->sheet.index, name) : -1;
    if (sprite < 0) {
        fprintf(stderr, "phantom: the sprite %s is missing, so %s is drawn\n", name, fallback);
    }
    return sprite;
}

static void matchSprites(Renderer* renderer, const GameDefinitions* definitions) {
    for (uint32_t type = 0; type < DEFINITIONS_MAX_ENTITY_TYPES; type++) {
        renderer->spriteOfType[type] = -1;
        renderer->spriteOfProjectile[type] = -1;
    }
    for (uint32_t type = 0; type < definitions->entityTypeCount; type++) {
        const char* name = definitions->entityTypes[type].weapon.projectile.sprite;
        if (name[0] != '\0') {
            renderer->spriteOfProjectile[type] = findSprite(renderer, name, "a dot");
        }
    }
    for (uint32_t type = 0; type < definitions->entityTypeCount; type++) {
        const char* name = definitions->entityTypes[type].sprite;
        if (name[0] == '\0') {
            continue;
        }
        renderer->spriteOfType[type] = findSprite(renderer, name, "a placeholder");
    }
    for (uint32_t prop = 0; prop < renderer->props.count; prop++) {
        const char* name = renderer->props.props[prop].sprite;
        renderer->spriteOfProp[prop] = findSprite(renderer, name, "a placeholder");
    }
}

/* Copies the types and starting amounts of the map's fields, in the order of their cells. */
static bool listFields(Renderer* renderer, const GameMap* map) {
    renderer->mapWidth = map->width;
    renderer->fieldCount = map->fieldCount;
    size_t count = map->fieldCount > 0 ? map->fieldCount : 1;
    renderer->fieldCells = malloc(sizeof(uint32_t) * count);
    renderer->fieldTypes = malloc(count);
    renderer->fieldStarts = malloc(sizeof(uint16_t) * count);
    if (renderer->fieldCells == NULL || renderer->fieldTypes == NULL ||
        renderer->fieldStarts == NULL) {
        /* No field is drawn from arrays that are missing. */
        renderer->fieldCount = 0;
        return false;
    }
    for (uint32_t field = 0; field < map->fieldCount; field++) {
        uint32_t cell = map->fieldCells[field];
        renderer->fieldCells[field] = cell;
        renderer->fieldTypes[field] = map->resourceTypes[cell];
        renderer->fieldStarts[field] = map->resourceAmounts[cell];
    }
    return true;
}

/*
 * Loads the fonts of the game and uploads the mask of their glyphs, which
 * marks no part for the owner's colour. A single transparent pixel serves,
 * because the sampler clamps every coordinate to it.
 */
static bool loadFonts(Renderer* renderer, const GameDefinitions* definitions,
                      const char* gameFolder) {
    char error[PATH_CAPACITY];
    renderer->fonts = fontsLoad(definitions->fonts, gameFolder, error, sizeof error);
    if (renderer->fonts == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    if (!fontsAvailable(renderer->fonts)) {
        fprintf(stderr, "phantom: the game names no fonts, so no text is drawn\n");
    }
    uint8_t nothing[4] = {0, 0, 0, 0};
    GraphicsImage mask = {nothing, 1, 1};
    renderer->fontMask = graphicsCreateTexture(renderer->platform, &mask);
    return renderer->fontMask != NULL;
}

/* Finds the decal that every entity type's projectile leaves, warning about those the set lacks. */
static void matchCraters(Renderer* renderer, const GameDefinitions* definitions) {
    for (uint32_t type = 0; type < DEFINITIONS_MAX_ENTITY_TYPES; type++) {
        renderer->craterOfType[type] = -1;
    }
    for (uint32_t type = 0; type < definitions->entityTypeCount; type++) {
        const ProjectileDefinition* projectile = &definitions->entityTypes[type].weapon.projectile;
        const char* name = projectile->crater;
        renderer->craterSplash[type] = projectile->splashRadius;
        if (name[0] == '\0') {
            continue;
        }
        for (uint32_t decal = 0; decal < renderer->decalCount; decal++) {
            if (strcmp(renderer->decals[decal].name, name) == 0) {
                renderer->craterOfType[type] = (int32_t)decal;
            }
        }
        if (renderer->craterOfType[type] < 0) {
            fprintf(stderr, "phantom: the terrain set has no decal %s, so no crater is laid\n",
                    name);
        }
    }
}

Renderer* rendererCreate(Platform* platform, const GameDefinitions* definitions,
                         const ViewDefinition* view, const GameMap* map,
                         const TerrainSet* terrainSet, const char* gameFolder) {
    Renderer* renderer = calloc(1, sizeof *renderer);
    if (renderer == NULL) {
        return NULL;
    }
    renderer->platform = platform;
    /* An entity, a ghost of an enemy building or a prop may be drawn in each place. */
    renderer->drawn = malloc(sizeof(DrawnEntity) * (2 * WORLD_MAX_ENTITIES + MAP_MAX_PROPS));
    renderer->ghosts = malloc(sizeof(EntityView) * WORLD_MAX_ENTITIES);
    renderer->viewOfSlot = malloc(sizeof(int32_t) * WORLD_MAX_ENTITIES);
    bool ready = renderer->drawn != NULL && renderer->ghosts != NULL &&
                 renderer->viewOfSlot != NULL &&
                 spriteBatchCreate(&renderer->batch, QUAD_CAPACITY) && listFields(renderer, map) &&
                 uploadAtlas(renderer) && uploadTerrain(renderer, map, terrainSet, gameFolder) &&
                 spriteSheetLoad(&renderer->sheet, platform, gameFolder, view) &&
                 loadFonts(renderer, definitions, gameFolder) &&
                 loadDecals(renderer, terrainSet, gameFolder) && loadProps(renderer, gameFolder);
    if (ready) {
        matchSprites(renderer, definitions);
        matchCraters(renderer, definitions);
    }
    if (!ready) {
        fprintf(stderr, "phantom: the renderer could not be created\n");
        rendererDestroy(renderer);
        return NULL;
    }
    return renderer;
}

void rendererDestroy(Renderer* renderer) {
    spriteSheetRelease(&renderer->sheet, renderer->platform);
    graphicsDestroyTerrain(renderer->platform, renderer->terrain);
    graphicsDestroyTexture(renderer->platform, renderer->atlasColors);
    graphicsDestroyTexture(renderer->platform, renderer->atlasMasks);
    graphicsDestroyTexture(renderer->platform, renderer->fontAtlas);
    graphicsDestroyTexture(renderer->platform, renderer->fontMask);
    for (uint32_t decal = 0; decal < renderer->decalCount; decal++) {
        graphicsDestroyTexture(renderer->platform, renderer->decalTextures[decal]);
    }
    fontsDestroy(renderer->fonts);
    spriteBatchDestroy(&renderer->batch);
    free(renderer->drawn);
    free(renderer->minimapGround);
    free(renderer->minimapImage.pixels);
    graphicsDestroyTexture(renderer->platform, renderer->minimapTexture);
    free(renderer->ghosts);
    free(renderer->viewOfSlot);
    free(renderer->fieldCells);
    free(renderer->fieldTypes);
    free(renderer->fieldStarts);
    free(renderer);
}

/* Uploads the corner heights of a region of cells, converted to the floats of the mesh. */
static bool refreshHeights(Renderer* renderer, const GameMap* map, GraphicsCellRegion cells) {
    size_t columns = (size_t)cells.width + 1;
    size_t rows = (size_t)cells.height + 1;
    float* heights = malloc(sizeof(float) * columns * rows);
    if (heights == NULL) {
        return false;
    }
    for (size_t row = 0; row < rows; row++) {
        const Fixed* source =
            map->cornerHeights + (cells.bottom + row) * ((size_t)map->width + 1) + cells.left;
        for (size_t column = 0; column < columns; column++) {
            heights[row * columns + column] = fixedToFloat(source[column]);
        }
    }
    bool refreshed =
        graphicsUpdateTerrainHeights(renderer->platform, renderer->terrain, heights, cells);
    free(heights);
    return refreshed;
}

bool rendererRefreshTerrain(Renderer* renderer, const GameMap* map, GraphicsCellRegion cells) {
    if (!refreshHeights(renderer, map, cells)) {
        return false;
    }
    free(renderer->fieldCells);
    free(renderer->fieldTypes);
    free(renderer->fieldStarts);
    return listFields(renderer, map) && map->weights != NULL &&
           graphicsUpdateTerrainWeights(renderer->platform, renderer->terrain, map->weights, cells);
}

const Fonts* rendererFonts(const Renderer* renderer) {
    return renderer->fonts;
}

static Color playerColor(const GameMap* map, uint8_t player) {
    const MapPlayer* slot = &map->players[player < map->playerCount ? player : 0];
    return (Color){slot->red, slot->green, slot->blue, 255};
}

/*
 * Finds the entity in the previous snapshot. Both snapshots list their
 * entities in the order of their index, so a cursor that only moves
 * forward finds every entity in one pass over both lists.
 */
static const EntityView* findPrevious(const WorldSnapshot* previous, uint32_t* cursor,
                                      Handle entity) {
    uint32_t index = handleIndex(entity);
    while (*cursor < previous->entityCount &&
           handleIndex(previous->entities[*cursor].entity) < index) {
        (*cursor)++;
    }
    if (*cursor < previous->entityCount &&
        handleEquals(previous->entities[*cursor].entity, entity)) {
        return &previous->entities[*cursor];
    }
    return NULL;
}

float renderGroundHeight(const void* map, float x, float y) {
    const GameMap* ground = map;
    Fixed height =
        terrainHeightAt(ground->cornerHeights, ground->width, ground->height,
                        (Fixed)lroundf(x * (float)FIXED_ONE), (Fixed)lroundf(y * (float)FIXED_ONE));
    return fixedToFloat(height);
}

/* Returns where a point on the ground of the frame's map appears on the screen. */
static ScreenPoint groundPoint(const Renderer* renderer, const Camera* camera, float x, float y) {
    float z = renderer->ground != NULL ? renderGroundHeight(renderer->ground, x, y) : 0.0F;
    return cameraToScreen(camera, x, y, z);
}

/* Projects the corners of a rectangle on the ground, given by its centre and two half axes. */
static void projectRectangle(const Renderer* renderer, const Camera* camera, float x, float y,
                             float alongX, float alongY, float acrossX, float acrossY,
                             ScreenPoint corners[4]) {
    corners[0] = groundPoint(renderer, camera, x + alongX + acrossX, y + alongY + acrossY);
    corners[1] = groundPoint(renderer, camera, x + alongX - acrossX, y + alongY - acrossY);
    corners[2] = groundPoint(renderer, camera, x - alongX - acrossX, y - alongY - acrossY);
    corners[3] = groundPoint(renderer, camera, x - alongX + acrossX, y - alongY + acrossY);
}

/* Returns the point on a whole pixel of the drawable, so sprites stay sharp. */
static ScreenPoint onWholePixel(const Renderer* renderer, ScreenPoint point) {
    float density = renderer->density;
    return (ScreenPoint){roundf(point.x * density) / density, roundf(point.y * density) / density};
}

/* Returns the anchor of an entity's sprite: its position, on a whole pixel of the drawable. */
static ScreenPoint spriteAnchor(const Renderer* renderer, const DrawnEntity* entity) {
    return onWholePixel(renderer, entity->centre);
}

/* Sets the enclosing rectangle from the selection bounds of the sprite's facing. */
static void encloseSprite(const Renderer* renderer, DrawnEntity* entity) {
    const SpriteIndex* index = &renderer->sheet.index;
    const Sprite* sprite = &index->sprites[entity->sprite];
    uint32_t facing = spriteFacingIndex(entity->facingAngle, sprite->facingCount);
    const SpriteBounds* box = &index->bounds[sprite->firstBounds + facing];
    ScreenPoint anchor = spriteAnchor(renderer, entity);
    float scale = renderer->spriteScale * entity->scale;
    entity->left = anchor.x + (float)box->left * scale;
    entity->right = anchor.x + (float)box->right * scale;
    entity->top = anchor.y + (float)box->top * scale;
    entity->bottom = anchor.y + (float)box->bottom * scale;
}

/*
 * Sets the enclosing rectangle: the selection bounds of a sprite, the
 * footprint of a building, or a square around a unit.
 */
static void encloseEntity(const Renderer* renderer, const Camera* camera, DrawnEntity* entity) {
    if (entity->sprite >= 0) {
        encloseSprite(renderer, entity);
        return;
    }
    if (entity->type != NULL && (entity->type->components & COMPONENT_BUILDING)) {
        ScreenPoint corners[4];
        projectRectangle(renderer, camera, entity->x, entity->y,
                         (float)entity->type->building.width / 2.0F, 0.0F, 0.0F,
                         (float)entity->type->building.height / 2.0F, corners);
        entity->left = entity->right = corners[0].x;
        entity->top = entity->bottom = corners[0].y;
        for (int corner = 1; corner < 4; corner++) {
            entity->left = fminf(entity->left, corners[corner].x);
            entity->right = fmaxf(entity->right, corners[corner].x);
            entity->top = fminf(entity->top, corners[corner].y);
            entity->bottom = fmaxf(entity->bottom, corners[corner].y);
        }
        return;
    }
    /* Every drawn entity has either a prop or a type. */
    Fixed radius = entity->prop != NULL ? entity->prop->radius
                                        : (entity->type != NULL ? entity->type->radius : 0);
    float extent = fixedToFloat(radius) * entity->scale * camera->pixelsPerCell + 3.0F;
    entity->left = entity->centre.x - extent;
    entity->right = entity->centre.x + extent;
    entity->top = entity->centre.y - extent;
    entity->bottom = entity->centre.y + extent;
}

/* Turns from one angle toward the next by the blend, the short way round. */
static Angle blendAngle(Angle before, Angle after, float blend) {
    int32_t turn = angleDifference(before, after);
    return (Angle)((int32_t)before + (int32_t)lroundf((float)turn * blend));
}

static DrawnEntity placeEntity(const Renderer* renderer, const Camera* camera,
                               const RenderScene* scene, const EntityView* before,
                               const EntityView* after) {
    float x = fixedToFloat(after->position.x);
    float y = fixedToFloat(after->position.y);
    float z = fixedToFloat(after->position.z);
    Angle facing = after->facing;
    Angle turret = after->turretFacing;
    if (before != NULL) {
        float blend = scene->blend;
        x = fixedToFloat(before->position.x) + (x - fixedToFloat(before->position.x)) * blend;
        y = fixedToFloat(before->position.y) + (y - fixedToFloat(before->position.y)) * blend;
        facing = blendAngle(before->facing, after->facing, blend);
        turret = blendAngle(before->turretFacing, after->turretFacing, blend);
    }
    DrawnEntity entity = {
        .view = after,
        .type = &scene->definitions->entityTypes[after->entityType],
        .scale = 1.0F,
        .order = handleIndex(after->entity),
        .sprite = renderer->spriteOfType[after->entityType],
        .x = x,
        .y = y,
        .facing = angleToRadians(facing),
        .facingAngle = facing,
        .turretAngle = turret,
        .centre = cameraToScreen(camera, x, y, z),
        .depth = cameraToScreen(camera, x, y, 0.0F).y,
    };
    encloseEntity(renderer, camera, &entity);
    return entity;
}

/* Orders entities from the back of the view to the front, and by index where depths are equal. */
static int compareDepth(const void* first, const void* second) {
    const DrawnEntity* a = first;
    const DrawnEntity* b = second;
    if (a->depth != b->depth) {
        return a->depth < b->depth ? -1 : 1;
    }
    return a->order < b->order ? -1 : (a->order > b->order ? 1 : 0);
}

/* Places the map's props, skipping kinds that the game does not define. */
static void placeProps(Renderer* renderer, const Camera* camera, const GameMap* map) {
    int32_t propOfKind[MAP_MAX_LOOK_KINDS];
    for (uint32_t kind = 0; kind < map->propKindCount; kind++) {
        propOfKind[kind] = propSetFind(&renderer->props, map->propKinds[kind]);
    }
    for (uint32_t number = 0; number < map->propCount; number++) {
        const MapLook* look = &map->props[number];
        int32_t prop = look->kind < map->propKindCount ? propOfKind[look->kind] : -1;
        if (prop < 0) {
            continue;
        }
        float x = fixedToFloat(look->x);
        float y = fixedToFloat(look->y);
        DrawnEntity entity = {
            .prop = &renderer->props.props[prop],
            .scale = fixedToFloat(look->scale),
            .order = WORLD_MAX_ENTITIES + number,
            .sprite = renderer->spriteOfProp[prop],
            .x = x,
            .y = y,
            .facing = angleToRadians(look->angle),
            .facingAngle = look->angle,
            .turretAngle = look->angle,
            .centre = groundPoint(renderer, camera, x, y),
            .depth = cameraToScreen(camera, x, y, 0.0F).y,
        };
        encloseEntity(renderer, camera, &entity);
        renderer->drawn[renderer->drawnCount++] = entity;
    }
}

/* Tells whether the local player sees the entity: its own always, others only in sight. */
static bool seesEntity(const RenderScene* scene, const EntityView* view) {
    if (scene->visibility == NULL || view->owner == scene->overlay->localPlayer) {
        return true;
    }
    const EntityDefinition* type = &scene->definitions->entityTypes[view->entityType];
    return visibilitySeesEntity(scene->visibility, type, view->position);
}

/*
 * Remembers the enemy buildings in sight as they are, and forgets the ones
 * whose place is in sight again without them, so the picture shows what
 * the player last saw of the rest.
 */
static void rememberBuildings(Renderer* renderer, const RenderScene* scene) {
    const WorldSnapshot* current = scene->current;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        renderer->viewOfSlot[index] = -1;
    }
    for (uint32_t number = 0; number < current->entityCount; number++) {
        renderer->viewOfSlot[handleIndex(current->entities[number].entity)] = (int32_t)number;
    }
    uint32_t kept = 0;
    for (uint32_t number = 0; number < renderer->ghostCount; number++) {
        EntityView ghost = renderer->ghosts[number];
        int32_t place = renderer->viewOfSlot[handleIndex(ghost.entity)];
        const EntityView* live = place >= 0 ? &current->entities[place] : NULL;
        bool sameEntity = live != NULL && handleEquals(live->entity, ghost.entity);
        const EntityDefinition* type = &scene->definitions->entityTypes[ghost.entityType];
        if ((sameEntity && seesEntity(scene, live)) ||
            visibilitySeesEntity(scene->visibility, type, ghost.position)) {
            continue;
        }
        renderer->ghosts[kept++] = ghost;
    }
    renderer->ghostCount = kept;
    for (uint32_t number = 0; number < current->entityCount; number++) {
        const EntityView* view = &current->entities[number];
        const EntityDefinition* type = &scene->definitions->entityTypes[view->entityType];
        if (view->owner != scene->overlay->localPlayer && (type->components & COMPONENT_BUILDING) &&
            seesEntity(scene, view) && renderer->ghostCount < WORLD_MAX_ENTITIES) {
            renderer->ghosts[renderer->ghostCount++] = *view;
        }
    }
}

/* Places the remembered enemy buildings that are out of sight, where they were last seen. */
static void placeGhosts(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    for (uint32_t number = 0; number < renderer->ghostCount; number++) {
        const EntityView* ghost = &renderer->ghosts[number];
        /* A building in sight now is drawn from the snapshot and is no ghost. */
        if (visibilitySeesEntity(scene->visibility,
                                 &scene->definitions->entityTypes[ghost->entityType],
                                 ghost->position)) {
            continue;
        }
        DrawnEntity entity = placeEntity(renderer, camera, scene, NULL, ghost);
        entity.ghost = true;
        renderer->drawn[renderer->drawnCount++] = entity;
    }
}

static void placeEntities(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    uint32_t cursor = 0;
    renderer->drawnCount = 0;
    if (scene->visibility != NULL) {
        rememberBuildings(renderer, scene);
    } else {
        renderer->ghostCount = 0;
    }
    for (uint32_t index = 0; index < scene->current->entityCount; index++) {
        const EntityView* after = &scene->current->entities[index];
        if (!seesEntity(scene, after)) {
            continue;
        }
        const EntityView* before = findPrevious(scene->previous, &cursor, after->entity);
        renderer->drawn[renderer->drawnCount++] =
            placeEntity(renderer, camera, scene, before, after);
    }
    if (scene->visibility != NULL) {
        placeGhosts(renderer, camera, scene);
    }
    placeProps(renderer, camera, scene->map);
    qsort(renderer->drawn, renderer->drawnCount, sizeof(DrawnEntity), compareDepth);
}

/* A building is its footprint with a dark edge, a darker ring and a bright middle. */
static void drawBuilding(Renderer* renderer, const Camera* camera, const DrawnEntity* entity,
                         Color owner) {
    const Atlas* atlas = &renderer->atlas;
    float halfWidth = (float)entity->type->building.width / 2.0F;
    float halfHeight = (float)entity->type->building.height / 2.0F;
    float edge = 2.0F / camera->pixelsPerCell;
    ScreenPoint corners[4];
    projectRectangle(renderer, camera, entity->x, entity->y, halfWidth, 0.0F, 0.0F, halfHeight,
                     corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->plain, OUTLINE, WHITE);
    projectRectangle(renderer, camera, entity->x, entity->y, halfWidth - edge, 0.0F, 0.0F,
                     halfHeight - edge, corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->owned, DARKER, owner);
    projectRectangle(renderer, camera, entity->x, entity->y, halfWidth / 2.0F, 0.0F, 0.0F,
                     halfHeight / 2.0F, corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->owned, WHITE, owner);
}

/* Infantry is a disc with a mark that points the way it faces. */
static void drawInfantry(Renderer* renderer, const Camera* camera, const DrawnEntity* entity,
                         Color owner) {
    float radius = fixedToFloat(entity->type->radius) * camera->pixelsPerCell + 1.5F;
    spriteBatchAddRectangle(&renderer->batch, entity->centre.x - radius, entity->centre.y - radius,
                            2.0F * radius, 2.0F * radius, renderer->atlas.disc, WHITE, owner);
    /* The facing is a direction on the ground, so the mark follows its projection. */
    ScreenPoint ahead = cameraToScreen(camera, entity->x + cosf(entity->facing),
                                       entity->y + sinf(entity->facing), 0.0F);
    ScreenPoint ground = groundPoint(renderer, camera, entity->x, entity->y);
    float directionX = ahead.x - ground.x;
    float directionY = ahead.y - ground.y;
    float length = sqrtf(directionX * directionX + directionY * directionY);
    float reach = radius + 1.5F;
    ScreenPoint tip = {entity->centre.x + directionX / length * reach,
                       entity->centre.y + directionY / length * reach};
    spriteBatchAddLine(&renderer->batch, entity->centre, tip, 2.5F, renderer->atlas.plain,
                       FACING_MARK);
}

/* A vehicle is a long body on the ground with a light wedge at its front. */
static void drawVehicle(Renderer* renderer, const Camera* camera, const DrawnEntity* entity,
                        Color owner) {
    const Atlas* atlas = &renderer->atlas;
    float radius = fixedToFloat(entity->type->radius);
    float forwardX = cosf(entity->facing);
    float forwardY = sinf(entity->facing);
    float length = radius * 1.15F;
    float width = radius * 0.8F;
    float edge = 1.5F / camera->pixelsPerCell;
    ScreenPoint corners[4];
    projectRectangle(renderer, camera, entity->x, entity->y, forwardX * (length + edge),
                     forwardY * (length + edge), -forwardY * (width + edge),
                     forwardX * (width + edge), corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->plain, OUTLINE, WHITE);
    projectRectangle(renderer, camera, entity->x, entity->y, forwardX * length, forwardY * length,
                     -forwardY * width, forwardX * width, corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->owned, WHITE, owner);
    float nose = length + 4.0F / camera->pixelsPerCell;
    float wing = width * 0.7F;
    ScreenPoint wedge[4] = {
        groundPoint(renderer, camera, entity->x + forwardX * nose, entity->y + forwardY * nose),
        groundPoint(renderer, camera, entity->x - forwardY * wing, entity->y + forwardX * wing),
        groundPoint(renderer, camera, entity->x + forwardY * wing, entity->y - forwardX * wing),
    };
    wedge[3] = wedge[2];
    spriteBatchAddQuad(&renderer->batch, wedge, atlas->plain, FACING_MARK, WHITE);
}

static void usePlaceholderAtlas(Renderer* renderer) {
    spriteBatchUseTextures(&renderer->batch, renderer->atlasColors, renderer->atlasMasks);
}

/*
 * Picks the animation that a part plays: the one named "move" while the
 * entity moves, the one named "idle" otherwise, and the first one when the
 * part has neither.
 */
static const SpriteAnimation* pickAnimation(const SpriteIndex* index, const SpritePart* part,
                                            bool moving) {
    const SpriteAnimation* first = &index->animations[part->firstAnimation];
    const SpriteAnimation* idle = first;
    for (uint32_t number = 0; number < part->animationCount; number++) {
        if (moving && strcmp(first[number].name, "move") == 0) {
            return &first[number];
        }
        if (strcmp(first[number].name, "idle") == 0) {
            idle = &first[number];
        }
    }
    return idle;
}

/*
 * Returns the frame that an animation shows now. Every entity starts at
 * another frame, so that a group does not march in step.
 */
static uint32_t animationFrame(const SpriteAnimation* animation, const RenderScene* scene,
                               const DrawnEntity* entity) {
    if (animation->frameCount == 1 || animation->framesPerSecond == 0) {
        return 0;
    }
    float ticks = (float)scene->current->tick - 1.0F + scene->blend;
    float seconds = ticks / (float)scene->definitions->ticksPerSecond;
    uint32_t frame = (uint32_t)(seconds * (float)animation->framesPerSecond) + entity->order;
    return frame % animation->frameCount;
}

/* Returns the image of an animation's frame in the facing closest to the angle, or its shadow. */
static const SpriteImage* frameImage(const SpriteIndex* index, const Sprite* sprite,
                                     const SpriteAnimation* animation, Angle angle, uint32_t frame,
                                     bool shadow) {
    uint32_t facing = spriteFacingIndex(angle, sprite->facingCount);
    uint32_t first = shadow ? animation->firstShadow : animation->firstImage;
    return &index->images[first + facing * animation->frameCount + frame];
}

/*
 * Adds a quad that shows an image of the sprite sheet with its anchor on
 * the given point, at the given screen size of one pixel of the index.
 */
static void addScaledImage(Renderer* renderer, const SpriteImage* image, ScreenPoint anchor,
                           float scale, Color tint, Color owner) {
    if (image->width == 0 || image->height == 0) {
        return;
    }
    const SpriteSheet* sheet = &renderer->sheet;
    spriteBatchUseTextures(&renderer->batch, sheet->colors[renderer->level][image->page],
                           sheet->masks[renderer->level][image->page]);
    float pageWidth = (float)sheet->index.pageWidths[image->page];
    float pageHeight = (float)sheet->index.pageHeights[image->page];
    AtlasRegion region = {
        (float)image->x / pageWidth,
        (float)image->y / pageHeight,
        (float)(image->x + image->width) / pageWidth,
        (float)(image->y + image->height) / pageHeight,
    };
    spriteBatchAddRectangle(&renderer->batch, anchor.x - (float)image->anchorX * scale,
                            anchor.y - (float)image->anchorY * scale, (float)image->width * scale,
                            (float)image->height * scale, region, tint, owner);
}

/* Tells whether a drawn entity moves; a prop never does. */
static bool isMoving(const DrawnEntity* entity) {
    return entity->view != NULL && entity->view->moving;
}

/* The shadow belongs to the first part, which is rendered with the whole model casting it. */
static void drawSpriteShadow(Renderer* renderer, const RenderScene* scene,
                             const DrawnEntity* entity) {
    const SpriteIndex* index = &renderer->sheet.index;
    const Sprite* sprite = &index->sprites[entity->sprite];
    const SpritePart* base = &index->parts[sprite->firstPart];
    const SpriteAnimation* animation = pickAnimation(index, base, isMoving(entity));
    if (animation->hasShadows) {
        uint32_t frame = animationFrame(animation, scene, entity);
        addScaledImage(
            renderer, frameImage(index, sprite, animation, entity->facingAngle, frame, true),
            spriteAnchor(renderer, entity), renderer->spriteScale * entity->scale, WHITE, WHITE);
    }
}

/*
 * Draws the parts in their order, each turning part by the turret's angle.
 * A building that has stopped for the lack of power is drawn darker.
 */
static void drawSprite(Renderer* renderer, const RenderScene* scene, const DrawnEntity* entity) {
    const SpriteIndex* index = &renderer->sheet.index;
    const Sprite* sprite = &index->sprites[entity->sprite];
    /* A prop belongs to no player, so its sprite keeps its own colours. */
    Color owner = entity->view != NULL ? playerColor(scene->map, entity->view->owner) : WHITE;
    Color tint = entity->view != NULL && entity->view->unpowered ? UNPOWERED_TINT : WHITE;
    ScreenPoint anchor = spriteAnchor(renderer, entity);
    for (uint32_t number = 0; number < sprite->partCount; number++) {
        const SpritePart* part = &index->parts[sprite->firstPart + number];
        const SpriteAnimation* animation = pickAnimation(index, part, isMoving(entity));
        Angle angle = part->turns ? entity->turretAngle : entity->facingAngle;
        uint32_t frame = animationFrame(animation, scene, entity);
        addScaledImage(renderer, frameImage(index, sprite, animation, angle, frame, false), anchor,
                       renderer->spriteScale * entity->scale, tint, owner);
    }
}

/* A prop without its sprite is a grey disc of its radius. */
static void drawPropPlaceholder(Renderer* renderer, const Camera* camera,
                                const DrawnEntity* entity) {
    float radius = fixedToFloat(entity->prop->radius) * entity->scale * camera->pixelsPerCell;
    spriteBatchAddRectangle(&renderer->batch, entity->centre.x - radius, entity->centre.y - radius,
                            2.0F * radius, 2.0F * radius, renderer->atlas.disc, PROP_PLACEHOLDER,
                            WHITE);
}

static void drawBody(Renderer* renderer, const Camera* camera, const RenderScene* scene,
                     const DrawnEntity* entity) {
    if (entity->sprite >= 0) {
        drawSprite(renderer, scene, entity);
        return;
    }
    usePlaceholderAtlas(renderer);
    if (entity->prop != NULL) {
        drawPropPlaceholder(renderer, camera, entity);
        return;
    }
    Color owner = playerColor(scene->map, entity->view->owner);
    if (entity->type->placeholder == PLACEHOLDER_BLOCK) {
        drawBuilding(renderer, camera, entity, owner);
    } else if (entity->type->placeholder == PLACEHOLDER_DISC) {
        drawInfantry(renderer, camera, entity, owner);
    } else {
        drawVehicle(renderer, camera, entity, owner);
    }
}

static void drawShot(Renderer* renderer, const Camera* camera, const RenderScene* scene,
                     const DrawnEntity* entity) {
    const EntityView* view = entity->view;
    /* A weapon with a projectile draws the projectile instead of a line to its target. */
    if (view == NULL || entity->ghost || entity->type->weapon.projectile.used ||
        view->lastShotTick == 0 || scene->current->tick - view->lastShotTick >= SHOT_TICKS) {
        return;
    }
    ScreenPoint hit = cameraToScreen(camera, fixedToFloat(view->shotAt.x),
                                     fixedToFloat(view->shotAt.y), fixedToFloat(view->shotAt.z));
    spriteBatchAddLine(&renderer->batch, entity->centre, hit, 1.5F, renderer->atlas.plain, SHOT);
    spriteBatchAddRectangle(&renderer->batch, hit.x - 3.0F, hit.y - 3.0F, 6.0F, 6.0F,
                            renderer->atlas.dot, SHOT, WHITE);
}

static void cellsInView(const Camera* camera, const GameMap* map, uint32_t* left, uint32_t* bottom,
                        uint32_t* right, uint32_t* top);

/* Returns the fog over a cell: none in sight, dim where seen before and black elsewhere. */
static Color fogOfCell(const VisibilityView* view, int32_t x, int32_t y) {
    x = x < 0 ? 0 : (x >= (int32_t)view->width ? (int32_t)view->width - 1 : x);
    y = y < 0 ? 0 : (y >= (int32_t)view->height ? (int32_t)view->height - 1 : y);
    uint8_t bits = view->cells[(size_t)y * view->width + (size_t)x];
    if (bits & (VISIBILITY_SEEN | VISIBILITY_REVEALED)) {
        return FOG_NONE;
    }
    return (bits & VISIBILITY_EXPLORED) ? FOG_EXPLORED : FOG_UNEXPLORED;
}

/* Returns where the middle of a cell lies along one axis, held to the map's edges. */
static float cellMiddle(int32_t cell, uint32_t length) {
    return fminf(fmaxf((float)cell + 0.5F, 0.0F), (float)length);
}

/*
 * Covers the cells in view that the local player does not see: black where
 * the player has never looked, and dimmed where the player saw before, so
 * the ground and the remembered buildings show through. The quads join the
 * middles of four neighbouring cells, each corner with the fog of its cell,
 * so the graphics card blends the fog over about a cell instead of
 * stepping at the cells' edges. The quads along the map's edges reach out
 * to the edge with the fog of the cells there.
 */
static void drawFog(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    const VisibilityView* view = scene->visibility;
    if (view == NULL) {
        return;
    }
    uint32_t left = 0;
    uint32_t bottom = 0;
    uint32_t right = 0;
    uint32_t top = 0;
    cellsInView(camera, scene->map, &left, &bottom, &right, &top);
    for (int32_t y = (int32_t)bottom - 1; y <= (int32_t)top; y++) {
        for (int32_t x = (int32_t)left - 1; x <= (int32_t)right; x++) {
            /* North-west, north-east, south-east and south-west, as a quad's corners go. */
            Color tints[4] = {
                fogOfCell(view, x, y + 1),
                fogOfCell(view, x + 1, y + 1),
                fogOfCell(view, x + 1, y),
                fogOfCell(view, x, y),
            };
            if (tints[0].alpha == 0 && tints[1].alpha == 0 && tints[2].alpha == 0 &&
                tints[3].alpha == 0) {
                continue;
            }
            float west = cellMiddle(x, view->width);
            float east = cellMiddle(x + 1, view->width);
            float south = cellMiddle(y, view->height);
            float north = cellMiddle(y + 1, view->height);
            ScreenPoint corners[4] = {
                groundPoint(renderer, camera, west, north),
                groundPoint(renderer, camera, east, north),
                groundPoint(renderer, camera, east, south),
                groundPoint(renderer, camera, west, south),
            };
            spriteBatchAddShadedQuad(&renderer->batch, corners, renderer->atlas.plain, tints,
                                     WHITE);
        }
    }
}

/*
 * Draws a projectile from its sprite, in the facing nearest its heading:
 * the shadow of the first part on the ground beneath it, when the sprite
 * has one, and every part at its place in the air.
 */
static void drawProjectileSprite(Renderer* renderer, int32_t spriteNumber, ScreenPoint place,
                                 ScreenPoint ground, Angle heading, Color owner) {
    const SpriteIndex* index = &renderer->sheet.index;
    const Sprite* sprite = &index->sprites[spriteNumber];
    const SpritePart* base = &index->parts[sprite->firstPart];
    const SpriteAnimation* shadowed = pickAnimation(index, base, false);
    if (shadowed->hasShadows) {
        addScaledImage(renderer, frameImage(index, sprite, shadowed, heading, 0, true),
                       onWholePixel(renderer, ground), renderer->spriteScale, WHITE, WHITE);
    }
    for (uint32_t number = 0; number < sprite->partCount; number++) {
        const SpritePart* part = &index->parts[sprite->firstPart + number];
        const SpriteAnimation* animation = pickAnimation(index, part, false);
        addScaledImage(renderer, frameImage(index, sprite, animation, heading, 0, false),
                       onWholePixel(renderer, place), renderer->spriteScale, WHITE, owner);
    }
    usePlaceholderAtlas(renderer);
}

/* Returns where a projectile stood in the previous snapshot, by its serial number, if it did. */
static const ProjectileView* previousProjectile(const WorldSnapshot* previous, uint32_t* cursor,
                                                uint32_t serial) {
    while (*cursor < previous->projectileCount && previous->projectiles[*cursor].serial < serial) {
        (*cursor)++;
    }
    if (*cursor < previous->projectileCount && previous->projectiles[*cursor].serial == serial) {
        return &previous->projectiles[*cursor];
    }
    return NULL;
}

/*
 * Draws every projectile in flight as a bright dot with a short trail back
 * to where it was a tick before, blended between the snapshots, and a
 * flash where a projectile landed in the last tick.
 */
static void drawProjectiles(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    const WorldSnapshot* current = scene->current;
    uint32_t cursor = 0;
    for (uint32_t number = 0; number < current->projectileCount; number++) {
        const ProjectileView* after = &current->projectiles[number];
        const ProjectileView* before = previousProjectile(scene->previous, &cursor, after->serial);
        if (after->owner != scene->overlay->localPlayer &&
            !visibilitySeenAt(scene->visibility, after->position.x, after->position.y)) {
            continue;
        }
        float x = fixedToFloat(after->position.x);
        float y = fixedToFloat(after->position.y);
        float z = fixedToFloat(after->position.z);
        ScreenPoint tail = cameraToScreen(camera, x, y, z);
        if (before != NULL) {
            float fromX = fixedToFloat(before->position.x);
            float fromY = fixedToFloat(before->position.y);
            float fromZ = fixedToFloat(before->position.z);
            tail = cameraToScreen(camera, fromX, fromY, fromZ);
            x = fromX + (x - fromX) * scene->blend;
            y = fromY + (y - fromY) * scene->blend;
            z = fromZ + (z - fromZ) * scene->blend;
        }
        ScreenPoint head = cameraToScreen(camera, x, y, z);
        int32_t sprite = after->shooterType < DEFINITIONS_MAX_ENTITY_TYPES
                             ? renderer->spriteOfProjectile[after->shooterType]
                             : -1;
        if (sprite >= 0) {
            Angle heading = before != NULL ? angleOfVector(after->position.x - before->position.x,
                                                           after->position.y - before->position.y)
                                           : 0;
            ScreenPoint ground = cameraToScreen(camera, x, y, renderGroundHeight(scene->map, x, y));
            Color owner = playerColor(scene->map, after->owner);
            drawProjectileSprite(renderer, sprite, head, ground, heading, owner);
            continue;
        }
        spriteBatchAddLine(&renderer->batch, tail, head, 2.0F, renderer->atlas.plain,
                           PROJECTILE_TRAIL);
        spriteBatchAddRectangle(&renderer->batch, head.x - 3.0F, head.y - 3.0F, 6.0F, 6.0F,
                                renderer->atlas.dot, PROJECTILE, WHITE);
    }
    for (uint32_t number = 0; number < current->eventCount; number++) {
        const WorldEvent* event = &current->events[number];
        if (event->kind != WORLD_EVENT_IMPACT ||
            !visibilitySeenAt(scene->visibility, event->position.x, event->position.y)) {
            continue;
        }
        float size = 0.6F * camera->pixelsPerCell;
        ScreenPoint place =
            cameraToScreen(camera, fixedToFloat(event->position.x), fixedToFloat(event->position.y),
                           fixedToFloat(event->position.z));
        spriteBatchAddRectangle(&renderer->batch, place.x - size, place.y - size, 2.0F * size,
                                2.0F * size, renderer->atlas.dot, IMPACT, WHITE);
    }
}

/* Draws the border of a rectangle as four thin rectangles. */
static void outlineRectangle(Renderer* renderer, float left, float top, float width, float height,
                             Color color) {
    AtlasRegion plain = renderer->atlas.plain;
    SpriteBatch* batch = &renderer->batch;
    spriteBatchAddRectangle(batch, left, top, width, 1.0F, plain, color, WHITE);
    spriteBatchAddRectangle(batch, left, top + height - 1.0F, width, 1.0F, plain, color, WHITE);
    spriteBatchAddRectangle(batch, left, top + 1.0F, 1.0F, height - 2.0F, plain, color, WHITE);
    spriteBatchAddRectangle(batch, left + width - 1.0F, top + 1.0F, 1.0F, height - 2.0F, plain,
                            color, WHITE);
}

static void drawHealthBar(Renderer* renderer, const DrawnEntity* entity) {
    float fraction =
        fixedToFloat(entity->view->health) / fixedToFloat(entity->type->health.maximum);
    float width = fmaxf(entity->right - entity->left, 16.0F);
    float left = entity->centre.x - width / 2.0F;
    float top = entity->top - 8.0F;
    Color fill = {(uint8_t)(255.0F * fminf(1.0F, 2.0F - 2.0F * fraction)),
                  (uint8_t)(220.0F * fminf(1.0F, 2.0F * fraction)), 60, 255};
    AtlasRegion plain = renderer->atlas.plain;
    spriteBatchAddRectangle(&renderer->batch, left - 1.0F, top - 1.0F, width + 2.0F, 5.0F, plain,
                            HEALTH_BACK, WHITE);
    spriteBatchAddRectangle(&renderer->batch, left, top, width * fraction, 3.0F, plain, fill,
                            WHITE);
}

/* A harvester shows how much it carries in a bar of its resource's colour below its health. */
static void drawCargoBar(Renderer* renderer, const RenderScene* scene, const DrawnEntity* entity) {
    const HarvesterDefinition* harvester = &entity->type->harvester;
    const ResourceType* resource = &scene->definitions->resources[harvester->resource];
    float fraction = (float)entity->view->cargo / (float)harvester->capacity;
    float width = fmaxf(entity->right - entity->left, 16.0F);
    float left = entity->centre.x - width / 2.0F;
    float top = entity->top - 3.0F;
    Color fill = {resource->red, resource->green, resource->blue, 255};
    AtlasRegion plain = renderer->atlas.plain;
    spriteBatchAddRectangle(&renderer->batch, left - 1.0F, top - 1.0F, width + 2.0F, 4.0F, plain,
                            CARGO_BACK, WHITE);
    spriteBatchAddRectangle(&renderer->batch, left, top, width * fraction, 2.0F, plain, fill,
                            WHITE);
}

static bool isSelected(const RenderOverlay* overlay, Handle entity) {
    for (uint32_t index = 0; index < overlay->selectionCount; index++) {
        if (handleEquals(overlay->selection[index], entity)) {
            return true;
        }
    }
    return false;
}

/* Selected entities show a frame and a health bar, and damaged entities always show the bar. */
static void drawMarks(Renderer* renderer, const RenderScene* scene, const DrawnEntity* entity) {
    if (entity->view == NULL || entity->ghost) {
        return;
    }
    bool selected = isSelected(scene->overlay, entity->view->entity);
    if (selected) {
        outlineRectangle(renderer, entity->left - 2.0F, entity->top - 2.0F,
                         entity->right - entity->left + 4.0F, entity->bottom - entity->top + 4.0F,
                         SELECTION);
    }
    bool damaged = entity->view->health < entity->type->health.maximum;
    if ((entity->type->components & COMPONENT_HEALTH) && (selected || damaged)) {
        drawHealthBar(renderer, entity);
    }
    if ((entity->type->components & COMPONENT_HARVESTER) && (selected || entity->view->cargo > 0)) {
        drawCargoBar(renderer, scene, entity);
    }
}

/* A selected factory with a rally point shows a line to it and a dot on it. */
static void drawRallies(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    const WorldSnapshot* snapshot = scene->current;
    for (uint32_t number = 0; number < snapshot->factoryCount; number++) {
        const FactoryView* factory = &snapshot->factories[number];
        if (!factory->hasRally || !isSelected(scene->overlay, factory->entity)) {
            continue;
        }
        for (uint32_t index = 0; index < snapshot->entityCount; index++) {
            const EntityView* entity = &snapshot->entities[index];
            if (!handleEquals(entity->entity, factory->entity)) {
                continue;
            }
            ScreenPoint from = cameraToScreen(camera, fixedToFloat(entity->position.x),
                                              fixedToFloat(entity->position.y), 0.0F);
            ScreenPoint to = cameraToScreen(camera, fixedToFloat(factory->rally.x),
                                            fixedToFloat(factory->rally.y), 0.0F);
            spriteBatchAddLine(&renderer->batch, from, to, 1.5F, renderer->atlas.plain, RALLY);
            spriteBatchAddRectangle(&renderer->batch, to.x - 4.0F, to.y - 4.0F, 8.0F, 8.0F,
                                    renderer->atlas.dot, RALLY, WHITE);
        }
    }
}

/* Draws the footprint of a building being placed, cell by cell, green where it fits. */
static void drawPlacement(Renderer* renderer, const Camera* camera,
                          const RenderPlacement* placement) {
    const float inset = 0.06F;
    for (uint32_t row = 0; row < placement->height; row++) {
        for (uint32_t column = 0; column < placement->width; column++) {
            uint32_t bit = row * placement->width + column;
            bool fits = placement->near && (placement->freeCells >> bit & 1U) != 0;
            float x = (float)(placement->x + (int32_t)column);
            float y = (float)(placement->y + (int32_t)row);
            ScreenPoint corners[4] = {
                groundPoint(renderer, camera, x + inset, y + 1.0F - inset),
                groundPoint(renderer, camera, x + 1.0F - inset, y + 1.0F - inset),
                groundPoint(renderer, camera, x + 1.0F - inset, y + inset),
                groundPoint(renderer, camera, x + inset, y + inset),
            };
            spriteBatchAddQuad(&renderer->batch, corners, renderer->atlas.plain,
                               fits ? PLACEMENT_FITS : PLACEMENT_BLOCKED, WHITE);
        }
    }
}

/* The tints of the terrain classes, by class number; they repeat after the last. */
static const Color CLASS_TINTS[] = {
    {80, 220, 90, 90},   {230, 160, 50, 110}, {220, 50, 50, 120},  {60, 140, 240, 110},
    {200, 80, 220, 110}, {240, 230, 70, 100}, {70, 220, 220, 100}, {240, 240, 240, 90},
};

/* Writes the cells that the view shows, from the ground under its four corners. */
static void cellsInView(const Camera* camera, const GameMap* map, uint32_t* left, uint32_t* bottom,
                        uint32_t* right, uint32_t* top) {
    ScreenPoint corners[4] = {
        {0.0F, 0.0F},
        {camera->viewWidth, 0.0F},
        {0.0F, camera->viewHeight},
        {camera->viewWidth, camera->viewHeight},
    };
    float lowX = INFINITY;
    float lowY = INFINITY;
    float highX = -INFINITY;
    float highY = -INFINITY;
    for (int index = 0; index < 4; index++) {
        float x = 0.0F;
        float y = 0.0F;
        /* Corners beyond the map are wanted too, so the answer of the pick is not needed. */
        (void)cameraPickGround(camera, corners[index], &x, &y);
        lowX = fminf(lowX, x);
        lowY = fminf(lowY, y);
        highX = fmaxf(highX, x);
        highY = fmaxf(highY, y);
    }
    *left = (uint32_t)fmaxf(0.0F, floorf(lowX));
    *bottom = (uint32_t)fmaxf(0.0F, floorf(lowY));
    *right = (uint32_t)fminf((float)map->width - 1.0F, fmaxf(0.0F, floorf(highX)));
    *top = (uint32_t)fminf((float)map->height - 1.0F, fmaxf(0.0F, floorf(highY)));
}

/* Tints every cell in view by its terrain class, when the overlay asks for it. */
static void drawClasses(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    if (!scene->overlay->showClasses) {
        return;
    }
    const GameMap* map = scene->map;
    uint32_t left = 0;
    uint32_t bottom = 0;
    uint32_t right = 0;
    uint32_t top = 0;
    cellsInView(camera, map, &left, &bottom, &right, &top);
    uint32_t tintCount = sizeof CLASS_TINTS / sizeof CLASS_TINTS[0];
    for (uint32_t y = bottom; y <= top; y++) {
        for (uint32_t x = left; x <= right; x++) {
            uint8_t terrainClass = map->terrain[(size_t)y * map->width + x];
            ScreenPoint corners[4] = {
                groundPoint(renderer, camera, (float)x, (float)y + 1.0F),
                groundPoint(renderer, camera, (float)x + 1.0F, (float)y + 1.0F),
                groundPoint(renderer, camera, (float)x + 1.0F, (float)y),
                groundPoint(renderer, camera, (float)x, (float)y),
            };
            spriteBatchAddQuad(&renderer->batch, corners, renderer->atlas.plain,
                               CLASS_TINTS[terrainClass % tintCount], WHITE);
        }
    }
}

/* Returns the decal of the terrain set that a kind of the map names, or -1 when the set lacks it.
 */
static int32_t decalOfKind(const Renderer* renderer, const GameMap* map, uint8_t kind) {
    for (uint32_t decal = 0; kind < map->decalKindCount && decal < renderer->decalCount; decal++) {
        if (strcmp(renderer->decals[decal].name, map->decalKinds[kind]) == 0) {
            return (int32_t)decal;
        }
    }
    return -1;
}

/*
 * Lays one decal on the ground. It is cut into pieces of about a cell, so
 * it follows hills, and each piece shows its part of the texture, which
 * runs along the decal's length from left to right and across its width
 * from top to bottom.
 */
static void drawDecal(Renderer* renderer, const Camera* camera, const TerrainDecal* kind,
                      const MapLook* decal) {
    float scale = fixedToFloat(decal->scale);
    float length = fixedToFloat(kind->length) * scale;
    float width = fixedToFloat(kind->width) * scale;
    float angle = angleToRadians(decal->angle);
    float alongX = cosf(angle);
    float alongY = sinf(angle);
    float x = fixedToFloat(decal->x);
    float y = fixedToFloat(decal->y);
    uint32_t piecesAlong = (uint32_t)fmaxf(1.0F, ceilf(length));
    uint32_t piecesAcross = (uint32_t)fmaxf(1.0F, ceilf(width));
    for (uint32_t across = 0; across < piecesAcross; across++) {
        for (uint32_t along = 0; along < piecesAlong; along++) {
            float first[2] = {(float)along / (float)piecesAlong,
                              (float)across / (float)piecesAcross};
            float last[2] = {(float)(along + 1) / (float)piecesAlong,
                             (float)(across + 1) / (float)piecesAcross};
            /* A texture coordinate (u, v) lies u along the length and v across, from the left side.
             */
            float corners[4][2] = {
                {first[0], first[1]}, {last[0], first[1]}, {last[0], last[1]}, {first[0], last[1]}};
            ScreenPoint screen[4];
            for (int corner = 0; corner < 4; corner++) {
                float forward = (corners[corner][0] - 0.5F) * length;
                float side = (0.5F - corners[corner][1]) * width;
                screen[corner] = groundPoint(renderer, camera, x + alongX * forward - alongY * side,
                                             y + alongY * forward + alongX * side);
            }
            AtlasRegion region = {first[0], first[1], last[0], last[1]};
            spriteBatchAddQuad(&renderer->batch, screen, region, WHITE, WHITE);
        }
    }
}

/*
 * Lays the map's decals on the ground in their order, skipping kinds the
 * terrain set lacks, and then the craters of play from the oldest on.
 */
static void drawDecals(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    const GameMap* map = scene->map;
    for (uint32_t number = 0; number < map->decalCount; number++) {
        const MapLook* decal = &map->decals[number];
        int32_t kind = decalOfKind(renderer, map, decal->kind);
        if (kind < 0) {
            continue;
        }
        spriteBatchUseTextures(&renderer->batch, renderer->decalTextures[kind], renderer->fontMask);
        drawDecal(renderer, camera, &renderer->decals[kind], decal);
    }
    uint32_t oldest = renderer->craterCount < RENDERER_MAX_CRATERS ? 0 : renderer->craterNext;
    for (uint32_t number = 0; number < renderer->craterCount; number++) {
        const MapLook* crater = &renderer->craters[(oldest + number) % RENDERER_MAX_CRATERS];
        spriteBatchUseTextures(&renderer->batch, renderer->decalTextures[crater->kind],
                               renderer->fontMask);
        drawDecal(renderer, camera, &renderer->decals[crater->kind], crater);
    }
}

/*
 * Returns a turn for a crater from its place and tick, so craters do not
 * all lie the same way, yet the same game lays them alike every time.
 */
static Angle craterAngle(const WorldEvent* event, uint32_t tick) {
    uint32_t mixed = (uint32_t)event->position.x * 2654435761U ^
                     (uint32_t)event->position.y * 2246822519U ^ tick * 3266489917U;
    return (Angle)(mixed >> 16);
}

void rendererTakeEvents(Renderer* renderer, const WorldSnapshot* snapshot,
                        const VisibilityView* visibility) {
    for (uint32_t number = 0; number < snapshot->eventCount; number++) {
        const WorldEvent* event = &snapshot->events[number];
        if (event->kind != WORLD_EVENT_IMPACT ||
            event->entityType >= DEFINITIONS_MAX_ENTITY_TYPES ||
            renderer->craterOfType[event->entityType] < 0 ||
            !visibilitySeenAt(visibility, event->position.x, event->position.y)) {
            continue;
        }
        uint32_t kind = (uint32_t)renderer->craterOfType[event->entityType];
        Fixed splash = renderer->craterSplash[event->entityType];
        /* A crater is as wide as the splash, or as its decal for a projectile without one. */
        Fixed scale =
            splash > 0 ? fixedDivide(2 * splash, renderer->decals[kind].width) : FIXED_ONE;
        renderer->craters[renderer->craterNext] = (MapLook){
            .kind = (uint8_t)kind,
            .angle = craterAngle(event, snapshot->tick),
            .x = event->position.x,
            .y = event->position.y,
            .scale = scale,
        };
        renderer->craterNext = (renderer->craterNext + 1) % RENDERER_MAX_CRATERS;
        if (renderer->craterCount < RENDERER_MAX_CRATERS) {
            renderer->craterCount++;
        }
    }
}

/* Adds a line on the ground from one point to another, as a thin quad of the given width. */
static void addGroundLine(Renderer* renderer, const Camera* camera, float fromX, float fromY,
                          float toX, float toY, Color color) {
    const float halfWidth = 1.0F;
    ScreenPoint from = groundPoint(renderer, camera, fromX, fromY);
    ScreenPoint to = groundPoint(renderer, camera, toX, toY);
    float alongX = to.x - from.x;
    float alongY = to.y - from.y;
    float length = sqrtf(alongX * alongX + alongY * alongY);
    if (length <= 0.0F) {
        return;
    }
    float acrossX = -alongY / length * halfWidth;
    float acrossY = alongX / length * halfWidth;
    ScreenPoint corners[4] = {
        {from.x + acrossX, from.y + acrossY},
        {to.x + acrossX, to.y + acrossY},
        {to.x - acrossX, to.y - acrossY},
        {from.x - acrossX, from.y - acrossY},
    };
    spriteBatchAddQuad(&renderer->batch, corners, renderer->atlas.plain, color, WHITE);
}

/* Outlines the frames of the overlay on the ground, a round one in short straight pieces. */
static void drawGroundFrames(Renderer* renderer, const Camera* camera,
                             const RenderOverlay* overlay) {
    const int roundPieces = 48;
    const float fullTurn = 6.2831853F;
    for (uint32_t index = 0; index < overlay->frameCount; index++) {
        const RenderGroundFrame* frame = &overlay->frames[index];
        if (!frame->round) {
            float right = frame->x + frame->width;
            float top = frame->y + frame->height;
            addGroundLine(renderer, camera, frame->x, frame->y, right, frame->y, frame->color);
            addGroundLine(renderer, camera, right, frame->y, right, top, frame->color);
            addGroundLine(renderer, camera, right, top, frame->x, top, frame->color);
            addGroundLine(renderer, camera, frame->x, top, frame->x, frame->y, frame->color);
            continue;
        }
        float middleX = frame->x + frame->width / 2.0F;
        float middleY = frame->y + frame->height / 2.0F;
        for (int piece = 0; piece < roundPieces; piece++) {
            float from = fullTurn * (float)piece / (float)roundPieces;
            float to = fullTurn * (float)(piece + 1) / (float)roundPieces;
            addGroundLine(renderer, camera, middleX + cosf(from) * frame->width / 2.0F,
                          middleY + sinf(from) * frame->height / 2.0F,
                          middleX + cosf(to) * frame->width / 2.0F,
                          middleY + sinf(to) * frame->height / 2.0F, frame->color);
        }
    }
}

/* Returns a number from 0 to 1 that belongs to the cell and the crystal, for the jitter. */
static float cellJitter(uint32_t cell, uint32_t crystal) {
    uint32_t value = cell * 2654435761U + crystal * 40503U;
    value ^= value >> 15;
    value *= 2246822519U;
    value ^= value >> 13;
    return (float)(value & 0xFFFFU) / 65535.0F;
}

/* Multiplies the channels of a colour by a factor and moves them toward white by another. */
static Color shade(Color color, float factor, float whiten) {
    float channels[3] = {(float)color.red, (float)color.green, (float)color.blue};
    for (int index = 0; index < 3; index++) {
        channels[index] = channels[index] * factor + (255.0F - channels[index] * factor) * whiten;
    }
    return (Color){(uint8_t)channels[0], (uint8_t)channels[1], (uint8_t)channels[2], color.alpha};
}

/* Adds a diamond on the ground around a point, with half diagonals of the given size. */
static void addGroundDiamond(Renderer* renderer, const Camera* camera, float x, float y, float size,
                             Color color) {
    ScreenPoint corners[4] = {
        groundPoint(renderer, camera, x, y + size),
        groundPoint(renderer, camera, x + size, y),
        groundPoint(renderer, camera, x, y - size),
        groundPoint(renderer, camera, x - size, y),
    };
    spriteBatchAddQuad(&renderer->batch, corners, renderer->atlas.plain, color, WHITE);
}

/*
 * Draws the resource fields from the amounts of the current snapshot. Each
 * field is four crystals with a dark rim and a light core, which shrink
 * with the square root of what is left, so a field fades out as it is
 * harvested and an empty one is gone.
 */
static void drawFields(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    const WorldSnapshot* snapshot = scene->current;
    uint32_t count = snapshot->resourceCount < renderer->fieldCount ? snapshot->resourceCount
                                                                    : renderer->fieldCount;
    for (uint32_t slot = 0; slot < count; slot++) {
        uint16_t amount = snapshot->resourceAmounts[slot];
        if (amount == 0) {
            continue;
        }
        const ResourceType* resource = &scene->definitions->resources[renderer->fieldTypes[slot]];
        Color color = {resource->red, resource->green, resource->blue, 255};
        float share = sqrtf((float)amount / (float)renderer->fieldStarts[slot]);
        uint32_t cell = renderer->fieldCells[slot];
        uint32_t column = cell % renderer->mapWidth;
        uint32_t row = cell / renderer->mapWidth;
        float cellX = (float)column;
        float cellY = (float)row;
        for (uint32_t crystal = 0; crystal < 4; crystal++) {
            float x = cellX + CRYSTAL_SPOTS[crystal][0] + (cellJitter(cell, crystal) - 0.5F) * 0.2F;
            float y =
                cellY + CRYSTAL_SPOTS[crystal][1] + (cellJitter(cell, crystal + 4) - 0.5F) * 0.2F;
            float size = (0.08F + 0.14F * share) * (0.8F + 0.4F * cellJitter(cell, crystal + 8));
            addGroundDiamond(renderer, camera, x, y, size + 0.03F, shade(color, 0.35F, 0.0F));
            addGroundDiamond(renderer, camera, x, y, size, color);
            addGroundDiamond(renderer, camera, x + size * 0.15F, y + size * 0.25F, size * 0.4F,
                             shade(color, 1.0F, 0.55F));
        }
    }
}

static void drawOverlay(Renderer* renderer, const Camera* camera, const RenderOverlay* overlay) {
    AtlasRegion plain = renderer->atlas.plain;
    if (overlay->markerVisible) {
        ScreenPoint centre = groundPoint(renderer, camera, overlay->markerX, overlay->markerY);
        float size = 10.0F * (1.0F - overlay->markerFade) + 3.0F;
        Color color = overlay->markerIsAttack ? ATTACK_MARKER : MOVE_MARKER;
        spriteBatchAddLine(&renderer->batch, (ScreenPoint){centre.x - size, centre.y - size},
                           (ScreenPoint){centre.x + size, centre.y + size}, 2.5F, plain, color);
        spriteBatchAddLine(&renderer->batch, (ScreenPoint){centre.x - size, centre.y + size},
                           (ScreenPoint){centre.x + size, centre.y - size}, 2.5F, plain, color);
    }
    if (overlay->boxVisible) {
        float left = fminf(overlay->boxCorner.x, overlay->boxOtherCorner.x);
        float top = fminf(overlay->boxCorner.y, overlay->boxOtherCorner.y);
        float width = fabsf(overlay->boxCorner.x - overlay->boxOtherCorner.x);
        float height = fabsf(overlay->boxCorner.y - overlay->boxOtherCorner.y);
        spriteBatchAddRectangle(&renderer->batch, left, top, width, height, plain, BOX_FILL, WHITE);
        outlineRectangle(renderer, left, top, width, height, BOX_EDGE);
    }
}

/* Returns the size of the words that mark entities on the map: the text role's smallest. */
static uint32_t markSize(const Renderer* renderer) {
    return fontsSmallest(renderer->fonts, FONT_ROLE_TEXT);
}

/*
 * Draws a text item as one quad per visible glyph of the font atlas, with
 * its first line's baseline below the top of the item by the ascent.
 */
static void drawText(Renderer* renderer, const PanelItem* item) {
    FontRole role = (FontRole)item->font;
    float baseline = item->top + fontsAscent(renderer->fonts, role, item->fontSize);
    FontQuad quads[PANEL_TEXT_CAPACITY];
    uint32_t count = fontsLayout(renderer->fonts, role, item->fontSize, item->text, item->left,
                                 baseline, quads, PANEL_TEXT_CAPACITY);
    spriteBatchUseTextures(&renderer->batch, renderer->fontAtlas, renderer->fontMask);
    for (uint32_t index = 0; index < count; index++) {
        const FontQuad* quad = &quads[index];
        AtlasRegion region = {quad->atlasLeft, quad->atlasTop, quad->atlasRight, quad->atlasBottom};
        spriteBatchAddRectangle(&renderer->batch, quad->left, quad->top, quad->right - quad->left,
                                quad->bottom - quad->top, region, item->color, WHITE);
    }
}

/*
 * Makes sure that the font atlas holds every size that the panel writes
 * in, at the pixel density of the display, and uploads it again when it
 * had to be rasterised anew. This happens when a size appears for the
 * first time or the window moves to a display of another density, never
 * on an ordinary frame.
 */
static void prepareFonts(Renderer* renderer, const RenderScene* scene) {
    const RenderPanel* panel = scene->panel;
    if (!fontsAvailable(renderer->fonts)) {
        return;
    }
    fontsRequest(renderer->fonts, FONT_ROLE_TEXT, markSize(renderer));
    for (uint32_t number = 0; panel != NULL && number < panel->count; number++) {
        const PanelItem* item = &panel->items[number];
        if (item->kind == PANEL_TEXT) {
            fontsRequest(renderer->fonts, (FontRole)item->font, item->fontSize);
        }
    }
    if (!fontsNeedBake(renderer->fonts, renderer->density) ||
        !fontsBake(renderer->fonts, renderer->density)) {
        return;
    }
    graphicsDestroyTexture(renderer->platform, renderer->fontAtlas);
    renderer->fontAtlas = graphicsCreateTexture(renderer->platform, fontsAtlas(renderer->fonts));
}

/*
 * Writes a short word on a dark band, centred on the given point of the
 * screen, which is how entities on the map are marked.
 */
static void drawMark(Renderer* renderer, const char* word, ScreenPoint centre, Color color) {
    if (renderer->fontAtlas == NULL) {
        return;
    }
    uint32_t size = markSize(renderer);
    float width = fontsTextWidth(renderer->fonts, FONT_ROLE_TEXT, size, word);
    float height = fontsLineHeight(renderer->fonts, FONT_ROLE_TEXT, size);
    PanelItem item = {.kind = PANEL_TEXT,
                      .left = centre.x - width / 2.0F,
                      .top = centre.y - height / 2.0F,
                      .color = color,
                      .font = FONT_ROLE_TEXT,
                      .fontSize = (uint16_t)size};
    snprintf(item.text, sizeof item.text, "%s", word);
    usePlaceholderAtlas(renderer);
    spriteBatchAddRectangle(&renderer->batch, item.left - MARK_PADDING, item.top,
                            width + 2.0F * MARK_PADDING, height, renderer->atlas.plain, MARK_BACK,
                            WHITE);
    drawText(renderer, &item);
}

/* Returns the entity as it is drawn in this frame, or NULL when it is not drawn. */
static const DrawnEntity* drawnEntityOf(const Renderer* renderer, Handle entity) {
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        const EntityView* view = renderer->drawn[index].view;
        if (view != NULL && handleEquals(view->entity, entity)) {
            return &renderer->drawn[index];
        }
    }
    return NULL;
}

/* The local player's primary factories carry the word "Primary" near their lower edge. */
static void drawPrimaryMarks(Renderer* renderer, const RenderScene* scene) {
    const WorldSnapshot* snapshot = scene->current;
    for (uint32_t number = 0; number < snapshot->factoryCount; number++) {
        const FactoryView* factory = &snapshot->factories[number];
        const DrawnEntity* entity =
            factory->primary ? drawnEntityOf(renderer, factory->entity) : NULL;
        if (entity == NULL || entity->view->owner != scene->overlay->localPlayer) {
            continue;
        }
        ScreenPoint centre = {entity->centre.x, entity->bottom - 10.0F};
        drawMark(renderer, "Primary", centre, PRIMARY_MARK);
    }
}

/* Every building that has stopped for the lack of power says so over its middle. */
static void drawUnpoweredMarks(Renderer* renderer) {
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        const DrawnEntity* entity = &renderer->drawn[index];
        if (entity->view != NULL && entity->view->unpowered) {
            ScreenPoint centre = {entity->centre.x, (entity->top + entity->bottom) / 2.0F};
            drawMark(renderer, "No power", centre, UNPOWERED_MARK);
        }
    }
}

/*
 * Draws a sprite as an icon: the first frame of every part at the icon's
 * facing, scaled so that the facing's selection bounds fill the rectangle.
 */
static void drawSpriteIcon(Renderer* renderer, int32_t spriteNumber, const PanelItem* item,
                           Color owner) {
    const SpriteIndex* index = &renderer->sheet.index;
    const Sprite* sprite = &index->sprites[spriteNumber];
    const SpriteBounds* box =
        &index->bounds[sprite->firstBounds + spriteFacingIndex(ICON_FACING, sprite->facingCount)];
    float boxWidth = fmaxf((float)(box->right - box->left), 1.0F);
    float boxHeight = fmaxf((float)(box->bottom - box->top), 1.0F);
    float scale = fminf(item->width / boxWidth, item->height / boxHeight);
    ScreenPoint anchor = {
        item->left + item->width / 2.0F - (float)(box->left + box->right) / 2.0F * scale,
        item->top + item->height / 2.0F - (float)(box->top + box->bottom) / 2.0F * scale,
    };
    for (uint32_t number = 0; number < sprite->partCount; number++) {
        const SpritePart* part = &index->parts[sprite->firstPart + number];
        const SpriteAnimation* animation = pickAnimation(index, part, false);
        addScaledImage(renderer, frameImage(index, sprite, animation, ICON_FACING, 0, false),
                       anchor, scale, item->color, owner);
    }
}

/* Draws the placeholder shape of an entity type as an icon, flat on the screen. */
static void drawPlaceholderIcon(Renderer* renderer, const EntityDefinition* type,
                                const PanelItem* item, Color owner) {
    const Atlas* atlas = &renderer->atlas;
    SpriteBatch* batch = &renderer->batch;
    usePlaceholderAtlas(renderer);
    float size = fminf(item->width, item->height) * 0.8F;
    float left = item->left + (item->width - size) / 2.0F;
    float top = item->top + (item->height - size) / 2.0F;
    if (type->placeholder == PLACEHOLDER_DISC) {
        spriteBatchAddRectangle(batch, left, top, size, size, atlas->disc, item->color, owner);
        return;
    }
    if (type->placeholder == PLACEHOLDER_BLOCK) {
        Color darker = {(uint8_t)(item->color.red * 3 / 5), (uint8_t)(item->color.green * 3 / 5),
                        (uint8_t)(item->color.blue * 3 / 5), 255};
        spriteBatchAddRectangle(batch, left, top, size, size, atlas->plain, OUTLINE, WHITE);
        spriteBatchAddRectangle(batch, left + 2.0F, top + 2.0F, size - 4.0F, size - 4.0F,
                                atlas->owned, darker, owner);
        spriteBatchAddRectangle(batch, left + size / 4.0F, top + size / 4.0F, size / 2.0F,
                                size / 2.0F, atlas->owned, item->color, owner);
        return;
    }
    float bodyHeight = size * 0.6F;
    float bodyTop = top + (size - bodyHeight) / 2.0F;
    spriteBatchAddRectangle(batch, left, bodyTop, size, bodyHeight, atlas->plain, OUTLINE, WHITE);
    spriteBatchAddRectangle(batch, left + 1.5F, bodyTop + 1.5F, size - 3.0F, bodyHeight - 3.0F,
                            atlas->owned, item->color, owner);
    ScreenPoint wedge[4] = {
        {left + size * 0.95F, bodyTop + bodyHeight / 2.0F},
        {left + size * 0.55F, bodyTop + bodyHeight * 0.85F},
        {left + size * 0.55F, bodyTop + bodyHeight * 0.15F},
        {left + size * 0.55F, bodyTop + bodyHeight * 0.15F},
    };
    spriteBatchAddQuad(batch, wedge, atlas->plain, FACING_MARK, WHITE);
}

static void drawIcon(Renderer* renderer, const RenderScene* scene, const PanelItem* item) {
    if (item->subject >= scene->definitions->entityTypeCount) {
        return;
    }
    Color owner = playerColor(scene->map, item->player);
    int32_t sprite = renderer->spriteOfType[item->subject];
    if (sprite >= 0) {
        drawSpriteIcon(renderer, sprite, item, owner);
    } else {
        drawPlaceholderIcon(renderer, &scene->definitions->entityTypes[item->subject], item, owner);
    }
}

/*
 * Paints the minimap's picture from its ground: the resource fields in the
 * colours of their resources, cells never seen black and cells seen before
 * darker, from the local player's view; then uploads it.
 */
static void composeMinimap(Renderer* renderer, const RenderScene* scene) {
    const GameMap* map = scene->map;
    if (map->width == 0 || map->height == 0) {
        return;
    }
    uint8_t* pixels = renderer->minimapImage.pixels;
    const VisibilityView* view = scene->visibility;
    for (uint32_t y = 0; y < map->height; y++) {
        for (uint32_t x = 0; x < map->width; x++) {
            size_t row = map->height - 1 - y;
            const uint8_t* ground = &renderer->minimapGround[(row * map->width + x) * 3];
            uint8_t* pixel = &pixels[(row * map->width + x) * 4];
            pixel[0] = ground[0];
            pixel[1] = ground[1];
            pixel[2] = ground[2];
            pixel[3] = 255;
            if (view == NULL) {
                continue;
            }
            uint8_t bits = view->cells[(size_t)y * view->width + x];
            if (!(bits & (VISIBILITY_EXPLORED | VISIBILITY_REVEALED))) {
                pixel[0] = pixel[1] = pixel[2] = 0;
            } else if (!(bits & (VISIBILITY_SEEN | VISIBILITY_REVEALED))) {
                pixel[0] = (uint8_t)(pixel[0] / 2);
                pixel[1] = (uint8_t)(pixel[1] / 2);
                pixel[2] = (uint8_t)(pixel[2] / 2);
            }
        }
    }
    const WorldSnapshot* snapshot = scene->current;
    uint32_t count = snapshot->resourceCount < renderer->fieldCount ? snapshot->resourceCount
                                                                    : renderer->fieldCount;
    for (uint32_t slot = 0; slot < count; slot++) {
        uint32_t cell = renderer->fieldCells[slot];
        uint32_t x = cell % map->width;
        uint32_t y = cell / map->width;
        bool explored =
            view == NULL || (view->cells[cell] & (VISIBILITY_EXPLORED | VISIBILITY_REVEALED));
        if (snapshot->resourceAmounts[slot] == 0 || !explored) {
            continue;
        }
        const ResourceType* resource = &scene->definitions->resources[renderer->fieldTypes[slot]];
        uint8_t* pixel = &pixels[((size_t)(map->height - 1 - y) * map->width + x) * 4];
        pixel[0] = resource->red;
        pixel[1] = resource->green;
        pixel[2] = resource->blue;
    }
    graphicsUpdateTexture(renderer->platform, renderer->minimapTexture, &renderer->minimapImage);
}

/* Returns where a world place lies on the minimap's rectangle. */
static ScreenPoint minimapPoint(const PanelItem* item, const GameMap* map, float x, float y) {
    return (ScreenPoint){item->left + x / (float)map->width * item->width,
                         item->top + (1.0F - y / (float)map->height) * item->height};
}

/* Draws the frame of the ground that the camera shows, as its corners pick it. */
static void drawCameraFrame(Renderer* renderer, const Camera* camera, const GameMap* map,
                            const PanelItem* item) {
    ScreenPoint corners[4] = {
        {0.0F, 0.0F},
        {camera->viewWidth, 0.0F},
        {camera->viewWidth, camera->viewHeight},
        {0.0F, camera->viewHeight},
    };
    ScreenPoint onMap[4];
    for (int corner = 0; corner < 4; corner++) {
        float x = 0.0F;
        float y = 0.0F;
        (void)cameraPickGround(camera, corners[corner], &x, &y);
        x = fminf(fmaxf(x, 0.0F), (float)map->width);
        y = fminf(fmaxf(y, 0.0F), (float)map->height);
        onMap[corner] = minimapPoint(item, map, x, y);
    }
    for (int corner = 0; corner < 4; corner++) {
        spriteBatchAddLine(&renderer->batch, onMap[corner], onMap[(corner + 1) % 4], 1.5F,
                           renderer->atlas.plain, MINIMAP_FRAME);
    }
}

/* Draws the minimap: the picture, the entities in sight and the camera's frame. */
static void drawMinimap(Renderer* renderer, const Camera* camera, const RenderScene* scene,
                        const PanelItem* item) {
    const GameMap* map = scene->map;
    if (!renderer->minimapDrawn || renderer->minimapTick != scene->current->tick) {
        composeMinimap(renderer, scene);
        renderer->minimapTick = scene->current->tick;
        renderer->minimapDrawn = true;
    }
    spriteBatchUseTextures(&renderer->batch, renderer->minimapTexture, renderer->fontMask);
    AtlasRegion whole = {0.0F, 0.0F, 1.0F, 1.0F};
    spriteBatchAddRectangle(&renderer->batch, item->left, item->top, item->width, item->height,
                            whole, WHITE, WHITE);
    usePlaceholderAtlas(renderer);
    float cellWidth = item->width / (float)map->width;
    for (uint32_t number = 0; number < scene->current->entityCount; number++) {
        const EntityView* view = &scene->current->entities[number];
        if (!seesEntity(scene, view)) {
            continue;
        }
        const EntityDefinition* type = &scene->definitions->entityTypes[view->entityType];
        float size = (type->components & COMPONENT_BUILDING)
                         ? fmaxf((float)type->building.width * cellWidth, 3.0F)
                         : fmaxf(cellWidth * 1.5F, 2.0F);
        ScreenPoint place =
            minimapPoint(item, map, fixedToFloat(view->position.x), fixedToFloat(view->position.y));
        spriteBatchAddRectangle(&renderer->batch, place.x - size / 2.0F, place.y - size / 2.0F,
                                size, size, renderer->atlas.plain, playerColor(map, view->owner),
                                WHITE);
    }
    drawCameraFrame(renderer, camera, map, item);
}

/* Draws the items of the panel in their order, over everything else. */
static void drawPanel(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    const RenderPanel* panel = scene->panel;
    for (uint32_t number = 0; panel != NULL && number < panel->count; number++) {
        const PanelItem* item = &panel->items[number];
        if (item->kind == PANEL_MINIMAP) {
            drawMinimap(renderer, camera, scene, item);
            continue;
        }
        if (item->kind == PANEL_ICON) {
            drawIcon(renderer, scene, item);
            continue;
        }
        if (item->kind == PANEL_VIDEO) {
            if (item->video != NULL) {
                spriteBatchUseVideo(&renderer->batch, item->video);
                AtlasRegion whole = {0.0F, 0.0F, 1.0F, 1.0F};
                spriteBatchAddRectangle(&renderer->batch, item->left, item->top, item->width,
                                        item->height, whole, item->color, WHITE);
            }
            continue;
        }
        if (item->kind == PANEL_BOX) {
            usePlaceholderAtlas(renderer);
            spriteBatchAddRectangle(&renderer->batch, item->left, item->top, item->width,
                                    item->height, renderer->atlas.plain, item->color, WHITE);
        } else if (renderer->fontAtlas != NULL) {
            drawText(renderer, item);
        }
    }
}

/*
 * Chooses the level of the sprite sheet for this frame. The pixel scale
 * is how many pixels of the drawable a pixel of the game's art covers, so
 * a high-density display uses a larger level than an ordinary one.
 */
static void chooseSpriteLevel(Renderer* renderer, const Camera* camera) {
    renderer->density = platformPixelDensity(renderer->platform);
    if (!renderer->sheet.loaded) {
        return;
    }
    const SpriteIndex* index = &renderer->sheet.index;
    float cellRatio = camera->pixelsPerCell / (float)index->pixelsPerCell;
    renderer->level = spriteSheetPickLevel(&renderer->sheet, cellRatio * renderer->density);
    renderer->spriteScale = cellRatio / (float)index->scales[0];
}

void renderFrame(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    renderer->ground = scene->map;
    spriteBatchClear(&renderer->batch);
    chooseSpriteLevel(renderer, camera);
    prepareFonts(renderer, scene);
    placeEntities(renderer, camera, scene);
    drawDecals(renderer, camera, scene);
    usePlaceholderAtlas(renderer);
    drawClasses(renderer, camera, scene);
    drawFields(renderer, camera, scene);
    /* Every shadow lies on the ground, so all of them go below every entity. */
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        if (renderer->drawn[index].sprite >= 0) {
            drawSpriteShadow(renderer, scene, &renderer->drawn[index]);
        }
    }
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        drawBody(renderer, camera, scene, &renderer->drawn[index]);
    }
    usePlaceholderAtlas(renderer);
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        drawShot(renderer, camera, scene, &renderer->drawn[index]);
    }
    drawProjectiles(renderer, camera, scene);
    drawFog(renderer, camera, scene);
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        drawMarks(renderer, scene, &renderer->drawn[index]);
    }
    drawRallies(renderer, camera, scene);
    drawPrimaryMarks(renderer, scene);
    drawUnpoweredMarks(renderer);
    if (scene->overlay->placement.visible) {
        drawPlacement(renderer, camera, &scene->overlay->placement);
    }
    drawGroundFrames(renderer, camera, scene->overlay);
    drawOverlay(renderer, camera, scene->overlay);
    drawPanel(renderer, camera, scene);

    int windowWidth = 0;
    int windowHeight = 0;
    platformWindowSize(renderer->platform, &windowWidth, &windowHeight);
    GraphicsFrame frame = {
        .clearColor = {BACKGROUND[0], BACKGROUND[1], BACKGROUND[2]},
        .viewWidth = (float)windowWidth,
        .viewHeight = (float)windowHeight,
        .mapWidth = camera->viewWidth,
        .mapHeight = camera->viewHeight,
        .terrain = renderer->terrain,
        .vertices = renderer->batch.vertices,
        .quadCount = renderer->batch.quadCount,
        .draws = renderer->batch.draws,
        .drawCount = renderer->batch.drawCount,
    };
    cameraWorldToClip(camera, frame.worldToClip);
    graphicsDrawFrame(renderer->platform, &frame);
}
