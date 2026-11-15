#pragma once

#include "engine/core/arena.h"
#include "engine/core/byteStream.h"
#include "engine/core/handle.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A pool holds a fixed number of equally sized items and hands out handles
 * to them. All of its memory comes from an arena when the pool is created,
 * so acquiring and releasing items never allocates.
 */
typedef struct Pool {
    unsigned char* items;
    uint16_t* generations;
    bool* live;
    uint32_t* freeIndices;
    uint32_t freeCount;
    uint32_t capacity;
    uint32_t itemSize;
} Pool;

/*
 * Takes the memory for the given number of items from the arena. It
 * returns false when the arena is too small or the capacity exceeds the
 * number of indices that a handle can hold.
 */
bool poolCreate(Pool* pool, Arena* arena, uint32_t itemSize, uint32_t capacity);

/*
 * Takes a free slot, clears its item and returns its handle. It returns
 * HANDLE_NONE when the pool is full. A new pool hands out index zero
 * first, and the most recently released slot is reused first, so the
 * order depends only on the sequence of calls and is deterministic.
 */
Handle poolAcquire(Pool* pool);

/*
 * Returns a slot to the pool. It returns false and changes nothing when
 * the handle is stale or does not belong to the pool.
 */
bool poolRelease(Pool* pool, Handle handle);

/*
 * Returns the item that a handle refers to, or NULL when it is stale. It
 * is inline, like poolHandleAt, because the simulation looks up every
 * entity many times a tick.
 */
static inline void* poolGet(const Pool* pool, Handle handle) {
    uint32_t index = handleIndex(handle);
    if (index >= pool->capacity || !pool->live[index] ||
        pool->generations[index] != handleGeneration(handle)) {
        return NULL;
    }
    return pool->items + (size_t)index * pool->itemSize;
}

/*
 * Returns the handle of the item in the slot with the given index, or
 * HANDLE_NONE when the slot is free. Visiting the slots by index gives
 * every system the same, deterministic order.
 */
static inline Handle poolHandleAt(const Pool* pool, uint32_t index) {
    if (index >= pool->capacity || !pool->live[index]) {
        return HANDLE_NONE;
    }
    return handleMake(index, pool->generations[index]);
}

/*
 * Writes which slots are live, their generations and the order of the free
 * slots, which decides the slots that later acquisitions take. The items
 * are not written, because only their owner knows what they hold.
 */
void poolSave(const Pool* pool, ByteWriter* writer);

/*
 * Restores what poolSave wrote into a pool of the same capacity. The items
 * of the live slots are cleared for their owner to fill. It returns false
 * when the bytes do not describe a valid pool of this capacity, and the
 * pool may then be half restored.
 */
bool poolRestore(Pool* pool, ByteReader* reader);
