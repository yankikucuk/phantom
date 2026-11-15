/*
 * This file is not compiled. It holds no keyword and no literal of the
 * kind the check looks for, yet the root below is computed in real
 * numbers. The floatCheckDetectsMathFunctions test runs the check on this
 * folder and expects it to fail.
 */

#include <math.h>

static int rootOf(int value) {
    return (int)sqrt(value);
}
