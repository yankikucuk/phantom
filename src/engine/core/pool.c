#include "engine/core/pool.h"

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

void poolSave(const Pool* pool, ByteWriter* writer) {
    byteWriteNumber(writer, pool->capacity, 4);
    for (uint32_t slot = 0; slot < pool->capacity; slot++) {
        byteWriteNumber(writer, pool->generations[slot], 2);
        byteWriteNumber(writer, pool->live[slot], 1);
    }
    byteWriteNumber(writer, pool->freeCount, 4);
    for (uint32_t number = 0; number < pool->freeCount; number++) {
        byteWriteNumber(writer, pool->freeIndices[number], 4);
    }
}

/*
 * Every slot must be either live or on the free stack exactly once, or
 * acquiring would hand out a live slot twice.
 */
static bool freeStackIsValid(const Pool* pool) {
    uint32_t liveCount = 0;
    for (uint32_t slot = 0; slot < pool->capacity; slot++) {
        liveCount += pool->live[slot];
    }
    if (liveCount + pool->freeCount != pool->capacity) {
        return false;
    }
    /* The items serve as marks of the free slots seen, and are cleared afterwards. */
    for (uint32_t number = 0; number < pool->freeCount; number++) {
        uint32_t slot = pool->freeIndices[number];
        if (slot >= pool->capacity || pool->live[slot] ||
            pool->items[(size_t)slot * pool->itemSize]) {
            return false;
        }
        pool->items[(size_t)slot * pool->itemSize] = 1;
    }
    return true;
}

bool poolRestore(Pool* pool, ByteReader* reader) {
    if (byteReadNumber(reader, 4) != pool->capacity) {
        return false;
    }
    for (uint32_t slot = 0; slot < pool->capacity; slot++) {
        uint16_t generation = (uint16_t)byteReadNumber(reader, 2);
        uint64_t live = byteReadNumber(reader, 1);
        if (generation == 0 || generation > HANDLE_MAX_GENERATION || live > 1) {
            return false;
        }
        pool->generations[slot] = generation;
        pool->live[slot] = live == 1;
    }
    uint64_t freeCount = byteReadNumber(reader, 4);
    if (reader->broken || freeCount > pool->capacity) {
        return false;
    }
    pool->freeCount = (uint32_t)freeCount;
    for (uint32_t number = 0; number < pool->freeCount; number++) {
        pool->freeIndices[number] = (uint32_t)byteReadNumber(reader, 4);
    }
    memset(pool->items, 0, (size_t)pool->itemSize * pool->capacity);
    bool valid = !reader->broken && freeStackIsValid(pool);
    memset(pool->items, 0, (size_t)pool->itemSize * pool->capacity);
    return valid;
}
