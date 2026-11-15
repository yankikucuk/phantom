#pragma once

#include "strategy/interface/interfaceKeys.h"

#include "engine/core/handle.h"
#include "engine/render/fonts.h"
#include "engine/ui/videoPanel.h"
#include "strategy/data/mapLoader.h"
#include "strategy/mission/missionStatus.h"
#include "strategy/simulation/commands.h"
#include "strategy/simulation/definitions.h"
#include "strategy/simulation/world.h"

/*
 * What the interface looks at in one frame: the definitions, the map, the
 * latest snapshot of the world, the queue that takes the local player's
 * commands, the size of the window, the fonts that measure its texts, the
 * status of the mission and the videos that play. The interface never reads the world itself,
 * only its snapshots, like the renderer.
 */
typedef struct InterfaceView {
    const GameDefinitions* definitions;
    const GameMap* map;
    const WorldSnapshot* snapshot;
    /* The queue takes the player's commands, and it is NULL when none may be given. */
    CommandQueue* queue;
    float windowWidth;
    float windowHeight;
    /* The fonts come from the renderer, and they are NULL when nothing is drawn. */
    const Fonts* fonts;
    /* The mission's status, or NULL when the game is not a mission. */
    const MissionStatus* mission;
    /* A cut-scene that covers the window and holds the game, or NULL. */
    const InterfaceVideo* cutscene;
    /* A video in a frame over the map while the game goes on, or NULL. */
    const InterfaceVideo* panelVideo;
    /*
     * The local player's view under the fog of war, or NULL when the player
     * sees everything. Enemies out of sight can be neither picked nor
     * attacked.
     */
    const VisibilityView* visibility;
    /* The keys of the interface's actions as the player bound them, or NULL for the defaults. */
    const KeyBindings* keys;
} InterfaceView;

/*
 * Finds the entity with the handle in the snapshot, whose entities are in
 * the order of their index, or returns NULL when it no longer exists.
 */
const EntityView* interfaceFindEntity(const WorldSnapshot* snapshot, Handle entity);
