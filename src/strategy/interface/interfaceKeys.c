#include "strategy/interface/interfaceKeys.h"

const KeyAction INTERFACE_ACTIONS[INTERFACE_ACTION_COUNT] = {
    [INTERFACE_ACTION_SCROLL_LEFT] = {"scrollLeft", "Scroll left", PLATFORM_KEY_LEFT},
    [INTERFACE_ACTION_SCROLL_RIGHT] = {"scrollRight", "Scroll right", PLATFORM_KEY_RIGHT},
    [INTERFACE_ACTION_SCROLL_UP] = {"scrollUp", "Scroll up", PLATFORM_KEY_UP},
    [INTERFACE_ACTION_SCROLL_DOWN] = {"scrollDown", "Scroll down", PLATFORM_KEY_DOWN},
    [INTERFACE_ACTION_ADD_TO_SELECTION] = {"addToSelection", "Add to the selection",
                                           PLATFORM_KEY_SHIFT},
    [INTERFACE_ACTION_ATTACK_MOVE] = {"attackMove", "Attack move", PLATFORM_KEY_A},
    [INTERFACE_ACTION_FORMATION] = {"formation", "Move in formation", PLATFORM_KEY_ALT},
    [INTERFACE_ACTION_QUICK_SAVE] = {"quickSave", "Quick save", PLATFORM_KEY_F5},
    [INTERFACE_ACTION_QUICK_LOAD] = {"quickLoad", "Quick load", PLATFORM_KEY_F9},
    [INTERFACE_ACTION_GAME_MENU] = {"gameMenu", "Game menu", PLATFORM_KEY_F10},
    [INTERFACE_ACTION_SKIP] = {"skip", "Skip a cut-scene", PLATFORM_KEY_SPACE},
    [INTERFACE_ACTION_NEXT_TAB] = {"nextTab", "Next sidebar tab", PLATFORM_KEY_TAB},
    [INTERFACE_ACTION_CHAT] = {"chat", "Chat", PLATFORM_KEY_ENTER},
};

int32_t interfaceReplayViewpoint(const PlatformInput* input, const KeyBindings* bindings,
                                 uint32_t playerCount) {
    int32_t chosen = -1;
    for (uint32_t digit = 0; digit <= 9 && digit <= playerCount; digit++) {
        PlatformKey key = (PlatformKey)(PLATFORM_KEY_DIGIT0 + digit);
        if (input->keysPressed[key] && !interfaceKeyIsBound(bindings, key)) {
            chosen = (int32_t)digit;
        }
    }
    return chosen;
}

bool interfaceKeyIsBound(const KeyBindings* bindings, PlatformKey key) {
    for (uint32_t action = 0; action < INTERFACE_ACTION_COUNT; action++) {
        if (interfaceKey(bindings, (InterfaceAction)action) == key) {
            return true;
        }
    }
    return false;
}

PlatformKey interfaceKey(const KeyBindings* bindings, InterfaceAction action) {
    if (bindings == NULL || (uint32_t)action >= bindings->count) {
        return INTERFACE_ACTIONS[action].defaultKey;
    }
    return keyBindingsKey(bindings, (uint32_t)action);
}
