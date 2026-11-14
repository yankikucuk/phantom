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
    PLATFORM_KEY_COUNT,
} PlatformKey;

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
    /* The keys held down now. */
    bool keys[PLATFORM_KEY_COUNT];
    /* The keys pressed since the previous call, without the repeats of a held key. */
    bool keysPressed[PLATFORM_KEY_COUNT];
} PlatformInput;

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

/* Releases everything that platformCreate or platformCreateOffscreen made. */
void platformDestroy(Platform* platform);

/*
 * Handles the pending input events and updates the input. It returns false
 * once the player has asked to close the window.
 */
bool platformPollEvents(Platform* platform, PlatformInput* input);

/* Returns a monotonic clock reading in nanoseconds. */
uint64_t platformNanoseconds(void);

/*
 * Writes the folder where the game may keep the player's own files, such
 * as saved games, ending in a path separator, and creates it when needed.
 * The folder belongs to the user and lies outside the game's own folder,
 * for example in Application Support on macOS and in AppData on Windows.
 * It returns false and prints the reason when there is none or it does
 * not fit the buffer.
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
