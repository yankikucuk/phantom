#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * The platform layer owns the window, the GPU device, input events and
 * the clock. It is the only part of the engine that uses SDL, so the rest
 * of the engine depends on this interface alone.
 */
typedef struct Platform Platform;

/* A colour with red, green, blue and alpha channels between 0 and 1. */
typedef struct PlatformColor {
    float red;
    float green;
    float blue;
    float alpha;
} PlatformColor;

/* A filled rectangle in window pixels, measured from the top left corner. */
typedef struct PlatformRectangle {
    float x;
    float y;
    float width;
    float height;
    PlatformColor color;
} PlatformRectangle;

enum {
    /* The largest number of rectangles that one frame can draw. */
    PLATFORM_MAX_RECTANGLES = 256,
};

/*
 * Opens a resizable window with the given title and size in pixels, and
 * connects it to a GPU device. It returns NULL and prints the reason when
 * that fails. The caller owns the result and releases it with
 * platformDestroy.
 */
Platform* platformCreate(const char* title, int width, int height);

/* Closes the window and releases everything that platformCreate made. */
void platformDestroy(Platform* platform);

/*
 * Handles the pending input events. It returns false once the player has
 * asked to close the window.
 */
bool platformPollEvents(Platform* platform);

/* Returns a monotonic clock reading in nanoseconds. */
uint64_t platformNanoseconds(void);

/* Writes the current size of the window's drawable area in pixels. */
void platformDrawableSize(const Platform* platform, int* width, int* height);

/*
 * Draws one frame: it clears the window to the given colour and then
 * fills the rectangles in order. Rectangles beyond PLATFORM_MAX_RECTANGLES
 * are ignored. The call waits for the display when the GPU is ahead, so
 * frames are presented at the refresh rate of the display.
 */
void platformPresent(Platform* platform, PlatformColor clearColor,
                     const PlatformRectangle* rectangles, uint32_t rectangleCount);
