#include "engine/core/fixedPoint.h"

static Fixed saturate(int64_t value) {
    if (value > FIXED_MAX) {
        return FIXED_MAX;
    }
    if (value < FIXED_MIN) {
        return FIXED_MIN;
    }
    return (Fixed)value;
}

/*
 * Both public divisions share this helper, which defines division by zero
 * instead of leaving it undefined as C does.
 */
static Fixed divideSaturated(int64_t numerator, int64_t denominator) {
    if (denominator == 0) {
        if (numerator == 0) {
            return 0;
        }
        return numerator > 0 ? FIXED_MAX : FIXED_MIN;
    }
    return saturate(numerator / denominator);
}

Fixed fixedFromInt(int32_t value) {
    return saturate((int64_t)value * FIXED_ONE);
}

Fixed fixedFromRatio(int32_t numerator, int32_t denominator) {
    return divideSaturated((int64_t)numerator * FIXED_ONE, denominator);
}

int32_t fixedFloor(Fixed value) {
    /* C division rounds toward zero, so negative values need adjusting. */
    int32_t whole = value / FIXED_ONE;
    if (value < 0 && whole * FIXED_ONE != value) {
        whole--;
    }
    return whole;
}

Fixed fixedMultiply(Fixed first, Fixed second) {
    return saturate((int64_t)first * second / FIXED_ONE);
}

Fixed fixedDivide(Fixed dividend, Fixed divisor) {
    return divideSaturated((int64_t)dividend * FIXED_ONE, divisor);
}

Fixed fixedSquareRoot(Fixed value) {
    if (value <= 0) {
        return 0;
    }
    /* The root of value * 2^16 carries the 16 fraction bits of the result. */
    return (Fixed)integerSquareRoot((uint64_t)value << FIXED_FRACTION_BITS);
}

uint32_t integerSquareRoot(uint64_t value) {
    /*
     * This is the classic digit-by-digit method in base 4. It uses only
     * shifts, additions and comparisons, so it gives the same result on
     * every machine.
     */
    uint64_t root = 0;
    uint64_t bit = (uint64_t)1 << 62;
    while (bit > value) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (value >= root + bit) {
            value -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)root;
}

Fixed fixedLength(Fixed x, Fixed y) {
    uint64_t squares = (uint64_t)((int64_t)x * x) + (uint64_t)((int64_t)y * y);
    return saturate(integerSquareRoot(squares));
}
