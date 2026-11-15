/*
 * Tests the curve that roads follow. Points on a line give points on that
 * line, evenly spaced, ending exactly at the last point. The curve passes
 * through every point that was laid. Points that lie unevenly apart on a
 * line never make the curve run backwards, which a uniform Catmull-Rom
 * spline does and the centripetal one does not. Points on a circle give
 * the circle's length, points on top of each other count once, and fewer
 * than two distinct points give no curve.
 */

#include "engine/terrain/roadCurve.h"
#include "check.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

enum {
    CAPACITY = 4096,
};

static CurvePoint samples[CAPACITY];

static bool near(float first, float second, float tolerance) {
    return fabsf(first - second) <= tolerance;
}

static void testStraightLine(void) {
    CurvePoint line[] = {{0.0F, 0.0F}, {5.0F, 0.0F}, {10.5F, 0.0F}};
    uint32_t count = roadCurveSample(line, 3, 1.0F, samples, CAPACITY);
    /* Eleven steps of one and a last half step. */
    CHECK(count == 12);
    for (uint32_t number = 0; number < count; number++) {
        CHECK(near(samples[number].y, 0.0F, 0.0001F));
        float expected = number + 1 < count ? (float)number : 10.5F;
        CHECK(near(samples[number].x, expected, 0.01F));
    }
    CHECK(samples[count - 1].x == 10.5F);
    CHECK(near(roadCurveLength(line, 3), 10.5F, 0.001F));
}

static void testThroughEveryPoint(void) {
    CurvePoint points[] = {{0.0F, 0.0F}, {4.0F, 3.0F}, {8.0F, 0.0F}, {12.0F, 5.0F}, {13.0F, 5.5F}};
    uint32_t count = roadCurveSample(points, 5, 0.05F, samples, CAPACITY);
    CHECK(count > 100);
    for (uint32_t point = 0; point < 5; point++) {
        float nearest = INFINITY;
        for (uint32_t number = 0; number < count; number++) {
            float distance =
                hypotf(samples[number].x - points[point].x, samples[number].y - points[point].y);
            nearest = distance < nearest ? distance : nearest;
        }
        CHECK(nearest < 0.03F);
    }
    /* The points follow each other at the spacing along the curve. */
    for (uint32_t number = 1; number + 1 < count; number++) {
        float step = hypotf(samples[number].x - samples[number - 1].x,
                            samples[number].y - samples[number - 1].y);
        CHECK(near(step, 0.05F, 0.002F));
    }
}

static void testNoBacktracking(void) {
    CurvePoint points[] = {{0.0F, 0.0F}, {0.4F, 0.0F}, {10.0F, 0.0F}, {10.3F, 0.0F}};
    uint32_t count = roadCurveSample(points, 4, 0.02F, samples, CAPACITY);
    CHECK(count > 0);
    for (uint32_t number = 1; number < count; number++) {
        CHECK(samples[number].x > samples[number - 1].x);
        CHECK(samples[number].x >= 0.0F && samples[number].x <= 10.3F);
    }
}

static void testCircle(void) {
    CurvePoint arc[13];
    for (int number = 0; number < 13; number++) {
        float angle = (float)number * 3.14159265F / 12.0F;
        arc[number] = (CurvePoint){5.0F * cosf(angle), 5.0F * sinf(angle)};
    }
    /* Half a circle of radius five. */
    CHECK(near(roadCurveLength(arc, 13), 5.0F * 3.14159265F, 0.05F));
}

static void testDegenerate(void) {
    CurvePoint repeated[] = {{2.0F, 2.0F}, {2.0F, 2.0F}, {4.0F, 2.0F}, {4.0F, 2.0F}};
    CHECK(near(roadCurveLength(repeated, 4), 2.0F, 0.001F));
    CHECK(roadCurveSample(repeated, 4, 0.5F, samples, CAPACITY) == 5);
    CurvePoint single[] = {{1.0F, 1.0F}, {1.0F, 1.0F}};
    CHECK(roadCurveSample(single, 2, 0.5F, samples, CAPACITY) == 0);
    CHECK(roadCurveLength(single, 2) == 0.0F);
    CHECK(roadCurveSample(repeated, 4, 0.5F, samples, 3) == 3);
}

int main(void) {
    testStraightLine();
    testThroughEveryPoint();
    testNoBacktracking();
    testCircle();
    testDegenerate();
    return EXIT_SUCCESS;
}
