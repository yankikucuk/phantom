/*
 * Compares two pictures of the same size and fails when the mean
 * difference of their colour channels exceeds the given number of levels
 * out of 255:
 *
 *   imageCompare <first.png> <second.png> <largest mean difference>
 *
 * It exits with 77, which CTest counts as skipped, when a picture is
 * missing, as when a test without a graphics card drew neither.
 */

#include "engine/platform/graphics.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    SKIPPED = 77,
};

static bool exists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

int main(int argumentCount, char** arguments) {
    if (argumentCount != 4) {
        fprintf(stderr, "usage: imageCompare <first.png> <second.png> <largest mean difference>\n");
        return EXIT_FAILURE;
    }
    if (!exists(arguments[1]) || !exists(arguments[2])) {
        fprintf(stderr, "imageCompare: a picture is missing, so the comparison is skipped\n");
        return SKIPPED;
    }
    GraphicsImage first;
    GraphicsImage second;
    if (!graphicsLoadImage(arguments[1], &first) || !graphicsLoadImage(arguments[2], &second)) {
        return EXIT_FAILURE;
    }
    if (first.width != second.width || first.height != second.height) {
        fprintf(stderr, "imageCompare: the pictures differ in size\n");
        return EXIT_FAILURE;
    }
    size_t channels = (size_t)first.width * (size_t)first.height * 4;
    double total = 0.0;
    for (size_t channel = 0; channel < channels; channel++) {
        total += abs((int)first.pixels[channel] - (int)second.pixels[channel]);
    }
    double mean = total / (double)channels;
    char* end = NULL;
    double largest = strtod(arguments[3], &end);
    if (end == arguments[3]) {
        fprintf(stderr, "imageCompare: %s is no number\n", arguments[3]);
        return EXIT_FAILURE;
    }
    printf("imageCompare: the mean difference is %.3f levels\n", mean);
    graphicsFreeImage(&first);
    graphicsFreeImage(&second);
    return mean <= largest ? EXIT_SUCCESS : EXIT_FAILURE;
}
