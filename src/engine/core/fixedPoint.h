#pragma once

#include <stdint.h>

/*
 * A Q16.16 fixed-point number: a signed 32-bit integer whose low 16 bits
 * hold the fraction. The value 65536 therefore stands for 1, and the
 * range runs from about -32768 to 32768 in steps of 1/65536.
 *
 * Overflow policy: addition and subtraction use the plain + and -
 * operators, and the caller keeps the values in range. Signed overflow is
 * undefined behaviour in C, so the sanitize preset reports any overflow
 * there as an error. Every function below works with 64-bit intermediate
 * values and saturates its result to the range of the type instead of
 * wrapping around. Multiplication and division round toward zero.
 */
typedef int32_t Fixed;

enum {
    FIXED_FRACTION_BITS = 16,
    FIXED_ONE = 1 << FIXED_FRACTION_BITS,
};

static const Fixed FIXED_MAX = INT32_MAX;
static const Fixed FIXED_MIN = INT32_MIN;

/* Converts a whole number to fixed point, saturating outside the range. */
Fixed fixedFromInt(int32_t value);

/*
 * Converts the fraction numerator / denominator to fixed point, rounding
 * toward zero. A zero denominator saturates in the direction of the
 * numerator, and 0 / 0 gives 0.
 */
Fixed fixedFromRatio(int32_t numerator, int32_t denominator);

/* Returns the largest whole number that is not greater than the value. */
int32_t fixedFloor(Fixed value);

/* Multiplies two values, saturating outside the range. */
Fixed fixedMultiply(Fixed first, Fixed second);

/*
 * Divides two values, saturating outside the range. Division by zero
 * saturates in the direction of the dividend, and 0 / 0 gives 0.
 */
Fixed fixedDivide(Fixed dividend, Fixed divisor);

/*
 * Returns the square root of a value, rounded down. Negative values have
 * no real square root and give 0.
 */
Fixed fixedSquareRoot(Fixed value);

/*
 * Returns the integer square root of a 64-bit value, rounded down. The
 * square root of a sum of squared Fixed values is itself a Fixed value,
 * which is how distances are measured without overflow.
 */
uint32_t integerSquareRoot(uint64_t value);

/*
 * Returns the length of the vector (x, y). The squares are summed in 64
 * bits, so the result is exact to one step and saturates only when the
 * length itself exceeds the range.
 */
Fixed fixedLength(Fixed x, Fixed y);
