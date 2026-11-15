#pragma once

#include "engine/terrain/terrainSet.h"
#include "strategy/data/mapLoader.h"
#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * A map open in the map editor, with everything the editor changes and
 * the history of those changes. This library knows nothing of windows or
 * drawing, so its brushes, its placing and its undo are tested on their
 * own, as the owner decided; the program phantomEdit puts it on the screen.
 *
 * Brushes work in strokes: a stroke begins when the mouse button goes down
 * and ends when it comes up, and every brush applied in between becomes one
 * step of the history. Places are in cells, as floating point numbers,
 * because the editor lies outside the simulation; the map itself keeps its
 * fixed-point values.
 *
 * The history keeps, for each step, the state before and after of what the
 * step changed: the tiles of 16 by 16 cells that a stroke touched, with
 * their classes, resources, material weights and corner heights, or the map's description
 * when units, areas or players changed. Undo and redo copy those states
 * back, so even the largest map costs the history only what was painted.
 * When the history holds more than EDITOR_HISTORY_BYTES, its oldest steps
 * are forgotten.
 */

enum {
    EDITOR_TILE_EDGE = 16,
    EDITOR_HISTORY_BYTES = 256 * 1024 * 1024,
    EDITOR_ERROR_CAPACITY = 512,
    /* Heights stay this many world units from zero, above and below. */
    EDITOR_HEIGHT_LIMIT = 32,
};

typedef struct EditorHistory EditorHistory;

/* A rectangle of cells, from its south-western cell; a width of zero holds no cells. */
typedef struct EditorRegion {
    uint32_t left;
    uint32_t bottom;
    uint32_t width;
    uint32_t height;
} EditorRegion;

typedef struct EditorDocument {
    const GameDefinitions* definitions;
    TerrainSet set;
    GameMap map;
    /* Painting a material also gives a cell the terrain class of its strongest material. */
    bool classFollowsPaint;
    /* This is true when the map changed since it was opened or saved. */
    bool modified;
    /* The cells whose classes, resources or weights changed since editorTakeTerrainChange asked. */
    EditorRegion changed;
    EditorHistory* history;
} EditorDocument;

/*
 * Starts a new map of the given size, every cell of the first material of
 * the terrain set, with two players. It returns false and writes the reason
 * when the size is out of range or memory runs out.
 */
bool editorCreate(EditorDocument* document, const GameDefinitions* definitions,
                  const TerrainSet* set, uint32_t width, uint32_t height, char* error,
                  size_t errorCapacity);

/*
 * Takes a loaded map into a document; the document owns it from then on.
 * A map without painted weights gets weights generated from its cells. It
 * returns false and writes the reason when memory runs out, and the map is
 * released then.
 */
bool editorAdopt(EditorDocument* document, const GameDefinitions* definitions,
                 const TerrainSet* set, GameMap* map, char* error, size_t errorCapacity);

/* Releases the map and the history. */
void editorClose(EditorDocument* document);

/* Writes the map into a .phx package, with the mission's script when it is not NULL. */
bool editorSave(EditorDocument* document, const char* path, const char* missionText, char* error,
                size_t errorCapacity);

/* Begins a stroke of brushes, which becomes one step of the history. */
void editorBeginStroke(EditorDocument* document);

/*
 * Ends the stroke; a stroke that changed nothing leaves no step. Changes to
 * the description during a stroke, such as the pieces of a road laid while
 * the mouse is dragged, join the stroke's step. Undo and redo end an open
 * stroke themselves.
 */
void editorEndStroke(EditorDocument* document);

/*
 * Paints a material around the place, out to the radius in cells, most
 * strongly in the middle; a strength of 1 covers the middle at once.
 */
void editorPaintMaterial(EditorDocument* document, uint32_t material, float x, float y,
                         float radius, float strength);

/* Gives the cells whose middle lies within the radius the terrain class, without changing how they
 * look. */
void editorPaintClass(EditorDocument* document, uint8_t terrainClass, float x, float y,
                      float radius);

/*
 * Puts the amount of the resource into the cells within the radius, or
 * takes every resource out of them for an amount of zero. A map holds
 * resources in at most MAP_MAX_RESOURCE_CELLS cells, so further cells stay
 * empty.
 */
void editorPaintResource(EditorDocument* document, uint8_t resource, uint16_t amount, float x,
                         float y, float radius);

/*
 * Raises the ground around the place by the amount in world units at the
 * middle, less toward the edge of the radius and nothing beyond it; a
 * negative amount lowers it. Heights stay within EDITOR_HEIGHT_LIMIT of
 * zero either way.
 */
void editorRaiseHeights(EditorDocument* document, float x, float y, float radius, float amount);

/*
 * Moves the ground around the place toward the average of its neighbours,
 * by the strength from 0 to 1 at the middle, which smooths hills and
 * steps into slopes.
 */
void editorSmoothHeights(EditorDocument* document, float x, float y, float radius, float strength);

/* Moves the ground around the place toward the height, by the strength from 0 to 1 at the middle.
 */
