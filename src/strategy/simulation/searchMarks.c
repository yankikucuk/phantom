#include "strategy/simulation/searchMarks.h"

#include <string.h>

/* A node whose parents are known to lead back to a start carries this mark in the scratch buffer.
 */
static const uint32_t VERIFIED = UINT32_MAX;

void searchMarksSave(const SearchMarks* marks, ByteWriter* writer) {
    uint32_t stamp = *marks->currentStamp;
    byteWriteNumber(writer, marks->nodeCount, 4);
    byteWriteNumber(writer, stamp, 4);
    byteWriteNumber(writer, marks->open->count, 4);
    for (uint32_t position = 0; position < marks->open->count; position++) {
        const RouteNode* node = &marks->open->nodes[position];
        byteWriteNumber(writer, node->total, 4);
        byteWriteNumber(writer, node->estimate, 4);
        byteWriteNumber(writer, node->id, 4);
    }
    uint32_t markedCount = 0;
    for (uint32_t node = 0; stamp != 0 && node < marks->nodeCount; node++) {
        markedCount += marks->stamp[node] == stamp;
    }
    byteWriteNumber(writer, markedCount, 4);
    for (uint32_t node = 0; stamp != 0 && node < marks->nodeCount; node++) {
        if (marks->stamp[node] == stamp) {
            byteWriteNumber(writer, node, 4);
            byteWriteNumber(writer, marks->costSoFar[node], 4);
            byteWriteNumber(writer, marks->parent[node], 4);
            byteWriteNumber(writer, marks->open->positions[node], 4);
        }
    }
}

static bool isMarked(const SearchMarks* marks, uint32_t node) {
    return node < marks->nodeCount && marks->stamp[node] == *marks->currentStamp;
}

/*
 * Every open node must be marked and must sit where the positions say. A
 * search that has found its goal empties its open list at once, which
 * leaves the positions of the nodes that were still open behind. They are
 * never read, because an empty list ends the search, so only a search with
 * open nodes has its positions checked.
 */
static bool openListIsValid(const SearchMarks* marks) {
    const RouteHeap* open = marks->open;
    if (open->count == 0) {
        return true;
    }
    for (uint32_t position = 0; position < open->count; position++) {
        uint32_t node = open->nodes[position].id;
        if (!isMarked(marks, node) || open->positions[node] != position) {
            return false;
        }
    }
    for (uint32_t node = 0; node < marks->nodeCount; node++) {
        uint32_t position = open->positions[node];
        if (isMarked(marks, node) && position != ROUTE_HEAP_TAKEN &&
            (position >= open->count || open->nodes[position].id != node)) {
            return false;
        }
    }
    return true;
}

/*
 * Follows the parents of every marked node and requires them to reach a
 * node that is its own parent, which is where a search starts, without a
 * cycle. Each walk marks the nodes it passes with its own number in the
 * scratch buffer, so a walk that meets its own number has found a cycle,
 * and a second pass marks the walked nodes as verified, which keeps the
 * whole check linear.
 */
static bool parentsAreValid(const SearchMarks* marks) {
    uint32_t* walkOf = marks->scratch;
    memset(walkOf, 0, sizeof(uint32_t) * marks->nodeCount);
    for (uint32_t first = 0; first < marks->nodeCount; first++) {
        if (!isMarked(marks, first) || walkOf[first] != 0) {
            continue;
        }
        uint32_t walk = first + 1;
        uint32_t node = first;
        while (walkOf[node] == 0) {
            walkOf[node] = walk;
            uint32_t parent = marks->parent[node];
            if (!isMarked(marks, parent)) {
                return false;
            }
            if (parent == node) {
                walkOf[node] = VERIFIED;
                break;
            }
            node = parent;
        }
        if (walkOf[node] == walk) {
            return false;
        }
        for (node = first; walkOf[node] == walk; node = marks->parent[node]) {
            walkOf[node] = VERIFIED;
        }
    }
    return true;
}

static void readOpenList(const SearchMarks* marks, ByteReader* reader) {
    RouteHeap* open = marks->open;
    for (uint32_t position = 0; position < open->count; position++) {
        open->nodes[position].total = (uint32_t)byteReadNumber(reader, 4);
        open->nodes[position].estimate = (uint32_t)byteReadNumber(reader, 4);
        open->nodes[position].id = (uint32_t)byteReadNumber(reader, 4);
    }
}

/* Reads the marked nodes, which must come in rising order, so none appears twice. */
static bool readMarkedNodes(const SearchMarks* marks, ByteReader* reader, uint32_t markedCount) {
    uint32_t stamp = *marks->currentStamp;
    uint64_t previous = 0;
    for (uint32_t number = 0; number < markedCount; number++) {
        uint64_t node = byteReadNumber(reader, 4);
        if (reader->broken || node >= marks->nodeCount || (number > 0 && node <= previous)) {
            return false;
        }
        marks->stamp[node] = stamp;
        marks->costSoFar[node] = (uint32_t)byteReadNumber(reader, 4);
        marks->parent[node] = (uint32_t)byteReadNumber(reader, 4);
        marks->open->positions[node] = (uint32_t)byteReadNumber(reader, 4);
        previous = node;
    }
    return !reader->broken;
}

bool searchMarksRestore(const SearchMarks* marks, ByteReader* reader) {
    if (byteReadNumber(reader, 4) != marks->nodeCount) {
        return false;
    }
    uint32_t stamp = (uint32_t)byteReadNumber(reader, 4);
    uint64_t openCount = byteReadNumber(reader, 4);
    if (reader->broken || openCount > marks->nodeCount) {
        return false;
    }
    *marks->currentStamp = stamp;
    marks->open->count = (uint32_t)openCount;
    readOpenList(marks, reader);
    uint64_t markedCount = byteReadNumber(reader, 4);
    if (reader->broken || markedCount > marks->nodeCount || (stamp == 0 && markedCount > 0)) {
        return false;
    }
    memset(marks->stamp, 0, sizeof(uint32_t) * marks->nodeCount);
    if (!readMarkedNodes(marks, reader, (uint32_t)markedCount)) {
        return false;
    }
    if (stamp == 0) {
        return openCount == 0;
    }
    return openListIsValid(marks) && parentsAreValid(marks);
}
