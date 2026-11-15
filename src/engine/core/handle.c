#include "engine/core/handle.h"

Handle handleMake(uint32_t index, uint32_t generation) {
    return (Handle){(generation << HANDLE_INDEX_BITS) | (index & HANDLE_MAX_INDEX)};
}

uint32_t handleIndex(Handle handle) {
    return handle.value & HANDLE_MAX_INDEX;
}

uint32_t handleGeneration(Handle handle) {
    return handle.value >> HANDLE_INDEX_BITS;
}

bool handleIsNone(Handle handle) {
    return handle.value == 0;
}

bool handleEquals(Handle first, Handle second) {
    return first.value == second.value;
}
