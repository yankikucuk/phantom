#include "phantom/fixed.h"

#include "engine/core/fixedPoint.h"

/*
 * The public fixed-point functions are the engine's own, so a game's
 * simulation code computes exactly what the engine computes.
 */
_Static_assert(PHANTOM_FIXED_FRACTION_BITS == FIXED_FRACTION_BITS,
               "the public fixed point must match the engine's");

PhantomFixed phantomFixedFromInt(int32_t value) {
    return fixedFromInt(value);
}

PhantomFixed phantomFixedFromRatio(int32_t numerator, int32_t denominator) {
    return fixedFromRatio(numerator, denominator);
}

int32_t phantomFixedFloor(PhantomFixed value) {
    return fixedFloor(value);
}

PhantomFixed phantomFixedMultiply(PhantomFixed first, PhantomFixed second) {
    return fixedMultiply(first, second);
}

PhantomFixed phantomFixedDivide(PhantomFixed dividend, PhantomFixed divisor) {
    return fixedDivide(dividend, divisor);
}

PhantomFixed phantomFixedSquareRoot(PhantomFixed value) {
    return fixedSquareRoot(value);
}

PhantomFixed phantomFixedLength(PhantomFixed x, PhantomFixed y) {
    return fixedLength(x, y);
}
