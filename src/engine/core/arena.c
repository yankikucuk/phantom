#include "engine/core/arena.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

bool arenaCreate(Arena* arena, size_t capacity) {
    arena->memory = malloc(capacity);
    arena->capacity = arena->memory != NULL ? capacity : 0;
    arena->used = 0;
    return arena->memory != NULL;
}

void arenaDestroy(Arena* arena) {
    free(arena->memory);
    arena->memory = NULL;
    arena->capacity = 0;
    arena->used = 0;
}

void* arenaAllocate(Arena* arena, size_t size, size_t alignment) {
    /*
     * The alignment is applied to the address rather than to the offset,
     * because the block from malloc is only aligned for the standard types.
     */
    uintptr_t base = (uintptr_t)arena->memory;
    uintptr_t start = (base + arena->used + alignment - 1) & ~(uintptr_t)(alignment - 1);
    size_t offset = (size_t)(start - base);
    if (offset > arena->capacity || size > arena->capacity - offset) {
        return NULL;
    }
    arena->used = offset + size;
    void* allocation = arena->memory + offset;
    memset(allocation, 0, size);
    return allocation;
}

void arenaReset(Arena* arena) {
    arena->used = 0;
}
