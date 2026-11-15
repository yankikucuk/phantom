#pragma once

#include <stdbool.h>
#include <stddef.h>

/*
 * An arena hands out memory from one block that it owns. Allocations are
 * never freed one by one; the whole arena is reset or destroyed at once,
 * which makes lifetimes easy to follow and keeps allocation cheap.
 */
typedef struct Arena {
    unsigned char* memory;
    size_t capacity;
    size_t used;
} Arena;

/*
 * Reserves a block of the given size for the arena. It returns false when
 * the system has no memory left, and the arena is then left empty.
 */
bool arenaCreate(Arena* arena, size_t capacity);

/* Releases the arena's block. Every pointer taken from it becomes invalid. */
void arenaDestroy(Arena* arena);

/*
 * Returns zeroed memory of the given size, aligned to the given power of
 * two. It returns NULL when the arena does not have enough space left.
 */
void* arenaAllocate(Arena* arena, size_t size, size_t alignment);

/* Makes the whole block available again without releasing it. */
void arenaReset(Arena* arena);
