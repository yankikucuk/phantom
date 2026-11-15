#include "engine/terrain/roadCurve.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

enum {
    /* Each piece of the curve between two points is walked in this many straight steps. */
    STEPS_PER_PIECE = 16,
};

/* Points closer than this to their predecessor are the same point. */
static const float SAME_POINT = 0.0001F;

static float distanceBetween(CurvePoint first, CurvePoint second) {
    return hypotf(second.x - first.x, second.y - first.y);
}

/* Copies the points that lie apart from their predecessor and returns how many there are. */
static uint32_t distinctPoints(const CurvePoint* points, uint32_t count, CurvePoint* distinct) {
    uint32_t kept = 0;
    for (uint32_t number = 0; number < count; number++) {
        if (kept == 0 || distanceBetween(distinct[kept - 1], points[number]) > SAME_POINT) {
            distinct[kept++] = points[number];
        }
    }
    return kept;
}

/* Returns the point that lies at the parameter between two points with their knots. */
static CurvePoint blend(CurvePoint first, CurvePoint second, float firstKnot, float secondKnot,
                        float parameter) {
    float share = (parameter - firstKnot) / (secondKnot - firstKnot);
    return (CurvePoint){first.x + (second.x - first.x) * share,
                        first.y + (second.y - first.y) * share};
}

/*
 * Returns the point of a piece of the curve, from its second control point
 * at the share 0 to its third at 1, by the pyramid of blends of Barry and
 * Goldman. The knots lie apart by the square root of the distance between
 * the points, which is what makes the spline centripetal.
 */
static CurvePoint piecePoint(const CurvePoint controls[4], float share) {
    float knots[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    for (int number = 1; number < 4; number++) {
        knots[number] =
            knots[number - 1] + sqrtf(distanceBetween(controls[number - 1], controls[number]));
    }
    float parameter = knots[1] + (knots[2] - knots[1]) * share;
    CurvePoint first = blend(controls[0], controls[1], knots[0], knots[1], parameter);
    CurvePoint second = blend(controls[1], controls[2], knots[1], knots[2], parameter);
    CurvePoint third = blend(controls[2], controls[3], knots[2], knots[3], parameter);
    CurvePoint left = blend(first, second, knots[0], knots[2], parameter);
    CurvePoint right = blend(second, third, knots[1], knots[3], parameter);
    return blend(left, right, knots[1], knots[2], parameter);
}

/*
 * Fills the four control points of the piece that starts at the point of
 * the number. Beyond the ends, the neighbour of an end is mirrored through
 * it, so the curve leaves its ends heading toward their neighbours.
 */
static void pieceControls(const CurvePoint* points, uint32_t count, uint32_t piece,
                          CurvePoint controls[4]) {
    controls[1] = points[piece];
    controls[2] = points[piece + 1];
    controls[0] = piece > 0 ? points[piece - 1]
                            : (CurvePoint){2.0F * points[0].x - points[1].x,
                                           2.0F * points[0].y - points[1].y};
    controls[3] = piece + 2 < count
                      ? points[piece + 2]
                      : (CurvePoint){2.0F * points[count - 1].x - points[count - 2].x,
                                     2.0F * points[count - 1].y - points[count - 2].y};
}

/*
 * The state of a walk along the curve that writes a point every spacing:
 * how far the walk has come, where the next point is due, and the points
 * written so far.
 */
typedef struct CurveWalk {
    float spacing;
    float walked;
    float nextDue;
    CurvePoint* samples;
    uint32_t written;
    uint32_t capacity;
} CurveWalk;

static void writeSample(CurveWalk* walk, CurvePoint point) {
    if (walk->samples != NULL && walk->written < walk->capacity) {
        walk->samples[walk->written] = point;
    }
    walk->written++;
}

/* Walks one straight step of the curve and writes every point that falls due on it. */
static void walkStep(CurveWalk* walk, CurvePoint from, CurvePoint to) {
    float length = distanceBetween(from, to);
    while (length > 0.0F && walk->nextDue <= walk->walked + length) {
        float share = (walk->nextDue - walk->walked) / length;
        writeSample(
            walk, (CurvePoint){from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share});
        walk->nextDue += walk->spacing;
    }
    walk->walked += length;
}

/*
 * Walks the whole curve through distinct points in straight steps. With a
 * spacing it writes the points that fall due, and it returns the length.
 */
static float walkCurve(const CurvePoint* points, uint32_t count, CurveWalk* walk) {
    CurvePoint previous = points[0];
    for (uint32_t piece = 0; piece + 1 < count; piece++) {
        CurvePoint controls[4];
        pieceControls(points, count, piece, controls);
        for (int step = 1; step <= STEPS_PER_PIECE; step++) {
            CurvePoint next = step == STEPS_PER_PIECE
                                  ? controls[2]
                                  : piecePoint(controls, (float)step / (float)STEPS_PER_PIECE);
            walkStep(walk, previous, next);
            previous = next;
        }
    }
    return walk->walked;
}

uint32_t roadCurveSample(const CurvePoint* points, uint32_t count, float spacing,
                         CurvePoint* samples, uint32_t capacity) {
    CurvePoint* distinct = count > 0 ? malloc(sizeof(CurvePoint) * count) : NULL;
    uint32_t kept = distinct != NULL ? distinctPoints(points, count, distinct) : 0;
    if (kept < 2 || spacing <= 0.0F) {
        free(distinct);
        return 0;
    }
    CurveWalk walk = {spacing, 0.0F, 0.0F, samples, 0, capacity};
    float length = walkCurve(distinct, kept, &walk);
    /* The last point is the curve's end, also when a point fell due just short of it. */
    bool endWritten = walk.written > 0 && walk.nextDue - spacing >= length - SAME_POINT;
    if (endWritten) {
        walk.written--;
    }
    writeSample(&walk, distinct[kept - 1]);
    free(distinct);
    return walk.written < capacity ? walk.written : capacity;
}

float roadCurveLength(const CurvePoint* points, uint32_t count) {
    CurvePoint* distinct = count > 0 ? malloc(sizeof(CurvePoint) * count) : NULL;
    uint32_t kept = distinct != NULL ? distinctPoints(points, count, distinct) : 0;
    float length = 0.0F;
    if (kept >= 2) {
        /* A spacing beyond any length writes nothing; the walk only measures. */
        CurveWalk walk = {INFINITY, 0.0F, INFINITY, NULL, 0, 0};
        length = walkCurve(distinct, kept, &walk);
    }
    free(distinct);
    return length;
}
