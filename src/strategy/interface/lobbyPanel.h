#pragma once

#include "engine/ui/widgets.h"
#include "network/netProtocol.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The lobby of a multiplayer game, drawn in the middle of the window with
 * the interface's widgets: the map, every slot with its player or computer
 * opponent and whether they are ready, the local player's Ready button,
 * and for the host a button per free slot that cycles it through open,
 * the computer's difficulties and closed, and the Start button. Every
 * player may sit in an open slot, such as the one a resumed game keeps for
 * a player of another name. The panel
 * only tells what the player chose; the program sends it to the relay.
 */

typedef enum LobbyAction {
    LOBBY_NOTHING,
    LOBBY_TOGGLE_READY,
    /* The host cycles a slot that no human holds to its next kind. */
    LOBBY_CYCLE_SLOT,
    /* The local player moves to an open slot. */
    LOBBY_CHOOSE_SLOT,
    LOBBY_START,
    LOBBY_LEAVE,
} LobbyAction;

typedef struct LobbyChoice {
    LobbyAction action;
    uint8_t slot;
} LobbyChoice;

/* What the lobby panel shows besides the lobby itself. */
typedef struct LobbyView {
    const NetLobby* lobby;
    uint8_t localSlot;
    bool hosting;
    /* A line about the connection, such as that it is being made or why it failed. */
    const char* status;
    float windowWidth;
    float windowHeight;
} LobbyView;

/* Draws the lobby and returns what the player chose this frame. */
LobbyChoice lobbyPanelUpdate(WidgetContext* widgets, const LobbyView* view);

/*
 * Returns the slot as it is after the host cycles it: open, then the
 * computer at easy, normal and hard, then closed, then open again.
 */
NetSlot lobbyNextSlot(const NetSlot* slot, const char* computerScript);
