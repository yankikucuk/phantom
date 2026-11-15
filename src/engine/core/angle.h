#pragma once

#include "engine/core/fixedPoint.h"

#include <stdint.h>

/*
 * An angle measured in 65536 steps per full turn. Zero points along the
 * positive x axis, and angles grow toward the positive y axis. Because the
 * type is an unsigned 16-bit integer, adding and subtracting angles wraps
 * around the full turn automatically.
 */
typedef uint16_t Angle;

enum {
    ANGLE_QUARTER_TURN = 16384,
    ANGLE_HALF_TURN = 32768,
};

/* Returns the sine of an angle as a fixed-point value between -1 and 1. */
Fixed angleSine(Angle angle);

/* Returns the cosine of an angle as a fixed-point value between -1 and 1. */
Fixed angleCosine(Angle angle);

/*
 * Returns the angle of the vector from the origin to (x, y), which is the
 * direction a unit faces when it moves along that vector. The zero vector
 * gives the angle 0. The result is within a few steps of the exact angle.
 */
Angle angleOfVector(Fixed x, Fixed y);

/*
 * Returns the signed turn from one angle to another along the shorter
 * way, between -32768 and 32767 steps.
 */
int32_t angleDifference(Angle from, Angle to);
