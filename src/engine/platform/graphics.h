#pragma once

#include "engine/platform/platform.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Drawing on the graphics card through SDL_GPU. The platform owns its
 * pipelines, built from the shaders in shaders/: the terrain pipeline,
 * which blends the materials of a map, and the sprite pipeline, which
 * draws batches of textured quads, beside which the text and the video
 * pipelines draw glyphs and video pictures. The renderer decides
 * what to draw and hands over one complete frame at a time, so this layer
 * holds no game logic.
 */

enum {
    /* The terrain shader blends at most this many materials. */
    GRAPHICS_MAX_MATERIALS = 8,
    /* The weights of four materials share one layer of the weight texture. */
    GRAPHICS_MATERIALS_PER_LAYER = 4,
};

/*
 * An image in main memory. The pixels are rows of red, green, blue and
 * alpha bytes, from the top row down, and the image owns them.
 */
typedef struct GraphicsImage {
    uint8_t* pixels;
    int width;
    int height;
} GraphicsImage;

/* Loads a PNG or BMP file. It returns false and prints the reason when that fails. */
bool graphicsLoadImage(const char* path, GraphicsImage* image);

/* Writes the image as a PNG file. It returns false and prints the reason when that fails. */
bool graphicsSaveImage(const char* path, const GraphicsImage* image);

/* Frees the pixels of an image. */
void graphicsFreeImage(GraphicsImage* image);

/*
 * A picture of one byte per pixel, from the top row down: how much of each
 * pixel a shape covers, from 0 to 255, such as the glyphs of the fonts.
 * It takes a quarter of the memory of an image of four channels.
 */
typedef struct GraphicsCoverage {
    uint8_t* values;
    int width;
    int height;
} GraphicsCoverage;

/* A texture on the graphics card. */
typedef struct GraphicsTexture GraphicsTexture;

/*
 * Creates a two-dimensional texture from premultiplied pixels, and returns
 * NULL when that fails. A sprite atlas keeps a single level, because the
 * renderer picks the atlas of the right scale itself. The caller owns the texture and releases it
 * with graphicsDestroyTexture.
 */
GraphicsTexture* graphicsCreateTexture(Platform* platform, const GraphicsImage* image);

/*
 * Creates a texture of a single channel from a coverage picture, which the
 * text shader reads as the alpha of white glyphs. Every graphics card of
 * SDL's back ends samples this format. It returns NULL when that fails;
 * the caller releases the texture with graphicsDestroyTexture.
 */
GraphicsTexture* graphicsCreateCoverageTexture(Platform* platform,
                                               const GraphicsCoverage* coverage);

/* Tells whether the graphics card samples BC7 blocks, as every desktop card of our targets does. */
bool graphicsSupportsBc7(Platform* platform);

/*
 * Creates a texture from BC7 blocks of a size in multiples of four, 16
 * bytes for every four by four pixels row by row from the top. It returns
 * NULL when the card does not take BC7 or the upload fails.
 */
GraphicsTexture* graphicsCreateBc7Texture(Platform* platform, uint32_t width, uint32_t height,
                                          const uint8_t* blocks);

/* Uploads a new picture of the texture's size into it. It returns false when the size differs. */
bool graphicsUpdateTexture(Platform* platform, GraphicsTexture* texture,
                           const GraphicsImage* image);

/* Releases a texture. */
void graphicsDestroyTexture(Platform* platform, GraphicsTexture* texture);

/*
 * Everything the graphics card needs to draw the terrain of a map. The
 * corner heights are in world units, (width + 1) * (height + 1) of them,
 * row by row from the southern edge, and the corner normals give each
 * corner's surface direction as three numbers, x east, y north and z up,
 * of length one, laid out the same way; the graphics card blends them
 * across the cells, so hills are shaded smoothly. The weights hold one
 * layer of four materials after another, each layer a picture of
 * weightsPerCell samples per cell along each edge, rows from the southern
 * edge, with one byte per material. All material images must have the
 * same size.
 */
