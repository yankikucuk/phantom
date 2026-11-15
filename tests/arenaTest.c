#include "engine/core/arena.h"
#include "check.h"

#include <stdint.h>

static void testAllocationsAreAlignedAndZeroed(void) {
    Arena arena;
    CHECK(arenaCreate(&arena, 256));
    unsigned char* first = arenaAllocate(&arena, 3, 1);
    first[0] = 0xff;
    uint64_t* second = arenaAllocate(&arena, sizeof(uint64_t), 16);
    CHECK(first != NULL && second != NULL);
    CHECK((uintptr_t)second % 16 == 0);
    CHECK(*second == 0);
    CHECK((unsigned char*)second >= first + 3);
    arenaDestroy(&arena);
}

static void testFullArenaReturnsNull(void) {
    Arena arena;
    CHECK(arenaCreate(&arena, 64));
    CHECK(arenaAllocate(&arena, 64, 1) != NULL);
    CHECK(arenaAllocate(&arena, 1, 1) == NULL);
    CHECK(arenaAllocate(&arena, SIZE_MAX, 1) == NULL);
    arenaDestroy(&arena);
}

static void testResetReusesTheBlock(void) {
    Arena arena;
    CHECK(arenaCreate(&arena, 64));
    unsigned char* first = arenaAllocate(&arena, 64, 1);
    first[10] = 7;
    arenaReset(&arena);
    unsigned char* again = arenaAllocate(&arena, 64, 1);
    CHECK(again == first);
    CHECK(again[10] == 0);
    arenaDestroy(&arena);
    CHECK(arena.memory == NULL && arena.capacity == 0);
}

int main(void) {
    testAllocationsAreAlignedAndZeroed();
    testFullArenaReturnsNull();
    testResetReusesTheBlock();
    return EXIT_SUCCESS;
}
