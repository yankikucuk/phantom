#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * These are the camera views of spritesAndViews.md. The front view faces
 * north, so the grid appears as squares, and the isometric view is turned
 * by 45 degrees, so the grid appears as diamonds.
 */
typedef enum ViewProjection {
    VIEW_FRONT,
    VIEW_ISOMETRIC,
} ViewProjection;

/* The view settings say how a game is seen, and only drawing and input read them. */
typedef struct ViewDefinition {
    ViewProjection projection;
    /* The pitch is the angle at which the camera looks down, in whole degrees. */
    uint32_t pitchDegrees;
    /* This is the width of one cell on the screen at a pixel scale of one. */
    uint32_t pixelsPerCell;
    /*
     * The light that falls on the world, red, green and blue, in percent,
     * which multiplies the ground and the lit sprites; 100 is the light
     * that the art was rendered in, and less darkens the world, as at
     * dusk. Zero in every channel stands for the default of 100, so a view
     * made without it looks as before.
     */
    uint16_t ambientPercent[3];
} ViewDefinition;

/* Reads the Lua name of a projection, "front" or "isometric"; returns false for any other. */
bool viewParseProjection(const char* name, ViewProjection* projection);