typedef struct GraphicsTerrainInfo {
    uint32_t width;
    uint32_t height;
    const float* cornerHeights;
    const float* cornerNormals;
    uint32_t materialCount;
    const GraphicsImage* materialImages;
    /*
     * The normal map of each material, of the size of the material images,
     * or an image without pixels for a material that has none, which then
     * lies as flat as its surface. The red channel leans the surface toward
     * the image's right and the green toward its top, as Blender and the
     * OpenGL convention have it. NULL gives no material a normal map.
     */
    const GraphicsImage* normalImages;
    /* The number of cells that one repeat of each material's image covers. */
    float materialScales[GRAPHICS_MAX_MATERIALS];
    uint32_t weightsPerCell;
    const uint8_t* weights;
    /* How far noise moves the borders between materials, from 0 to 1. */
    float noiseStrength;
    /*
     * The light of every corner, from 0 to 255, as the shadows of hills
     * leave it (engine/terrain/terrainShadows.h), laid out as the corner
     * heights; NULL lights every corner fully.
     */
    const uint8_t* cornerLight;
} GraphicsTerrainInfo;

/* The terrain of a map on the graphics card: its mesh, materials and weights. */
typedef struct GraphicsTerrain GraphicsTerrain;

/*
 * Uploads a terrain and returns NULL when that fails. The caller owns it and
 * releases it with graphicsDestroyTerrain.
 */
GraphicsTerrain* graphicsCreateTerrain(Platform* platform, const GraphicsTerrainInfo* info);

/* Releases a terrain. */
void graphicsDestroyTerrain(Platform* platform, GraphicsTerrain* terrain);

/* A rectangle of cells of a map, from its south-western cell. */
typedef struct GraphicsCellRegion {
    uint32_t left;
    uint32_t bottom;
    uint32_t width;
    uint32_t height;
} GraphicsCellRegion;

/*
 * Uploads the material weights of a region of cells again, after the map
 * editor painted it. The weights are laid out as GraphicsTerrainInfo
 * describes, for the whole map; only the region is sent. It returns false
 * when the region lies outside the map or the upload fails.
 */
bool graphicsUpdateTerrainWeights(Platform* platform, GraphicsTerrain* terrain,
                                  const uint8_t* weights, GraphicsCellRegion cells);

/*
 * Uploads the light of every corner again, laid out as for the terrain's
 * creation, after its heights changed. It returns false when that fails.
 */
bool graphicsUpdateTerrainLight(Platform* platform, GraphicsTerrain* terrain,
                                const uint8_t* cornerLight);

/*
 * Uploads the heights and the normals of the corners of a region of cells
 * again, after the map editor raised or lowered them. Both hold only the
 * region's corners, (width + 1) * (height + 1) of them, row by row from its
 * southern edge, laid out as for the terrain's creation. Since a corner's
 * normal follows its neighbours' heights, the caller passes a region one
 * cell wider than the change on every side. It returns false when the
 * region lies outside the map or the upload fails.
 */
bool graphicsUpdateTerrainHeights(Platform* platform, GraphicsTerrain* terrain,
                                  const float* heights, const float* normals,
                                  GraphicsCellRegion cells);

/*
 * One corner of a quad in the sprite batch. The position is in window
 * coordinates and the texture coordinate in the atlas. The tint multiplies
 * the colour and carries the alpha, and the owner colour replaces the
 * masked part of the atlas.
 */
typedef struct GraphicsVertex {
    float x;
    float y;
    float u;
    float v;
    uint8_t tint[4];
    uint8_t owner[4];
} GraphicsVertex;

/*
 * The picture of a video on the graphics card: single-channel textures of
 * brightness and colour differences, at full and at half size, and of
 * opacity at full size for a transparent video, which the video shader
 * turns into premultiplied colours. A video keeps its textures and is
 * updated with every new picture.
 */
typedef struct GraphicsVideo GraphicsVideo;

/*
 * The shape of a video's pictures. Samples of more than 8 bits take two
 * bytes, the value in the low bits, as dav1d writes them. A limited range
 * runs from 16 to 235 for brightness and opacity and from 16 to 240 for
 * the colour differences, scaled up for more bits; a full range uses
 * every value.
 */
typedef struct GraphicsVideoFormat {
    uint32_t width;
    uint32_t height;
    uint32_t bitDepth;
    bool fullRange;
    bool hasAlpha;
    bool alphaFullRange;
} GraphicsVideoFormat;

/*
 * Creates the textures of a video of the given format, whose width and
 * height must be even and whose bit depth is 8, 10 or 12. It returns NULL
 * when that fails. The caller owns the result and releases it with
 * graphicsDestroyVideo.
 */
GraphicsVideo* graphicsCreateVideo(Platform* platform, const GraphicsVideoFormat* format);

/*
 * Uploads a picture of the video's format: the planes of brightness, of
 * the two colour differences and of opacity, each with the bytes from one
 * row to the next. An opaque video ignores the opacity, and a transparent
 * one keeps its last opacity when the plane is NULL. It returns false
 * when the upload fails.
 */
