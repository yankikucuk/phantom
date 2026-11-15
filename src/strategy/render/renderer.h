#pragma once

#include "engine/core/handle.h"
#include "engine/data/content.h"
#include "engine/platform/platform.h"
#include "engine/render/camera.h"
#include "engine/render/fonts.h"
#include "engine/render/groundRenderer.h"
#include "engine/render/panel.h"
#include "engine/render/panelRenderer.h"
#include "engine/render/spriteBatch.h"
#include "engine/terrain/terrainSet.h"
#include "strategy/data/mapLoader.h"
#include "strategy/simulation/craterLog.h"
#include "strategy/simulation/definitions.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The preview of a building that waits to be placed: its footprint of
 * cells, given by its first cell and its size, which cells of it are free
 * and buildable, and whether it lies near enough to a building of its
 * owner. A cell is drawn green when it is free and the footprint is near
 * enough, and red otherwise.
 */
typedef struct RenderPlacement {
    bool visible;
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
    /* One bit per cell of the footprint, row by row from its first cell. */
    uint64_t freeCells;
    bool near;
} RenderPlacement;

/*
 * A rectangle of cells outlined on the ground, or the circle inside it
 * when it is round, as the map editor marks its named areas and its brush.
 */
typedef struct RenderGroundFrame {
    float x;
    float y;
    float width;
    float height;
    bool round;
    Color color;
} RenderGroundFrame;

/*
 * What the interface layer wants drawn on top of the world: the selected
 * entities, the box being dragged, the marker of the last order and the
 * preview of a building being placed. The local player's primary
 * factories carry a mark.
 */
/*
 * A place where the local player came under attack, which the minimap
 * marks with a ring that widens and fades, from 0 when it appears to 1
 * when it is gone.
 */
typedef struct RenderSignal {
    float x;
    float y;
    float fade;
} RenderSignal;

typedef struct RenderOverlay {
    uint8_t localPlayer;
    const Handle* selection;
    uint32_t selectionCount;
    bool boxVisible;
    ScreenPoint boxCorner;
    ScreenPoint boxOtherCorner;
    bool markerVisible;
    bool markerIsAttack;
    float markerX;
    float markerY;
    /* The fade runs from 0 when the marker appears to 1 when it is gone. */
    float markerFade;
    RenderPlacement placement;
    const RenderGroundFrame* frames;
    uint32_t frameCount;
    /*
     * When it is true, every cell in view is tinted by its terrain class,
     * read from the scene's map, under the fields and entities, so the map
     * editor shows the logic layer. Class n takes the n-th colour of a
     * fixed palette, which repeats after eight classes.
     */
    bool showClasses;
    /* The places of attacks that the minimap marks. */
    const RenderSignal* signals;
    uint32_t signalCount;
} RenderOverlay;

/* The kinds of panel items that the strategy scene draws, beside the engine's own. */
enum {
    /*
     * An icon shows an entity type, the item's subject, in the colour of
     * the item's player, fitted into the rectangle, from its sprite or as
     * its placeholder shape. The colour multiplies the icon, so a grey
     * colour dims it.
     */
    PANEL_ICON = PANEL_FIRST_TOOLKIT_KIND,
    /*
     * The minimap: the whole map fitted into the rectangle, its ground in
     * the colours of its materials, the resource fields, the local
     * player's fog of war, the entities in sight as dots of their owner's
     * colour, and the frame of what the camera shows.
     */
    PANEL_MINIMAP,
};

/* The scene holds everything that one frame shows. */
typedef struct RenderScene {
    const GameDefinitions* definitions;
    const GameMap* map;
    const WorldSnapshot* previous;
    const WorldSnapshot* current;
    /* The blend runs from 0 at the previous snapshot to 1 at the current one. */
    float blend;
    const RenderOverlay* overlay;
    /* The panel is drawn over everything, and it is NULL when there is none. */
    const RenderPanel* panel;
    /*
     * The local player's view under the fog of war, or NULL when the player
     * sees everything, as without the fog or in a replay. Cells never seen
     * are drawn black and cells seen before are drawn dimmed; enemies out of
     * sight are hidden, except the buildings, which stay where they were
     * last seen until their place is seen again.
     */
    const VisibilityView* visibility;
    /*
     * The craters of play, or NULL for none, and the player whose craters
     * are drawn: those the player saw land, or every crater when the
     * player is negative, as when the visibility is NULL.
     */
    const CraterLog* craters;
    int32_t craterViewer;
} RenderScene;

/*
 * The renderer draws scenes on the graphics card. It keeps the map's
 * terrain, the sprite sheet of its view, the placeholder atlas and the
 * memory that a frame needs, so drawing a frame allocates nothing.
 */
typedef struct Renderer Renderer;

/*
 * Creates a renderer for one map, seen in the given view. It loads the
 * textures of the terrain set from the content folders (content.h),
 * generates the material weights from the map's cells and uploads both,
 * and loads the sprites that phantomArt packed for the view, the game's
 * and every mod's, and the fonts that the game names. It returns NULL and
 * prints the reason when that fails. The caller owns the renderer and
 * releases it with rendererDestroy before the platform.
 */
Renderer* rendererCreate(Platform* platform, const GameDefinitions* definitions,
                         const ViewDefinition* view, const GameMap* map,
                         const TerrainSet* terrainSet, const ContentFolders* content);

/*
 * Returns the height of the ground of a GameMap at a world place, as the
 * simulation reckons it, in the form that cameraPickTerrain asks for, so
 * the interface and the editor pick what the renderer draws.
 */
float renderGroundHeight(const void* map, float x, float y);

/* Releases the renderer and everything it uploaded. */
void rendererDestroy(Renderer* renderer);

/*
 * Uploads the corner heights and painted material weights of a region of
 * the map's cells again, after the map editor changed them, and lists the
 * map's resource fields anew; the map must have weights of its own. It returns false
 * when the upload fails or memory runs out.
 */
bool rendererRefreshTerrain(Renderer* renderer, const GameMap* map, GraphicsCellRegion cells);

/*
 * Returns the fonts of the game, which the renderer loads with the game and
 * rasterises for the display. The interface measures its texts with them.
 */
const Fonts* rendererFonts(const Renderer* renderer);

/*
 * Draws the scene through the camera and presents it. The camera's view is
 * the map area at the top left of the window, and the panel may cover the
 * rest. The terrain comes first, then the resource fields, the shadows of
 * all sprites, the entities from the back of the view to the front, and
 * finally the shots, health bars, the selection, the overlay and the
 * panel. A field shows its resource's colour, and it shrinks as it is
 * harvested. An entity whose definition names a sprite is
 * drawn from the frame of its facing, with a turret by its own angle and
 * its owner's colour through the mask; any other entity is drawn as a
 * simple placeholder shape in its owner's colour that shows its facing.
 * The local player's primary factories and every building that has
 * stopped for the lack of power carry a word that says so.
 * The renderer reads only the snapshots, never the simulation itself.
 */
void renderFrame(Renderer* renderer, const Camera* camera, const RenderScene* scene);

/*
 * Draws a small picture of the scene for a saved game: the whole map as
 * the minimap shows it, the ground, the fields and the fog of the scene's
 * view, with a dot in its owner's colour for every entity the local player
 * sees, scaled to at most the given edge in pixels. The image is the
 * caller's to free with graphicsFreeImage; it returns false when memory
 * runs out.
 */
bool rendererThumbnail(Renderer* renderer, const RenderScene* scene, uint32_t largestEdge,
                       GraphicsImage* image);
