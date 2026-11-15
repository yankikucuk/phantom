/*
 * Checks the public interface as a game sees it: this test includes only
 * the public headers and links only the shared library, like a game made
 * outside the repository.
 */
#include "phantom/phantom.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

static void expect(int condition, const char* what) {
    if (!condition) {
        fprintf(stderr, "publicInterfaceTest: %s\n", what);
        failures++;
    }
}

static void testVersion(void) {
    PhantomVersion version = phantomVersion();
    expect(version.major == PHANTOM_VERSION_MAJOR, "the running major version matches the headers");
    expect(version.minor == PHANTOM_VERSION_MINOR, "the running minor version matches the headers");
    expect(strcmp(phantomVersionText(), PHANTOM_VERSION_TEXT) == 0,
           "the version text matches the headers");
}

static void testFixed(void) {
    PhantomFixed half = phantomFixedFromRatio(1, 2);
    expect(half == PHANTOM_FIXED_ONE / 2, "one half is half of one");
    expect(phantomFixedMultiply(half, phantomFixedFromInt(6)) == phantomFixedFromInt(3),
           "a half of six is three");
    expect(phantomFixedDivide(PHANTOM_FIXED_ONE, 0) == PHANTOM_FIXED_MAX,
           "dividing by zero saturates");
    expect(phantomFixedLength(phantomFixedFromInt(3), phantomFixedFromInt(4)) ==
               phantomFixedFromInt(5),
           "the length of (3, 4) is 5");
    expect(phantomFixedFloor(-half) == -1, "the floor of minus one half is minus one");
    expect(phantomFixedSquareRoot(phantomFixedFromInt(9)) == phantomFixedFromInt(3),
           "the square root of nine is three");
}

/* A description that the engine must refuse makes phantomRun fail before it runs anything. */
static void testRefusedDescriptions(void) {
    char program[] = "publicInterfaceTest";
    char* arguments[] = {program, NULL};
    PhantomGame complete = {
        .interfaceVersion = PHANTOM_VERSION_MAJOR,
        .name = "Test",
        .version = "1.0.0",
        .dataFolder = "data",
        .defaultMap = "map",
    };
    expect(phantomRun(NULL, 1, arguments) != 0, "a missing description is refused");
    PhantomGame otherVersion = complete;
    otherVersion.interfaceVersion = PHANTOM_VERSION_MAJOR + 1;
    expect(phantomRun(&otherVersion, 1, arguments) != 0,
           "a game of another major version is refused");
    PhantomGame nameless = complete;
    nameless.name = "";
    expect(phantomRun(&nameless, 1, arguments) != 0, "a game without a name is refused");
    PhantomGame mapless = complete;
    mapless.defaultMap = NULL;
    expect(phantomRun(&mapless, 1, arguments) != 0, "a game without a default map is refused");
    PhantomSystemDefinition lost = {.name = "lost", .component = "nothing"};
    PhantomGame broken = complete;
    broken.systems = &lost;
    broken.systemCount = 1;
    expect(phantomRun(&broken, 1, arguments) != 0,
           "a game whose system names no component is refused");
    PhantomOpponentDefinition twice[] = {{.name = "same"}, {.name = "same"}};
    PhantomGame doubled = complete;
    doubled.opponents = twice;
    doubled.opponentCount = 2;
    expect(phantomRun(&doubled, 1, arguments) != 0, "two opponents of one name are refused");
    PhantomGame unknownPart = complete;
    unknownPart.modding = 1U << 30;
    expect(phantomRun(&unknownPart, 1, arguments) != 0,
           "a part of the game that does not exist is refused");
}

int main(void) {
    testVersion();
    testFixed();
    testRefusedDescriptions();
    if (failures == 0) {
        printf("publicInterfaceTest: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