void editorFlattenHeights(EditorDocument* document, float x, float y, float radius, float height,
                          float strength);

/* Returns the height of the ground at a place in world units, as the simulation reckons it. */
float editorHeightAt(const EditorDocument* document, float x, float y);

/*
 * Places a unit or building of a player at the place, facing the angle in
 * steps of a whole turn of 65536. It returns false when the type does not
 * fit inside the map there or the map holds MAP_MAX_START_UNITS already.
 */
bool editorPlaceUnit(EditorDocument* document, uint8_t player, uint16_t entityType, float x,
                     float y, uint16_t facing);

/* Removes the unit or building nearest to the place within the reach. It returns false when there
 * is none. */
bool editorRemoveUnitNear(EditorDocument* document, float x, float y, float reach);

/*
 * Adds a named area of cells, or moves the area of that name. It returns
 * false when it does not fit inside the map, the name is empty, or the map
 * holds MAP_MAX_AREAS areas already.
 */
bool editorSetArea(EditorDocument* document, const char* name, int32_t x, int32_t y, int32_t width,
                   int32_t height);

/* Removes the area of the name. It returns false when there is none. */
bool editorRemoveArea(EditorDocument* document, const char* name);

/* Renames the map. */
void editorSetTitle(EditorDocument* document, const char* title);

/* Changes a player's name and colour. It returns false when the player does not exist. */
bool editorSetPlayer(EditorDocument* document, uint8_t player, const char* name, uint8_t red,
                     uint8_t green, uint8_t blue);

/* Adds a player, as long as the map has fewer than MAP_MAX_PLAYERS. */
bool editorAddPlayer(EditorDocument* document, const char* name, uint8_t red, uint8_t green,
                     uint8_t blue);

/*
 * Removes the last player and every unit it owns; a map keeps at least one
 * player. It returns false when the map has only one.
 */
bool editorRemoveLastPlayer(EditorDocument* document);

/*
 * Lays a decal of the terrain set's kind on the ground, over the decals
 * laid before it, with its length turned by the angle in steps of a whole
 * turn of 65536 and its size multiplied by the scale. It returns false when
 * the terrain set has no such decal, the place lies outside the map, the
 * scale is not positive, or the map is full.
 */
bool editorPlaceDecal(EditorDocument* document, const char* kind, float x, float y, uint16_t angle,
                      float scale);

/*
 * Places a prop of the named kind with its front turned by the facing and
 * its size multiplied by the scale. The editor offers the kinds of the
 * game's props, and the renderer skips a kind the game lacks. It returns
 * false when the name is empty, the place lies outside the map, the scale
 * is not positive, or the map is full.
 */
bool editorPlaceProp(EditorDocument* document, const char* kind, float x, float y, uint16_t facing,
                     float scale);

/*
 * Starts a road of the terrain set's decal kind at the place, as the
 * author presses the mouse: a road of two points, both at the place, whose
 * last point then follows editorExtendRoad. It returns false when the
 * terrain set has no such decal, the place lies outside the map, the scale
 * is not positive or the map has no room for another road.
 */
bool editorBeginRoad(EditorDocument* document, const char* kind, float x, float y, float scale);

/*
 * Moves the end of the road laid last to the place, kept within the map,
 * as the author drags the mouse. Once the end lies the spacing or further
 * from the point before it, it stays as a point of the road and a new end
 * follows the mouse from there, so the road's curve runs through points
 * about the spacing apart. It returns true when the end stayed.
 */
bool editorExtendRoad(EditorDocument* document, float x, float y, float spacing);

/* Ends laying the last road, removing it when it has no length, as after a click without a drag. */
void editorFinishRoad(EditorDocument* document);

/*
 * Removes the latest road whose curve passes within the reach of the
 * place. It returns false when no road does.
 */
bool editorRemoveRoadNear(EditorDocument* document, float x, float y, float reach);

/* Removes the decal laid last whose middle lies within the reach. It returns false when there is
 * none. */
bool editorRemoveDecalNear(EditorDocument* document, float x, float y, float reach);

/* Removes the prop nearest to the place within the reach. It returns false when there is none. */
bool editorRemovePropNear(EditorDocument* document, float x, float y, float reach);

/* Undoes the last step. It returns false when there is nothing to undo. */
bool editorUndo(EditorDocument* document);

/* Does the last undone step again. It returns false when there is nothing to redo. */
bool editorRedo(EditorDocument* document);

/* Returns how many bytes the history holds. */
size_t editorHistoryBytes(const EditorDocument* document);

/*
 * Changes how many bytes the history may hold before it forgets its oldest
 * steps, EDITOR_HISTORY_BYTES at first. The newest step is always kept.
 */
void editorSetHistoryLimit(EditorDocument* document, size_t bytes);

/*
 * Tells whether cells or weights changed since the last call and gives the
 * rectangle that holds them, so the editor uploads only that much again.
 * The change is forgotten then. A document just opened has changed whole.
 */
bool editorTakeTerrainChange(EditorDocument* document, EditorRegion* region);
