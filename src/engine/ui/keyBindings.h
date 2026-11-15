#pragma once

#include "engine/data/settings.h"
#include "engine/platform/platform.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Key bindings: the keys that a game's actions answer to, which players
 * change on the settings screen. The game names its actions with their
 * default keys; the player's settings bind other keys by name, and an
 * action that they leave out keeps its default. A key answers to one
 * action at most, so binding it to another action hands that action the
 * key it had before. Escape stays the key that cancels, and binds to
 * nothing.
 */

enum {
    KEY_BINDINGS_MAX_ACTIONS = SETTINGS_MAX_BINDINGS,
};

/* One action of a game: its name in the settings, its label on the screen and its default key. */
typedef struct KeyAction {
    const char* name;
    const char* label;
    PlatformKey defaultKey;
} KeyAction;

/* The keys of a game's actions as the player's settings bind them. */
typedef struct KeyBindings {
    const KeyAction* actions;
    uint32_t count;
    PlatformKey keys[KEY_BINDINGS_MAX_ACTIONS];
} KeyBindings;

/*
 * Resolves the keys of the actions, at most KEY_BINDINGS_MAX_ACTIONS: the
 * settings' binding where it names a key that may be bound, and the
 * default otherwise. The actions must outlive the bindings.
 */
void keyBindingsResolve(KeyBindings* bindings, const KeyAction* actions, uint32_t count,
                        const GameSettings* settings);

/* Returns the key of the action of the number. */
PlatformKey keyBindingsKey(const KeyBindings* bindings, uint32_t action);

/* Tells whether a key may be bound to an action: every key but Escape and the shortcut key. */
bool keyBindingsAllows(PlatformKey key);

/*
 * Binds the key to the action and writes it into the settings. An action
 * that had the key before takes the action's old key instead, in the
 * settings too. A key that may not be bound changes nothing.
 */
void keyBindingsAssign(KeyBindings* bindings, GameSettings* settings, uint32_t action,
                       PlatformKey key);

/* Gives every action its default key again, in the settings too. */
void keyBindingsReset(KeyBindings* bindings, GameSettings* settings);
