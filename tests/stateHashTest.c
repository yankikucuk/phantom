#include "engine/core/stateHash.h"
#include "check.h"

#include <stdint.h>
#include <string.h>

static uint64_t hashText(const char* text) {
    StateHash hash = stateHashBegin();
    stateHashBytes(&hash, text, strlen(text));
    return hash.value;
}

/* The expected values are the published FNV-1a test vectors. */
static void testKnownVectors(void) {
    CHECK(hashText("") == 0xcbf29ce484222325ULL);
    CHECK(hashText("a") == 0xaf63dc4c8601ec8cULL);
    CHECK(hashText("foobar") == 0x85944171f73967e8ULL);
}

static void testNumbersAreHashedLittleEndian(void) {
    const unsigned char bytes[] = {0x04, 0x03, 0x02, 0x01, 0x08, 0x07, 0x06, 0x05};
    StateHash fromBytes = stateHashBegin();
    stateHashBytes(&fromBytes, bytes, sizeof bytes);

    StateHash fromNumbers = stateHashBegin();
    stateHashUint32(&fromNumbers, 0x01020304);
    stateHashUint32(&fromNumbers, 0x05060708);
    CHECK(fromNumbers.value == fromBytes.value);

    StateHash fromWide = stateHashBegin();
    stateHashUint64(&fromWide, 0x0506070801020304ULL);
    CHECK(fromWide.value == fromBytes.value);
}

int main(void) {
    testKnownVectors();
    testNumbersAreHashedLittleEndian();
    return EXIT_SUCCESS;
}
