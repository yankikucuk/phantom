#include "render/canvas.h"

#include <math.h>
#include <stdlib.h>

bool canvasResize(Canvas* canvas, int width, int height) {
    if (canvas->pixels != NULL && canvas->width == width && canvas->height == height) {
        return true;
    }
    canvasDestroy(canvas);
    if (width <= 0 || height <= 0) {
        return false;
    }
    canvas->pixels = malloc(sizeof(CanvasColor) * (size_t)width * (size_t)height);
    if (canvas->pixels == NULL) {
        return false;
    }
    canvas->width = width;
    canvas->height = height;
    return true;
}

void canvasDestroy(Canvas* canvas) {
    free(canvas->pixels);
    *canvas = (Canvas){0};
}

void canvasClear(Canvas* canvas, CanvasColor color) {
    size_t count = (size_t)canvas->width * (size_t)canvas->height;
    for (size_t index = 0; index < count; index++) {
        canvas->pixels[index] = color;
    }
}

static uint8_t mix(uint8_t below, uint8_t above, unsigned alpha) {
    return (uint8_t)((below * (255 - alpha) + above * alpha + 127) / 255);
}

static void paint(CanvasColor* pixel, CanvasColor color) {
    if (color.alpha == 255) {
        *pixel = color;
        return;
    }
    pixel->red = mix(pixel->red, color.red, color.alpha);
    pixel->green = mix(pixel->green, color.green, color.alpha);
    pixel->blue = mix(pixel->blue, color.blue, color.alpha);
}

/* Converts an edge to the index of the first pixel whose centre lies past it, clipped. */
static int pixelEdge(float position, int limit) {
    int edge = (int)ceilf(position - 0.5F);
    if (edge < 0) {
        return 0;
    }
    return edge > limit ? limit : edge;
}

void canvasFillRectangle(Canvas* canvas, float x, float y, float width, float height,
                         CanvasColor color) {
    int left = pixelEdge(x, canvas->width);
    int right = pixelEdge(x + width, canvas->width);
    int top = pixelEdge(y, canvas->height);
    int bottom = pixelEdge(y + height, canvas->height);
    for (int row = top; row < bottom; row++) {
        CanvasColor* line = canvas->pixels + (size_t)row * (size_t)canvas->width;
        for (int column = left; column < right; column++) {
            paint(&line[column], color);
        }
    }
}

void canvasOutlineRectangle(Canvas* canvas, float x, float y, float width, float height,
                            float thickness, CanvasColor color) {
    canvasFillRectangle(canvas, x, y, width, thickness, color);
    canvasFillRectangle(canvas, x, y + height - thickness, width, thickness, color);
    canvasFillRectangle(canvas, x, y + thickness, thickness, height - 2 * thickness, color);
    canvasFillRectangle(canvas, x + width - thickness, y + thickness, thickness,
                        height - 2 * thickness, color);
}

/* Tells on which side of the line from a to b the point lies, as a signed area. */
static float edgeSide(ScreenPoint a, ScreenPoint b, float x, float y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}

void canvasFillTriangle(Canvas* canvas, ScreenPoint first, ScreenPoint second, ScreenPoint third,
                        CanvasColor color) {
    /* The corners are put in one winding order, so all three sides agree on the inside. */
    if (edgeSide(first, second, third.x, third.y) < 0) {
        ScreenPoint swap = second;
        second = third;
        third = swap;
    }
    int left = pixelEdge(fminf(first.x, fminf(second.x, third.x)), canvas->width);
    int right = pixelEdge(fmaxf(first.x, fmaxf(second.x, third.x)) + 1.0F, canvas->width);
    int top = pixelEdge(fminf(first.y, fminf(second.y, third.y)), canvas->height);
    int bottom = pixelEdge(fmaxf(first.y, fmaxf(second.y, third.y)) + 1.0F, canvas->height);
    for (int row = top; row < bottom; row++) {
        float centreY = (float)row + 0.5F;
        CanvasColor* line = canvas->pixels + (size_t)row * (size_t)canvas->width;
        for (int column = left; column < right; column++) {
            float centreX = (float)column + 0.5F;
            if (edgeSide(first, second, centreX, centreY) >= 0 &&
                edgeSide(second, third, centreX, centreY) >= 0 &&
                edgeSide(third, first, centreX, centreY) >= 0) {
                paint(&line[column], color);
            }
        }
    }
}

void canvasFillCircle(Canvas* canvas, ScreenPoint centre, float radius, CanvasColor color) {
    int top = pixelEdge(centre.y - radius, canvas->height);
    int bottom = pixelEdge(centre.y + radius, canvas->height);
    for (int row = top; row < bottom; row++) {
        float offsetY = (float)row + 0.5F - centre.y;
        float halfWidth = sqrtf(fmaxf(radius * radius - offsetY * offsetY, 0.0F));
        canvasFillRectangle(canvas, centre.x - halfWidth, (float)row, 2.0F * halfWidth, 1.0F,
                            color);
    }
}

void canvasDrawLine(Canvas* canvas, ScreenPoint from, ScreenPoint to, float thickness,
                    CanvasColor color) {
    float deltaX = to.x - from.x;
    float deltaY = to.y - from.y;
    float length = sqrtf(deltaX * deltaX + deltaY * deltaY);
    if (length < 0.001F) {
        return;
    }
    /* The line is a thin rectangle, drawn as two triangles. */
    float sideX = -deltaY / length * thickness / 2.0F;
    float sideY = deltaX / length * thickness / 2.0F;
    ScreenPoint corners[4] = {
        {from.x + sideX, from.y + sideY},
        {to.x + sideX, to.y + sideY},
        {to.x - sideX, to.y - sideY},
        {from.x - sideX, from.y - sideY},
    };
    canvasFillTriangle(canvas, corners[0], corners[1], corners[2], color);
    canvasFillTriangle(canvas, corners[0], corners[2], corners[3], color);
}
