#include "core/pool.h"

#include <stdalign.h>
#include <stddef.h>
#include <string.h>

bool poolCreate(Pool* pool, Arena* arena, uint32_t itemSize, uint32_t capacity) {
    *pool = (Pool){0};
    if (capacity == 0 || capacity - 1 > HANDLE_MAX_INDEX) {
        return false;
    }
    pool->items = arenaAllocate(arena, (size_t)itemSize * capacity, alignof(max_align_t));
    pool->generations = arenaAllocate(arena, sizeof(uint16_t) * capacity, alignof(uint16_t));
    pool->live = arenaAllocate(arena, sizeof(bool) * capacity, alignof(bool));
    pool->freeIndices = arenaAllocate(arena, sizeof(uint32_t) * capacity, alignof(uint32_t));
    if (pool->items == NULL || pool->generations == NULL || pool->live == NULL ||
        pool->freeIndices == NULL) {
        return false;
    }
    /*
     * The free indices form a stack, so they are pushed in reverse order to
     * hand out index zero first.
     */
    for (uint32_t slot = 0; slot < capacity; slot++) {
        pool->generations[slot] = 1;
        pool->freeIndices[slot] = capacity - 1 - slot;
    }
    pool->freeCount = capacity;
    pool->capacity = capacity;
    pool->itemSize = itemSize;
    return true;
}

Handle poolAcquire(Pool* pool) {
    if (pool->freeCount == 0) {
        return HANDLE_NONE;
    }
    pool->freeCount--;
    uint32_t index = pool->freeIndices[pool->freeCount];
    pool->live[index] = true;
    memset(pool->items + (size_t)index * pool->itemSize, 0, pool->itemSize);
    return handleMake(index, pool->generations[index]);
}

bool poolRelease(Pool* pool, Handle handle) {
    if (poolGet(pool, handle) == NULL) {
        return false;
    }
    uint32_t index = handleIndex(handle);
    pool->live[index] = false;
    /* Generation zero is skipped so that no handle can equal HANDLE_NONE. */
    uint16_t next = (uint16_t)(pool->generations[index] + 1);
    pool->generations[index] = next > HANDLE_MAX_GENERATION ? 1 : next;
    pool->freeIndices[pool->freeCount] = index;
    pool->freeCount++;
    return true;
}

void* poolGet(const Pool* pool, Handle handle) {
    uint32_t index = handleIndex(handle);
    if (index >= pool->capacity || !pool->live[index] ||
        pool->generations[index] != handleGeneration(handle)) {
        return NULL;
    }
    return pool->items + (size_t)index * pool->itemSize;
}

Handle poolHandleAt(const Pool* pool, uint32_t index) {
    if (index >= pool->capacity || !pool->live[index]) {
        return HANDLE_NONE;
    }
    return handleMake(index, pool->generations[index]);
}
