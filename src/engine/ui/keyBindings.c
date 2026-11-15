#include "engine/ui/keyBindings.h"

void keyBindingsResolve(KeyBindings* bindings, const KeyAction* actions, uint32_t count,
                        const GameSettings* settings) {
    bindings->actions = actions;
    bindings->count = count < KEY_BINDINGS_MAX_ACTIONS ? count : KEY_BINDINGS_MAX_ACTIONS;
    for (uint32_t action = 0; action < bindings->count; action++) {
        PlatformKey key = actions[action].defaultKey;
        const char* bound =
            settings != NULL ? settingsBinding(settings, actions[action].name) : NULL;
        int32_t named = bound != NULL ? platformKeyNamed(bound) : -1;
        if (named >= 0 && keyBindingsAllows((PlatformKey)named)) {
            key = (PlatformKey)named;
        }
        bindings->keys[action] = key;
    }
}

PlatformKey keyBindingsKey(const KeyBindings* bindings, uint32_t action) {
    return bindings->keys[action];
}

bool keyBindingsAllows(PlatformKey key) {
    return key >= 0 && key < PLATFORM_KEY_COUNT && key != PLATFORM_KEY_ESCAPE &&
           key != PLATFORM_KEY_SHORTCUT;
}

/* Writes the action's key into the settings by name. */
static void remember(const KeyBindings* bindings, GameSettings* settings, uint32_t action) {
    settingsBind(settings, bindings->actions[action].name, platformKeyName(bindings->keys[action]));
}

void keyBindingsAssign(KeyBindings* bindings, GameSettings* settings, uint32_t action,
                       PlatformKey key) {
    if (action >= bindings->count || !keyBindingsAllows(key)) {
        return;
    }
    PlatformKey previous = bindings->keys[action];
    for (uint32_t other = 0; other < bindings->count; other++) {
        if (other != action && bindings->keys[other] == key) {
            bindings->keys[other] = previous;
            remember(bindings, settings, other);
        }
    }
    bindings->keys[action] = key;
    remember(bindings, settings, action);
}

void keyBindingsReset(KeyBindings* bindings, GameSettings* settings) {
    for (uint32_t action = 0; action < bindings->count; action++) {
        bindings->keys[action] = bindings->actions[action].defaultKey;
        remember(bindings, settings, action);
    }
}