bool graphicsUpdateVideo(Platform* platform, GraphicsVideo* video, const uint8_t* const planes[4],
                         const ptrdiff_t strides[4]);

/* Releases a video's textures. */
void graphicsDestroyVideo(Platform* platform, GraphicsVideo* video);

/*
 * A run of consecutive quads that use the same pair of textures: the
 * premultiplied colours and the mask whose red channel marks the parts
 * that take the owner's colour. A run with a video draws the video's
 * picture instead, through the video shader, and a run with a coverage
 * texture draws text through the text shader: white glyphs whose alpha is
 * the coverage, multiplied by the tint.
 */
/*
 * What a run of quads is. A picture run is blended over what lies below
 * it. A shadow run is drawn into the frame's shadow mask instead, where
 * every pixel keeps the strongest shadow that falls on it, so shadows that
 * overlap darken the ground once and not twice. The shadow overlay run, a
 * quad over the whole window whose texture coordinates run from 0 to 1,
 * lays the mask over the picture at its place in the order; it needs no
 * textures. Shadow runs and the overlay are never lit.
 */
typedef enum GraphicsRunKind {
    GRAPHICS_RUN_PICTURE = 0,
    GRAPHICS_RUN_SHADOW,
    GRAPHICS_RUN_SHADOW_OVERLAY,
} GraphicsRunKind;

typedef struct GraphicsDraw {
    const GraphicsTexture* colors;
    const GraphicsTexture* masks;
    /*
     * The surface directions, encoded from -1..1 to 0..1 with x right, y up
     * and z toward the viewer, and the premultiplied light that glowing
     * parts give off, which the colours already hold. Either may be NULL:
     * the surface then faces the viewer, or nothing glows.
     */
    const GraphicsTexture* normals;
    const GraphicsTexture* emissions;
    /* Whether the frame's lighting falls on the run; the panels over the world stay unlit. */
    bool lit;
    GraphicsRunKind kind;
    const GraphicsVideo* video;
    const GraphicsTexture* coverage;
    uint32_t firstQuad;
    uint32_t quadCount;
} GraphicsDraw;

/*
 * A complete frame. The terrain is drawn first through the world-to-clip
 * matrix, whose sixteen numbers are stored column by column, into the map
 * area at the top left of the window, and the quads follow in their order
 * over the whole window, four vertices per quad, each blended over what
 * lies below it according to its premultiplied alpha. The draws cover the
 * quads in order and say which textures each run of them samples.
 */
enum {
    /* A frame holds at most this many point lights. */
    GRAPHICS_MAX_LIGHTS = 8,
};

/*
 * A light at a place of the window, raised above the picture by the given
 * height in window coordinates; it fades to nothing at its radius.
 */
typedef struct GraphicsLight {
    float x;
    float y;
    float height;
    float radius;
    float color[3];
} GraphicsLight;

/*
 * The light that falls on the lit runs of a frame: the ambient light,
 * which multiplies the colours without their glow, and the point lights,
 * which add to it where the surfaces face them. An ambient of one and no
 * lights draws the colours as they are.
 */
typedef struct GraphicsLighting {
    float ambient[3];
    uint32_t lightCount;
    GraphicsLight lights[GRAPHICS_MAX_LIGHTS];
} GraphicsLighting;

typedef struct GraphicsFrame {
    uint8_t clearColor[3];
    /* The size of the whole window in window coordinates, which the quads use. */
    float viewWidth;
    float viewHeight;
    /* The size of the map area in window coordinates, which the terrain fills. */
    float mapWidth;
    float mapHeight;
    const GraphicsTerrain* terrain;
    /*
     * The cells that the view may show; only the terrain's chunks that
     * meet them are drawn. A width of zero draws the whole terrain.
     */
    GraphicsCellRegion terrainView;
    float worldToClip[16];
    const GraphicsVertex* vertices;
    uint32_t quadCount;
    const GraphicsDraw* draws;
    uint32_t drawCount;
    GraphicsLighting lighting;
} GraphicsFrame;

/*
 * Draws a frame and shows it in the window, waiting for the display when
 * the graphics card is ahead. An offscreen platform keeps the frame for
 * graphicsReadFrame instead.
 */
void graphicsDrawFrame(Platform* platform, const GraphicsFrame* frame);

/*
 * Copies the last frame of an offscreen platform into a new image, which
 * the caller frees with graphicsFreeImage. It returns false when the
 * platform has a window or the copy fails.
 */
bool graphicsReadFrame(Platform* platform, GraphicsImage* image);
