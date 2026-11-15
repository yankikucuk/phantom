#include "engine/core/fixedPoint.h"
#include "check.h"

static void testConversions(void) {
    CHECK(fixedFromInt(3) == 3 * FIXED_ONE);
    CHECK(fixedFromInt(-2) == -2 * FIXED_ONE);
    CHECK(fixedFromInt(40000) == FIXED_MAX);
    CHECK(fixedFromInt(-40000) == FIXED_MIN);
    CHECK(fixedFromRatio(1, 2) == FIXED_ONE / 2);
    CHECK(fixedFromRatio(-1, 4) == -FIXED_ONE / 4);
    CHECK(fixedFromRatio(1, 3) == 21845);
    CHECK(fixedFromRatio(5, 0) == FIXED_MAX);
    CHECK(fixedFromRatio(0, 0) == 0);
    CHECK(fixedFloor(fixedFromRatio(7, 2)) == 3);
    CHECK(fixedFloor(fixedFromRatio(-7, 2)) == -4);
    CHECK(fixedFloor(fixedFromInt(-3)) == -3);
}

static void testMultiplyAndDivide(void) {
    Fixed half = FIXED_ONE / 2;
    CHECK(fixedMultiply(fixedFromInt(3), half) == fixedFromRatio(3, 2));
    CHECK(fixedMultiply(fixedFromInt(-3), fixedFromInt(4)) == fixedFromInt(-12));
    CHECK(fixedDivide(fixedFromInt(3), fixedFromInt(4)) == fixedFromRatio(3, 4));
    CHECK(fixedDivide(fixedFromInt(-1), fixedFromInt(3)) == -21845);

    /* Both operations round toward zero. */
    CHECK(fixedMultiply(1, half) == 0);
    CHECK(fixedMultiply(-1, half) == 0);

    /* Results outside the range saturate instead of wrapping. */
    CHECK(fixedMultiply(fixedFromInt(30000), fixedFromInt(30000)) == FIXED_MAX);
    CHECK(fixedMultiply(fixedFromInt(-30000), fixedFromInt(30000)) == FIXED_MIN);
    CHECK(fixedDivide(fixedFromInt(30000), 1) == FIXED_MAX);
    CHECK(fixedDivide(FIXED_MIN, -FIXED_ONE) == FIXED_MAX);
    CHECK(fixedDivide(fixedFromInt(1), 0) == FIXED_MAX);
    CHECK(fixedDivide(fixedFromInt(-1), 0) == FIXED_MIN);
    CHECK(fixedDivide(0, 0) == 0);
}

static void testSquareRoots(void) {
    CHECK(integerSquareRoot(0) == 0);
    CHECK(integerSquareRoot(1) == 1);
    CHECK(integerSquareRoot(15) == 3);
    CHECK(integerSquareRoot(16) == 4);
    CHECK(integerSquareRoot(UINT64_MAX) == UINT32_MAX);
    CHECK(fixedSquareRoot(fixedFromInt(9)) == fixedFromInt(3));
    CHECK(fixedSquareRoot(FIXED_ONE / 4) == FIXED_ONE / 2);
    CHECK(fixedSquareRoot(fixedFromInt(2)) == 92681);
    CHECK(fixedSquareRoot(-FIXED_ONE) == 0);

    /* Every root is the largest value whose square does not exceed the input. */
    for (uint64_t value = 1; value < (uint64_t)1 << 40; value = value * 3 + 7) {
        uint64_t root = integerSquareRoot(value);
        CHECK(root * root <= value && (root + 1) * (root + 1) > value);
    }
}

static void testLengths(void) {
    CHECK(fixedLength(fixedFromInt(3), fixedFromInt(-4)) == fixedFromInt(5));
    CHECK(fixedLength(0, 0) == 0);
    CHECK(fixedLength(FIXED_ONE, FIXED_ONE) == 92681);
    CHECK(fixedLength(FIXED_MAX, FIXED_MAX) == FIXED_MAX);
}

int main(void) {
    testConversions();
    testLengths();
    testMultiplyAndDivide();
    testSquareRoots();
    return EXIT_SUCCESS;
}
