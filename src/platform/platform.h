#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * The platform layer owns the window, the GPU device, input events and
 * the clock. It is the only part of the engine that uses SDL, so the rest
 * of the engine depends on this interface alone.
 */
typedef struct Platform Platform;

/* The engine reads these keys, and the interface layer binds them to actions. */
typedef enum PlatformKey {
    PLATFORM_KEY_LEFT,
    PLATFORM_KEY_RIGHT,
    PLATFORM_KEY_UP,
    PLATFORM_KEY_DOWN,
    PLATFORM_KEY_SHIFT,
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
    bool keys[PLATFORM_KEY_COUNT];
} PlatformInput;

/*
 * Opens a resizable window with the given title and size in window
 * coordinates, and connects it to a GPU device. It returns NULL and prints
 * the reason when that fails. The caller owns the result and releases it
 * with platformDestroy.
 */
Platform* platformCreate(const char* title, int width, int height);

/* Closes the window and releases everything that platformCreate made. */
void platformDestroy(Platform* platform);

/*
 * Handles the pending input events and updates the input. It returns false
 * once the player has asked to close the window.
 */
bool platformPollEvents(Platform* platform, PlatformInput* input);

/* Returns a monotonic clock reading in nanoseconds. */
uint64_t platformNanoseconds(void);

/* Writes the current size of the window in window coordinates. */
void platformWindowSize(const Platform* platform, int* width, int* height);

/*
 * Shows an image that fills the window. The pixels are rows of red, green,
 * blue and alpha bytes from the top left corner, and the image is scaled to
 * the drawable size of the window. The call waits for the display when the
 * GPU is ahead, so frames are presented at the refresh rate of the display.
 */
void platformPresentImage(Platform* platform, const uint8_t* pixels, int width, int height);
