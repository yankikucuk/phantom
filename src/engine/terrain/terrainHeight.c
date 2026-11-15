#include "engine/terrain/terrainHeight.h"

#include <stddef.h>

/* Blends two heights by a share from 0 to FIXED_ONE. */
static Fixed blendHeights(Fixed from, Fixed to, Fixed share) {
    return from + fixedMultiply(to - from, share);
}

Fixed terrainHeightAt(const Fixed* cornerHeights, uint32_t width, uint32_t height, Fixed x,
                      Fixed y) {
    Fixed largestX = (Fixed)width * FIXED_ONE - 1;
    Fixed largestY = (Fixed)height * FIXED_ONE - 1;
    x = x < 0 ? 0 : (x > largestX ? largestX : x);
    y = y < 0 ? 0 : (y > largestY ? largestY : y);
    uint32_t column = (uint32_t)(x >> FIXED_FRACTION_BITS);
    uint32_t row = (uint32_t)(y >> FIXED_FRACTION_BITS);
    Fixed shareX = x & (FIXED_ONE - 1);
    Fixed shareY = y & (FIXED_ONE - 1);
    size_t corners = (size_t)width + 1;
    const Fixed* south = cornerHeights + (size_t)row * corners + column;
    const Fixed* north = south + corners;
    Fixed southHeight = blendHeights(south[0], south[1], shareX);
    Fixed northHeight = blendHeights(north[0], north[1], shareX);
    return blendHeights(southHeight, northHeight, shareY);
}
