#pragma once

#include "core/arena.h"
#include "core/handle.h"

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

/* Returns the item that a handle refers to, or NULL when it is stale. */
void* poolGet(const Pool* pool, Handle handle);

/*
 * Returns the handle of the item in the slot with the given index, or
 * HANDLE_NONE when the slot is free. Visiting the slots by index gives
 * every system the same, deterministic order.
 */
Handle poolHandleAt(const Pool* pool, uint32_t index);
