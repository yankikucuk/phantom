#pragma once

#include "engine/ui/keyBindings.h"

/*
 * The actions of a strategy game's interface that players may bind to
 * other keys, with their default keys. The engine's settings screen lists
 * them, and the interface and the application read their keys through
 * interfaceKey. Escape always cancels and the mouse buttons stay as they
 * are, so neither is among them.
 */
typedef enum InterfaceAction {
    INTERFACE_ACTION_SCROLL_LEFT,
    INTERFACE_ACTION_SCROLL_RIGHT,
    INTERFACE_ACTION_SCROLL_UP,
    INTERFACE_ACTION_SCROLL_DOWN,
    /* Held with a click or a drag, it adds to the selection. */
    INTERFACE_ACTION_ADD_TO_SELECTION,
    /* Arms an attack move for the next left click. */
    INTERFACE_ACTION_ATTACK_MOVE,
    /* Held with a move order, it moves in formation. */
    INTERFACE_ACTION_FORMATION,
    INTERFACE_ACTION_QUICK_SAVE,
    INTERFACE_ACTION_QUICK_LOAD,
    INTERFACE_ACTION_GAME_MENU,
    /* Skips a cut-scene, as Escape does. */
    INTERFACE_ACTION_SKIP,
    /* Opens the sidebar's other tab. */
    INTERFACE_ACTION_NEXT_TAB,
    /* Opens the line of chat in a multiplayer game. */
    INTERFACE_ACTION_CHAT,
    INTERFACE_ACTION_COUNT,
} InterfaceAction;

/* The actions in the order of InterfaceAction, with their names, labels and default keys. */
extern const KeyAction INTERFACE_ACTIONS[INTERFACE_ACTION_COUNT];

/* Returns the key of the action: the binding's, or the default without bindings. */
PlatformKey interfaceKey(const KeyBindings* bindings, InterfaceAction action);

/*
 * Returns the viewpoint of a replay that a digit pressed in this frame
 * chooses: 0 for everything, a player's number from 1 for that player's
 * eyes, or -1 when no such digit was pressed. Digits beyond the players,
 * and digits bound to an action of the interface, choose nothing.
 */
int32_t interfaceReplayViewpoint(const PlatformInput* input, const KeyBindings* bindings,
                                 uint32_t playerCount);

/*
 * Tells whether the key belongs to one of the interface's actions, which
 * then go before the hotkeys of the sidebar's buttons.
 */
bool interfaceKeyIsBound(const KeyBindings* bindings, PlatformKey key);
