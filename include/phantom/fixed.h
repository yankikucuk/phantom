#pragma once

#include "phantom/export.h"

#include <stdint.h>

/*
 * The deterministic numbers of a game's simulation code. A PhantomFixed is
 * a Q16.16 fixed-point number: a signed 32-bit integer whose low 16 bits
 * hold the fraction, so PHANTOM_FIXED_ONE stands for 1 and the range runs
 * from about -32768 to 32768. Every machine computes the same results with
 * these functions, which floating point does not promise, so a game's
 * simulation code uses them instead of float and double.
 *
 * Addition and subtraction use the plain + and - operators, and the caller
 * keeps the values in range. The functions below work with 64-bit
 * intermediate values and saturate instead of wrapping around;
 * multiplication and division round toward zero.
 */
typedef int32_t PhantomFixed;

#define PHANTOM_FIXED_FRACTION_BITS 16
#define PHANTOM_FIXED_ONE ((PhantomFixed)1 << PHANTOM_FIXED_FRACTION_BITS)
#define PHANTOM_FIXED_MAX ((PhantomFixed)INT32_MAX)
#define PHANTOM_FIXED_MIN ((PhantomFixed)INT32_MIN)

/* Converts a whole number to fixed point, saturating outside the range. */
PHANTOM_API PhantomFixed phantomFixedFromInt(int32_t value);

/*
 * Converts the fraction numerator / denominator to fixed point, rounding
 * toward zero. A zero denominator saturates in the direction of the
 * numerator, and 0 / 0 gives 0.
 */
PHANTOM_API PhantomFixed phantomFixedFromRatio(int32_t numerator, int32_t denominator);

/* Returns the largest whole number that is not greater than the value. */
PHANTOM_API int32_t phantomFixedFloor(PhantomFixed value);

/* Multiplies two values, saturating outside the range. */
PHANTOM_API PhantomFixed phantomFixedMultiply(PhantomFixed first, PhantomFixed second);

/*
 * Divides two values, saturating outside the range. Division by zero
 * saturates in the direction of the dividend, and 0 / 0 gives 0.
 */
PHANTOM_API PhantomFixed phantomFixedDivide(PhantomFixed dividend, PhantomFixed divisor);

/* Returns the square root of a value, rounded down; a negative value gives 0. */
PHANTOM_API PhantomFixed phantomFixedSquareRoot(PhantomFixed value);

/* Returns the length of the vector (x, y), exact to one step. */
PHANTOM_API PhantomFixed phantomFixedLength(PhantomFixed x, PhantomFixed y);
