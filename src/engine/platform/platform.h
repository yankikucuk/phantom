#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The platform layer owns the window, the GPU device, input events and
 * the clock, graphics.h draws through it and audioOutput.h plays sound. It
 * is the only part of the engine that uses SDL, so the rest of the engine
 * depends on these three interfaces alone.
 */
typedef struct Platform Platform;

/* The engine reads these keys, and the interface layer binds them to actions. */
typedef enum PlatformKey {
    PLATFORM_KEY_LEFT,
    PLATFORM_KEY_RIGHT,
    PLATFORM_KEY_UP,
    PLATFORM_KEY_DOWN,
    PLATFORM_KEY_SHIFT,
    PLATFORM_KEY_ESCAPE,
    PLATFORM_KEY_F5,
    PLATFORM_KEY_F9,
    PLATFORM_KEY_SPACE,
    /* The keys below serve the map editor's text fields and shortcuts. */
    PLATFORM_KEY_BACKSPACE,
    PLATFORM_KEY_DELETE,
    PLATFORM_KEY_ENTER,
    PLATFORM_KEY_TAB,
    PLATFORM_KEY_HOME,
    PLATFORM_KEY_END,
    PLATFORM_KEY_N,
    PLATFORM_KEY_O,
    PLATFORM_KEY_S,
    PLATFORM_KEY_Y,
    PLATFORM_KEY_Z,
    PLATFORM_KEY_C,
    /* The rest of the keyboard, which key bindings may name: letters, digits and function keys. */
    PLATFORM_KEY_A,
    PLATFORM_KEY_B,
    PLATFORM_KEY_D,
    PLATFORM_KEY_E,
    PLATFORM_KEY_F,
    PLATFORM_KEY_G,
    PLATFORM_KEY_H,
    PLATFORM_KEY_I,
    PLATFORM_KEY_J,
    PLATFORM_KEY_K,
    PLATFORM_KEY_L,
    PLATFORM_KEY_M,
    PLATFORM_KEY_P,
    PLATFORM_KEY_Q,
    PLATFORM_KEY_R,
    PLATFORM_KEY_T,
    PLATFORM_KEY_U,
    PLATFORM_KEY_V,
    PLATFORM_KEY_W,
    PLATFORM_KEY_X,
    PLATFORM_KEY_DIGIT0,
    PLATFORM_KEY_DIGIT1,
    PLATFORM_KEY_DIGIT2,
    PLATFORM_KEY_DIGIT3,
    PLATFORM_KEY_DIGIT4,
    PLATFORM_KEY_DIGIT5,
    PLATFORM_KEY_DIGIT6,
    PLATFORM_KEY_DIGIT7,
    PLATFORM_KEY_DIGIT8,
    PLATFORM_KEY_DIGIT9,
    PLATFORM_KEY_F1,
    PLATFORM_KEY_F2,
    PLATFORM_KEY_F3,
    PLATFORM_KEY_F4,
    PLATFORM_KEY_F6,
    PLATFORM_KEY_F7,
    PLATFORM_KEY_F8,
    PLATFORM_KEY_F10,
    PLATFORM_KEY_F11,
    PLATFORM_KEY_F12,
    PLATFORM_KEY_CONTROL,
    PLATFORM_KEY_ALT,
    PLATFORM_KEY_PAGE_UP,
    PLATFORM_KEY_PAGE_DOWN,
    /*
     * The key that shortcuts are held with: Command on macOS and Control on
     * Windows and Linux, either the left or the right one.
     */
    PLATFORM_KEY_SHORTCUT,
    PLATFORM_KEY_COUNT,
} PlatformKey;

enum {
    /* The bytes of text that one frame of input holds, with its terminating zero. */
    PLATFORM_TEXT_CAPACITY = 64,
};

/*
 * The input of one frame. Positions are in window coordinates, measured
 * from the top left corner, which are the coordinates of
 * platformWindowSize. The pressed and released flags only describe what
 * happened since the previous call to platformPollEvents.
 */
typedef struct PlatformInput {
    float mouseX;
    float mouseY;
    bool mouseInWindow;
    bool leftDown;
    bool leftPressed;
    bool leftReleased;
    bool rightPressed;
    bool rightDown;
    bool middleDown;
    /* How far the mouse wheel turned since the previous call, positive away from the user. */
    float wheel;
    /* The text typed since the previous call in UTF-8, while text input is on. */
    char text[PLATFORM_TEXT_CAPACITY];
    /* The keys held down now. */
    bool keys[PLATFORM_KEY_COUNT];
    /* The keys pressed since the previous call, without the repeats of a held key. */
    bool keysPressed[PLATFORM_KEY_COUNT];
} PlatformInput;

/*
 * Returns the name of the key as players read it and settings files write
 * it, such as "A", "F10" or "Page Up".
 */
const char* platformKeyName(PlatformKey key);

/* Returns the key of the name that platformKeyName gives, or -1 for a name of no key. */
int32_t platformKeyNamed(const char* name);

/*
 * Opens a resizable window with the given title and size in window
 * coordinates, and connects it to a GPU device with the pipelines of
 * graphics.h. It returns NULL and prints the reason when that fails. The
 * caller owns the result and releases it with platformDestroy.
 */
Platform* platformCreate(const char* title, int width, int height);

/*
 * Connects to a GPU device without a window, so that frames are drawn into
 * an offscreen image of the given size in pixels, which graphicsReadFrame
 * returns. This serves headless frame dumps and tests. It returns NULL and
 * prints the reason when no device is available.
 */
Platform* platformCreateOffscreen(int width, int height);

/*
 * Releases everything that platformCreate or platformCreateOffscreen made.
 * Several platforms may live at once, such as a window and an offscreen
 * platform that draws a thumbnail; SDL is shut down only when the last of
 * them is destroyed. Platforms are created and destroyed on the main
 * thread.
 */
void platformDestroy(Platform* platform);

/*
 * Handles the pending input events and updates the input. It returns false
 * once the player has asked to close the window.
 */
bool platformPollEvents(Platform* platform, PlatformInput* input);

/*
 * Starts and stops the delivery of typed text into PlatformInput.text, as
 * a text field gains and loses the focus. While it is on, the system may
 * show its input method for languages that compose their characters.
 */
void platformStartTextInput(Platform* platform);
void platformStopTextInput(Platform* platform);

/* Returns a monotonic clock reading in nanoseconds. */
uint64_t platformNanoseconds(void);

/* Lets the thread sleep for at least the milliseconds, so a waiting loop leaves the processor. */
void platformSleep(uint32_t milliseconds);

/*
 * Writes the folder where the game may keep the player's own files, such
 * as saved games, ending in a path separator, and creates it when needed.
 * The folder belongs to the user and lies outside the game's own folder,
 * for example in Application Support on macOS and in AppData on Windows.
 * The environment variable PHANTOM_USER_FOLDER, when set and not empty,
 * names another folder instead, which the tests use so that they never
 * touch the files of the person running them. It returns false and prints
 * the reason when there is none or it does not fit the buffer.
 */
bool platformUserFolder(const char* gameTitle, char* folder, size_t capacity);

/* Writes the current size of the window in window coordinates. */
void platformWindowSize(const Platform* platform, int* width, int* height);

/*
 * Returns how many pixels of the window's drawable lie along one unit of
 * window coordinates, such as 2 on a high-density display. An offscreen
 * platform draws in its own pixels and returns 1.
 */
float platformPixelDensity(const Platform* platform);
