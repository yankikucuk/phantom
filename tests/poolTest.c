#include "engine/core/pool.h"
#include "check.h"

#include <stdint.h>

typedef struct Item {
    int32_t value;
} Item;

static void testAcquireGetAndRelease(void) {
    Arena arena;
    Pool pool;
    CHECK(arenaCreate(&arena, 4096));
    CHECK(poolCreate(&pool, &arena, sizeof(Item), 4));

    Handle first = poolAcquire(&pool);
    Handle second = poolAcquire(&pool);
    CHECK(handleIndex(first) == 0 && handleIndex(second) == 1);
    Item* item = poolGet(&pool, first);
    CHECK(item != NULL && item->value == 0);
    item->value = 42;
    CHECK(((Item*)poolGet(&pool, first))->value == 42);

    CHECK(poolRelease(&pool, first));
    CHECK(poolGet(&pool, first) == NULL);
    CHECK(!poolRelease(&pool, first));
    CHECK(handleIsNone(poolHandleAt(&pool, 0)));
    CHECK(handleEquals(poolHandleAt(&pool, 1), second));
    arenaDestroy(&arena);
}

static void testStaleHandleIsDetectedAfterReuse(void) {
    Arena arena;
    Pool pool;
    CHECK(arenaCreate(&arena, 4096));
    CHECK(poolCreate(&pool, &arena, sizeof(Item), 2));

    Handle old = poolAcquire(&pool);
    CHECK(poolRelease(&pool, old));
    Handle reused = poolAcquire(&pool);
    CHECK(handleIndex(reused) == handleIndex(old));
    CHECK(!handleEquals(reused, old));
    CHECK(poolGet(&pool, old) == NULL);
    CHECK(poolGet(&pool, reused) != NULL);
    CHECK(poolGet(&pool, HANDLE_NONE) == NULL);
    CHECK(poolGet(&pool, handleMake(7, 1)) == NULL);
    arenaDestroy(&arena);
}

static void testFullPoolAndGenerationWrap(void) {
    Arena arena;
    Pool pool;
    CHECK(arenaCreate(&arena, 4096));
    CHECK(poolCreate(&pool, &arena, sizeof(Item), 1));
    CHECK(!handleIsNone(poolAcquire(&pool)));
    CHECK(handleIsNone(poolAcquire(&pool)));

    /* After every generation has been used, the counter starts again at 1. */
    for (int round = 0; round < HANDLE_MAX_GENERATION; round++) {
        CHECK(poolRelease(&pool, poolHandleAt(&pool, 0)));
        CHECK(!handleIsNone(poolAcquire(&pool)));
    }
    CHECK(handleGeneration(poolHandleAt(&pool, 0)) == 1);
    arenaDestroy(&arena);
}

static void testCreationFailures(void) {
    Arena arena;
    Pool pool;
    CHECK(arenaCreate(&arena, 64));
    CHECK(!poolCreate(&pool, &arena, sizeof(Item), 1000));
    CHECK(!poolCreate(&pool, &arena, sizeof(Item), 0));
    CHECK(!poolCreate(&pool, &arena, sizeof(Item), HANDLE_MAX_INDEX + 2));
    arenaDestroy(&arena);
}

int main(void) {
    testAcquireGetAndRelease();
    testStaleHandleIsDetectedAfterReuse();
    testFullPoolAndGenerationWrap();
    testCreationFailures();
    return EXIT_SUCCESS;
}
