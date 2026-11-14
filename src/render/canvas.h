#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * A canvas is an image in main memory that the renderer draws into with
 * simple shapes. The platform then shows the whole image at once. This
 * keeps the placeholder graphics of the first playable slice free of
 * shaders, which only arrive with the sprite renderer.
 *
 * Coordinates are in pixels from the top left corner. Shapes are clipped
 * to the canvas, and colours with an alpha below 255 are blended over
 * what is already there.
 */

typedef struct CanvasColor {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha;
} CanvasColor;

/* A screen point is measured in pixels from the top left corner of the screen. */
typedef struct ScreenPoint {
    float x;
    float y;
} ScreenPoint;

/* The pixels are rows of colours, so the bytes are red, green, blue and alpha in turn. */
typedef struct Canvas {
    CanvasColor* pixels;
    int width;
    int height;
} Canvas;

/*
 * Makes the canvas the given size, keeping the memory when the size does
 * not change. It returns false when memory runs out, and the canvas is
 * then empty. The canvas owns its pixels until canvasDestroy.
 */
bool canvasResize(Canvas* canvas, int width, int height);

/* Frees the pixels of the canvas. */
void canvasDestroy(Canvas* canvas);

/* Fills the whole canvas with one colour. */
void canvasClear(Canvas* canvas, CanvasColor color);

/* Fills the rectangle whose top left corner and size are given. */
void canvasFillRectangle(Canvas* canvas, float x, float y, float width, float height,
                         CanvasColor color);

/* Draws the border of a rectangle with the given thickness. */
void canvasOutlineRectangle(Canvas* canvas, float x, float y, float width, float height,
                            float thickness, CanvasColor color);

/* Fills a triangle. */
void canvasFillTriangle(Canvas* canvas, ScreenPoint first, ScreenPoint second, ScreenPoint third,
                        CanvasColor color);

/* Fills a circle. */
void canvasFillCircle(Canvas* canvas, ScreenPoint centre, float radius, CanvasColor color);

/* Draws a line of the given thickness between two points. */
void canvasDrawLine(Canvas* canvas, ScreenPoint from, ScreenPoint to, float thickness,
                    CanvasColor color);
