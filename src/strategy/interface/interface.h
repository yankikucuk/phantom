#pragma once

#include "engine/core/byteStream.h"
#include "engine/core/handle.h"
#include "engine/platform/platform.h"
#include "engine/render/camera.h"
#include "engine/ui/tooltip.h"
#include "engine/video/videoControls.h"
#include "strategy/interface/interfaceView.h"
#include "strategy/interface/sidebar.h"
#include "strategy/render/renderer.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The interface layer of the local player, as inputAndCommands.md
 * describes. It turns mouse and keyboard input into camera movement, a
 * selection and commands. The selection belongs to the interface alone
 * and never enters the simulation, and commands reach the simulation only
 * through the command queue.
 *
 * On the map, a left click selects one of the player's entities, a left
 * drag selects every unit inside the box, and Shift adds to the selection.
 * A right click on an enemy attacks it. A right click on the ground moves
 * the selected units there, sends selected harvesters to harvest when the
 * ground holds resources, and sets the rally point of selected factories.
 * The arrow keys or the edges of the window scroll the view. A mission shows
 * its objectives, messages and outcome over the map.
 *
 * On the sidebar, a left click on a button queues the entity type in a
 * factory and a right click cancels the last order of it. A left click on
 * a finished building starts placing it: its footprint follows the mouse,
 * green where it fits and red where it does not, a left click on the map
 * places it, and a right click or Escape stops placing. The tabs switch
 * between buildings and units, and the last three buttons sell or repair
 * the selected buildings or make the selected factories primary, so that
 * the orders of their kind go to them.
 *
 * F5 asks for a quick save and F9 for a quick load. The interface only
 * notes the request, because saving and loading a game is the program's
 * work, and it shows the notice that the program sends back. While a
 * cut-scene plays, the interface shows only the cut-scene and notes Escape
 * or Space as a request to skip it; the map, the sidebar and the quick
 * save rest until it ends. A panel video shows over the map.
 */

enum {
    INTERFACE_MAX_SELECTION = 256,
    /* One update gives at most this many cues for the audio. */
    INTERFACE_MAX_CUES = 8,
    /* At most this many places of attacks are remembered at once. */
    INTERFACE_MAX_SIGNALS = 8,
    INTERFACE_NOTICE_CAPACITY = 96,
    /* The version of the interface section that interfaceSave writes. */
    INTERFACE_STATE_VERSION = 1,
};

/*
 * What the interface asks the audio to play in answer to the player: a
 * click on the sidebar, a refusal, and the answers of the selected units
 * when they are selected, moved or sent to attack. The interface knows
 * nothing of sound; the program hands the cues to the audio.
 */
typedef enum InterfaceCueKind {
    INTERFACE_CUE_CLICK,
    INTERFACE_CUE_CANNOT,
    INTERFACE_CUE_SELECT,
    INTERFACE_CUE_MOVE,
    INTERFACE_CUE_ATTACK,
    /* The local player came under attack: the minimap shows where. */
    INTERFACE_CUE_UNDER_ATTACK,
} InterfaceCueKind;

/* A cue, with the type of the unit that answers, which only the answers use. */
typedef struct InterfaceCue {
    uint8_t kind;
    uint16_t entityType;
} InterfaceCue;

/* The state of the local player's interface, which lives across frames. */
typedef struct Interface {
    uint8_t localPlayer;
    Handle selection[INTERFACE_MAX_SELECTION];
    uint32_t selectionCount;
    bool dragging;
    ScreenPoint dragStart;
    ScreenPoint dragNow;
    /* The left button went down on the minimap, so moving the mouse moves the camera. */
    bool minimapDragging;
    /*
     * The A key armed an attack move, so the next left click on the map or
     * the minimap sends the selection there fighting, instead of selecting.
     */
    bool attackMoveArmed;
    /* The marker of the last order shows at once, while the order waits for its tick. */
    bool markerVisible;
    bool markerIsAttack;
    float markerX;
    float markerY;
    float markerAge;
    /* This is the sequence number of the player's next command. */
    uint32_t nextSequence;
    /* While placing, the finished building of this type waits in this factory. */
    bool placing;
    Handle placingFactory;
    uint16_t placingType;
    RenderPlacement preview;
    Sidebar sidebar;
    /* The items that the last update described, which the renderer draws over the map. */
    PanelList panel;
    /* F5 asks for a quick save and F9 for a quick load, which the program carries out. */
    bool quickSaveAsked;
    bool quickLoadAsked;
    /*
     * What the player asked of a cut-scene: Escape or the skip key ends it,
     * P pauses it, and the scrolling keys left and right go back and ahead
     * (videoControls.h). The program carries it out and clears it.
     */
    VideoControls cutsceneControls;
    /* A short notice, such as "Game saved", shows at the top of the map for a moment. */
    char notice[INTERFACE_NOTICE_CAPACITY];
    float noticeAge;
    /* The tooltip of the sidebar's part under the mouse, and where the mouse was. */
    Tooltip tooltip;
    float mouseX;
    float mouseY;
    /*
     * The places where the local player came under attack lately, with
     * how long ago, which the minimap marks; and the health of every slot
     * at the snapshot's tick, by handle, which tells a hit from the next.
     */
    uint32_t signalCount;
    RenderSignal signals[INTERFACE_MAX_SIGNALS];
    float signalAges[INTERFACE_MAX_SIGNALS];
    uint32_t healthTick;
    Handle healthEntities[WORLD_MAX_ENTITIES];
    Fixed healths[WORLD_MAX_ENTITIES];
    /* The cues of the last update, for the audio. */
    uint32_t cueCount;
    InterfaceCue cues[INTERFACE_MAX_CUES];
} Interface;

/* Starts the interface of the given player with nothing selected. */
void interfaceCreate(Interface* interface, uint8_t localPlayer);

/*
 * Handles the input of one frame that lasted the given number of seconds.
 * It lays out the sidebar for the window, scrolls the camera, changes the
 * selection and queues commands for the tick after the snapshot's tick.
 * The camera's view is the map area left of the sidebar.
 */
void interfaceUpdate(Interface* interface, const PlatformInput* input, Camera* camera,
                     const InterfaceView* view, float seconds);

/* Shows a short notice at the top of the map area, which fades out after a moment. */
void interfaceShowNotice(Interface* interface, const char* text);

/*
 * Writes the interface section of a saved game: the local player, the
 * number of the next command, the camera's centre and the selection, as
 * fileFormats.md describes. Placing a building and the marker are left out,
 * because they last only a moment.
 */
void interfaceSave(const Interface* interface, const Camera* camera, ByteWriter* writer);

/*
 * Restores an interface section of the given version into an interface and
 * a camera that were created for the saved game's map. It returns false and
 * changes nothing when the version is unknown or the bytes are malformed.
 */
bool interfaceRestore(Interface* interface, Camera* camera, uint32_t version, const uint8_t* bytes,
                      size_t size);

/* Describes the selection, the box, the marker and the placement preview for the renderer. */
void interfaceOverlay(const Interface* interface, RenderOverlay* overlay);

/* Describes the sidebar as it was laid out by the last update, for the renderer. */
void interfacePanel(const Interface* interface, RenderPanel* panel);

/*
 * Lays out and describes the sidebar for a window of the given size
 * without handling any input, as a headless frame dump needs it.
 */
void interfaceDescribe(Interface* interface, const InterfaceView* view);
