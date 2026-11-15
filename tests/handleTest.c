#include "engine/core/handle.h"
#include "check.h"

static void testIndexAndGenerationRoundTrip(void) {
    Handle handle = handleMake(12345, 678);
    CHECK(handleIndex(handle) == 12345);
    CHECK(handleGeneration(handle) == 678);
    CHECK(!handleIsNone(handle));

    Handle largest = handleMake(HANDLE_MAX_INDEX, HANDLE_MAX_GENERATION);
    CHECK(handleIndex(largest) == HANDLE_MAX_INDEX);
    CHECK(handleGeneration(largest) == HANDLE_MAX_GENERATION);
}

static void testNoneAndEquality(void) {
    CHECK(handleIsNone(HANDLE_NONE));
    CHECK(handleEquals(handleMake(5, 2), handleMake(5, 2)));
    CHECK(!handleEquals(handleMake(5, 2), handleMake(5, 3)));
    CHECK(!handleEquals(handleMake(5, 2), handleMake(6, 2)));
}

int main(void) {
    testIndexAndGenerationRoundTrip();
    testNoneAndEquality();
    return EXIT_SUCCESS;
}
