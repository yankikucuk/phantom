#pragma once

#include "strategy/editor/editorDocument.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The inside of the editor library, shared by editorDocument.c, which
 * opens, saves and changes the description of a map, editorBrush.c, which
 * paints cells, editorHeights.c, which raises and lowers the ground,
 * editorLooks.c, which lays decals, props and roads, and editorHistory.c,
 * which keeps the history. No other file includes it.
 */

/* Creates an empty history, or returns NULL when memory runs out. */
EditorHistory* editorHistoryCreate(void);

/* Frees a history and every step it holds. */
void editorHistoryDestroy(EditorHistory* history);

/*
 * Must be called before a brush changes the cell (x, y): the first time a
 * stroke touches the cell's tile, the tile's state is kept for undo.
 */
void editorHistoryTouchCell(EditorDocument* document, uint32_t x, uint32_t y);

/*
 * Must be called before a brush changes the height of the corner (x, y),
 * which belongs to the tile of the cell to its north-east, or of the last
 * cell at the map's eastern and northern edges.
 */
void editorHistoryTouchCorner(EditorDocument* document, uint32_t x, uint32_t y);

/*
 * Must be called before the description of the map changes, which then
 * becomes a step; during a stroke the change joins the stroke's step.
 */
void editorHistoryBeginDescription(EditorDocument* document);

/* Must be called after the description changed, which ends the step. */
void editorHistoryEndDescription(EditorDocument* document);

/* Begins and ends a stroke of brushes, as editorBeginStroke and editorEndStroke do. */
void editorHistoryBeginStroke(EditorDocument* document);
void editorHistoryEndStroke(EditorDocument* document);

/* Undoes and redoes the last step. */
bool editorHistoryUndo(EditorDocument* document);
bool editorHistoryRedo(EditorDocument* document);

/* Returns the bytes the history holds, and changes how many it may hold. */
size_t editorHistorySize(const EditorHistory* history);
void editorHistorySetLimit(EditorHistory* history, size_t bytes);

/* Adds the cells from (left, bottom) to (right, top), both included, to the changed region. */
void editorMarkChanged(EditorDocument* document, uint32_t left, uint32_t bottom, uint32_t right,
                       uint32_t top);

/* The number of samples of material weights along each edge of the map. */
uint32_t editorWeightWidth(const GameMap* map);
uint32_t editorWeightHeight(const GameMap* map);

/* Returns the bytes of one layer of four materials of the map's weights. */
size_t editorLayerBytes(const GameMap* map);
