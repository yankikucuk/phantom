#include "core/angle.h"
#include "check.h"

#include <math.h>
#include <stdint.h>

static void testExactValues(void) {
    CHECK(angleSine(0) == 0);
    CHECK(angleSine(ANGLE_QUARTER_TURN) == FIXED_ONE);
    CHECK(angleSine(ANGLE_HALF_TURN) == 0);
    CHECK(angleSine(3 * ANGLE_QUARTER_TURN) == -FIXED_ONE);
    CHECK(angleCosine(0) == FIXED_ONE);
    CHECK(angleCosine(ANGLE_HALF_TURN) == -FIXED_ONE);
}

/*
 * The test may use the C library, because it only measures the table. Every
 * one of the 65536 angles is compared with sin() and cos(), and the error
 * must stay within two steps of Q16.16.
 */
static void testEveryAngleAgainstTheLibrary(void) {
    const double stepsPerTurn = 65536.0;
    const double pi = 3.14159265358979323846;
    int64_t largestError = 0;
    for (uint32_t step = 0; step < 65536; step++) {
        double radians = (double)step / stepsPerTurn * 2.0 * pi;
        int64_t expectedSine = llround(sin(radians) * FIXED_ONE);
        int64_t expectedCosine = llround(cos(radians) * FIXED_ONE);
        int64_t sineError = llabs(angleSine((Angle)step) - expectedSine);
        int64_t cosineError = llabs(angleCosine((Angle)step) - expectedCosine);
        largestError = sineError > largestError ? sineError : largestError;
        largestError = cosineError > largestError ? cosineError : largestError;
    }
    CHECK(largestError <= 2);
}

static void testSymmetry(void) {
    for (uint32_t step = 0; step < 65536; step += 97) {
        Angle angle = (Angle)step;
        CHECK(angleSine((Angle)(0U - angle)) == -angleSine(angle));
        CHECK(angleCosine((Angle)(0U - angle)) == angleCosine(angle));
    }
}

int main(void) {
    testExactValues();
    testEveryAngleAgainstTheLibrary();
    testSymmetry();
    return EXIT_SUCCESS;
}
