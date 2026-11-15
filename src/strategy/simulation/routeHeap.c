#include "strategy/simulation/routeHeap.h"

#include <stdalign.h>

size_t routeHeapMemory(uint32_t capacity) {
    return (size_t)capacity * (sizeof(RouteNode) + sizeof(uint32_t));
}

bool routeHeapCreate(RouteHeap* heap, Arena* arena, uint32_t capacity) {
    *heap = (RouteHeap){0};
    heap->nodes = arenaAllocate(arena, sizeof(RouteNode) * capacity, alignof(RouteNode));
    heap->positions = arenaAllocate(arena, sizeof(uint32_t) * capacity, alignof(uint32_t));
    return heap->nodes != NULL && heap->positions != NULL;
}

/* Orders nodes by total cost, then by estimate, then by id. */
static bool comesBefore(RouteNode first, RouteNode second) {
    /* The total and the estimate side by side order as the two compared in turn. */
    uint64_t firstKey = (uint64_t)first.total << 32 | first.estimate;
    uint64_t secondKey = (uint64_t)second.total << 32 | second.estimate;
    if (firstKey != secondKey) {
        return firstKey < secondKey;
    }
    return first.id < second.id;
}

static void placeNode(RouteHeap* heap, uint32_t position, RouteNode node) {
    heap->nodes[position] = node;
    heap->positions[node.id] = position;
}

static void siftUp(RouteHeap* heap, uint32_t position) {
    RouteNode node = heap->nodes[position];
    while (position > 0) {
        uint32_t parent = (position - 1) / 2;
        if (!comesBefore(node, heap->nodes[parent])) {
            break;
        }
        placeNode(heap, position, heap->nodes[parent]);
        position = parent;
    }
    placeNode(heap, position, node);
}

static void siftDown(RouteHeap* heap, uint32_t position) {
    RouteNode node = heap->nodes[position];
    for (;;) {
        uint32_t child = 2 * position + 1;
        if (child >= heap->count) {
            break;
        }
        if (child + 1 < heap->count && comesBefore(heap->nodes[child + 1], heap->nodes[child])) {
            child++;
        }
        if (!comesBefore(heap->nodes[child], node)) {
            break;
        }
        placeNode(heap, position, heap->nodes[child]);
        position = child;
    }
    placeNode(heap, position, node);
}

void routeHeapPush(RouteHeap* heap, RouteNode node) {
    heap->nodes[heap->count] = node;
    heap->positions[node.id] = heap->count;
    heap->count++;
    siftUp(heap, heap->count - 1);
}

void routeHeapImprove(RouteHeap* heap, RouteNode node) {
    uint32_t position = heap->positions[node.id];
    heap->nodes[position] = node;
    siftUp(heap, position);
}

RouteNode routeHeapTake(RouteHeap* heap) {
    RouteNode first = heap->nodes[0];
    heap->count--;
    if (heap->count > 0) {
        heap->nodes[0] = heap->nodes[heap->count];
        siftDown(heap, 0);
    }
    heap->positions[first.id] = ROUTE_HEAP_TAKEN;
    return first;
}
