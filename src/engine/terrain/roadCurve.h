#pragma once

#include <stdint.h>

/*
 * The smooth curve that a road, a track or any other band on the ground
 * follows through the points that an author laid. The curve is a
 * centripetal Catmull-Rom spline (Yuksel, Schaefer and Keyser, "On the
 * parameterization of Catmull-Rom curves", 2009): it passes through every
 * point, so the author's points stay where they were laid, and unlike the
 * uniform spline it neither loops nor overshoots where the points lie
 * unevenly apart. docs/decisions/tenthMilestoneDrawing.md weighs it
 * against the other curves.
 *
 * Only drawing and the map editor use it, so it works in floating point.
 */

/* A point on the ground in world units. */
typedef struct CurvePoint {
    float x;
    float y;
} CurvePoint;

/*
 * Walks the curve through the points and writes points along it every
 * spacing of its length, measured along the curve, from the first point
 * to the last, which are both written; the last step is shorter when the
 * length is no whole number of steps. Points that lie on top of their
 * predecessor are skipped. It writes at most the capacity of points and
 * returns how many it wrote, which is 0 when fewer than two points lie
 * apart.
 */
uint32_t roadCurveSample(const CurvePoint* points, uint32_t count, float spacing,
                         CurvePoint* samples, uint32_t capacity);

/*
 * Returns the length of the curve through the points, measured along it
 * as finely as roadCurveSample walks it.
 */
float roadCurveLength(const CurvePoint* points, uint32_t count);
