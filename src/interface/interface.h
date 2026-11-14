#pragma once

#include "core/handle.h"
#include "platform/platform.h"
#include "render/camera.h"
#include "render/renderer.h"
#include "simulation/commands.h"
#include "simulation/definitions.h"
#include "simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The interface layer of the local player, as inputAndCommands.md
 * describes. It turns mouse and keyboard input into camera movement, a
 * selection and commands. The selection belongs to the interface alone
 * and never enters the simulation, and commands reach the simulation only
 * through the command queue.
 *
 * The controls are: a left click selects one of the player's entities, a
 * left drag selects every unit inside the box, Shift adds to the
 * selection, a right click on an enemy attacks it and a right click on the
 * ground moves there, and the arrow keys or the edges of the window scroll
 * the view.
 */

enum {
    INTERFACE_MAX_SELECTION = 256,
};

/* The state of the local player's interface, which lives across frames. */
typedef struct Interface {
    uint8_t localPlayer;
    Handle selection[INTERFACE_MAX_SELECTION];
    uint32_t selectionCount;
    bool dragging;
    ScreenPoint dragStart;
    ScreenPoint dragNow;
    /* The marker of the last order shows at once, while the order waits for its tick. */
    bool markerVisible;
    bool markerIsAttack;
    float markerX;
    float markerY;
    float markerAge;
    /* This is the sequence number of the player's next command. */
    uint32_t nextSequence;
} Interface;

/* The view holds what the interface looks at in one frame. */
typedef struct InterfaceView {
    const GameDefinitions* definitions;
    const WorldSnapshot* snapshot;
    /* The queue takes the player's commands, and it is NULL when none may be given. */
    CommandQueue* queue;
} InterfaceView;

/* Starts the interface of the given player with nothing selected. */
void interfaceCreate(Interface* interface, uint8_t localPlayer);

/*
 * Handles the input of one frame that lasted the given number of seconds.
 * It scrolls the camera, changes the selection and queues commands for the
 * tick after the snapshot's tick.
 */
void interfaceUpdate(Interface* interface, const PlatformInput* input, Camera* camera,
                     const InterfaceView* view, float seconds);

/* Describes the selection, the box and the marker for the renderer. */
void interfaceOverlay(const Interface* interface, RenderOverlay* overlay);
