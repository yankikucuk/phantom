#pragma once

#include "core/handle.h"
#include "data/mapLoader.h"
#include "data/terrainSet.h"
#include "platform/platform.h"
#include "render/camera.h"
#include "render/fonts.h"
#include "render/spriteBatch.h"
#include "simulation/definitions.h"
#include "simulation/world.h"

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
} RenderOverlay;

enum {
    /* A text item holds one line of at most this many bytes of UTF-8, the terminator included. */
    PANEL_TEXT_CAPACITY = 96,
};

/* The kinds of the items of a panel. */
typedef enum PanelItemKind {
    /* A box is a rectangle filled with its colour. */
    PANEL_BOX,
    /*
     * A text is one line in the font of its role and its size, whose line
     * box has its top left corner at the item's corner.
     */
    PANEL_TEXT,
    /*
     * An icon shows an entity type in its owner's colour, fitted into the
     * rectangle, from its sprite or as its placeholder shape. The colour
     * multiplies the icon, so a grey colour dims it.
     */
    PANEL_ICON,
    /*
     * A video shows the latest picture of its video, stretched over the
     * rectangle; the colour's alpha fades it.
     */
    PANEL_VIDEO,
    /*
     * The minimap: the whole map fitted into the rectangle, its ground in
     * the colours of its materials, the resource fields, the local
     * player's fog of war, the entities in sight as dots of their owner's
     * colour, and the frame of what the camera shows.
     */
    PANEL_MINIMAP,
} PanelItemKind;

/*
 * One item of a panel, in window coordinates. A text names the role of its
 * font and its size in window pixels per em, and leaves its width and
 * height unused.
 */
typedef struct PanelItem {
    uint8_t kind;
    float left;
    float top;
    float width;
    float height;
    Color color;
    uint16_t entityType;
    uint8_t owner;
    uint8_t font;
    uint16_t fontSize;
    char text[PANEL_TEXT_CAPACITY];
    /* The video of a video item, which its owner keeps updated. */
    const GraphicsVideo* video;
} PanelItem;

/*
 * A panel is a list of items that the interface lays out, such as the
 * sidebar. The renderer draws them in their order, over the world, and
 * knows nothing of what they mean.
 */
typedef struct RenderPanel {
    const PanelItem* items;
    uint32_t count;
} RenderPanel;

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
} RenderScene;

/*
 * The renderer draws scenes on the graphics card. It keeps the map's
 * terrain, the sprite sheet of its view, the placeholder atlas and the
 * memory that a frame needs, so drawing a frame allocates nothing.
 */
typedef struct Renderer Renderer;

/*
 * Creates a renderer for one map, seen in the given view. It loads the
 * textures of the terrain set from the game folder, generates the material
 * weights from the map's cells and uploads both, it loads the sprites that
 * phantomArt packed for the view, if the game has them, and the fonts that
 * the game names. It returns
 * NULL and prints the reason when that fails. The caller owns the renderer
 * and releases it with rendererDestroy before the platform.
 */
Renderer* rendererCreate(Platform* platform, const GameDefinitions* definitions,
                         const ViewDefinition* view, const GameMap* map,
                         const TerrainSet* terrainSet, const char* gameFolder);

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
