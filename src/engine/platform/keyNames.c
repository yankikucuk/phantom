#include "engine/platform/platform.h"

#include <string.h>

/*
 * The names of the keys as players read them and settings files write
 * them: letters and digits as themselves, function keys as F1 to F12, and
 * the others by their English names. The table has one name for every key.
 */
static const char* const KEY_NAMES[PLATFORM_KEY_COUNT] = {
    [PLATFORM_KEY_LEFT] = "Left",
    [PLATFORM_KEY_RIGHT] = "Right",
    [PLATFORM_KEY_UP] = "Up",
    [PLATFORM_KEY_DOWN] = "Down",
    [PLATFORM_KEY_SHIFT] = "Shift",
    [PLATFORM_KEY_ESCAPE] = "Escape",
    [PLATFORM_KEY_F5] = "F5",
    [PLATFORM_KEY_F9] = "F9",
    [PLATFORM_KEY_SPACE] = "Space",
    [PLATFORM_KEY_BACKSPACE] = "Backspace",
    [PLATFORM_KEY_DELETE] = "Delete",
    [PLATFORM_KEY_ENTER] = "Enter",
    [PLATFORM_KEY_TAB] = "Tab",
    [PLATFORM_KEY_HOME] = "Home",
    [PLATFORM_KEY_END] = "End",
    [PLATFORM_KEY_N] = "N",
    [PLATFORM_KEY_O] = "O",
    [PLATFORM_KEY_S] = "S",
    [PLATFORM_KEY_Y] = "Y",
    [PLATFORM_KEY_Z] = "Z",
    [PLATFORM_KEY_C] = "C",
    [PLATFORM_KEY_A] = "A",
    [PLATFORM_KEY_B] = "B",
    [PLATFORM_KEY_D] = "D",
    [PLATFORM_KEY_E] = "E",
    [PLATFORM_KEY_F] = "F",
    [PLATFORM_KEY_G] = "G",
    [PLATFORM_KEY_H] = "H",
    [PLATFORM_KEY_I] = "I",
    [PLATFORM_KEY_J] = "J",
    [PLATFORM_KEY_K] = "K",
    [PLATFORM_KEY_L] = "L",
    [PLATFORM_KEY_M] = "M",
    [PLATFORM_KEY_P] = "P",
    [PLATFORM_KEY_Q] = "Q",
    [PLATFORM_KEY_R] = "R",
    [PLATFORM_KEY_T] = "T",
    [PLATFORM_KEY_U] = "U",
    [PLATFORM_KEY_V] = "V",
    [PLATFORM_KEY_W] = "W",
    [PLATFORM_KEY_X] = "X",
    [PLATFORM_KEY_DIGIT0] = "0",
    [PLATFORM_KEY_DIGIT1] = "1",
    [PLATFORM_KEY_DIGIT2] = "2",
    [PLATFORM_KEY_DIGIT3] = "3",
    [PLATFORM_KEY_DIGIT4] = "4",
    [PLATFORM_KEY_DIGIT5] = "5",
    [PLATFORM_KEY_DIGIT6] = "6",
    [PLATFORM_KEY_DIGIT7] = "7",
    [PLATFORM_KEY_DIGIT8] = "8",
    [PLATFORM_KEY_DIGIT9] = "9",
    [PLATFORM_KEY_F1] = "F1",
    [PLATFORM_KEY_F2] = "F2",
    [PLATFORM_KEY_F3] = "F3",
    [PLATFORM_KEY_F4] = "F4",
    [PLATFORM_KEY_F6] = "F6",
    [PLATFORM_KEY_F7] = "F7",
    [PLATFORM_KEY_F8] = "F8",
    [PLATFORM_KEY_F10] = "F10",
    [PLATFORM_KEY_F11] = "F11",
    [PLATFORM_KEY_F12] = "F12",
    [PLATFORM_KEY_CONTROL] = "Control",
    [PLATFORM_KEY_ALT] = "Alt",
    [PLATFORM_KEY_PAGE_UP] = "Page Up",
    [PLATFORM_KEY_PAGE_DOWN] = "Page Down",
    [PLATFORM_KEY_SHORTCUT] = "Shortcut",
};

const char* platformKeyName(PlatformKey key) {
    return key >= 0 && key < PLATFORM_KEY_COUNT ? KEY_NAMES[key] : "";
}

int32_t platformKeyNamed(const char* name) {
    for (int32_t key = 0; key < PLATFORM_KEY_COUNT; key++) {
        if (strcmp(KEY_NAMES[key], name) == 0) {
            return key;
        }
    }
    return -1;
}
