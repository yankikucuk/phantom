#pragma once

#include "engine/core/byteStream.h"
#include "strategy/simulation/routeHeap.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The cell search and the cluster search keep the same marks for each of
 * their nodes: the cost of the cheapest known way, the node it came from,
 * the stamp that tells whether the entry belongs to the current search,
 * and the node's place in the open list. A saved game must hold a search
 * that is spread over several ticks, so this module writes and restores
 * those marks for both searches.
 *
 * Only the nodes stamped by the current search are written, because every
 * read of an entry first compares its stamp, so the entries of earlier
 * searches are never used. That keeps a saved game small even on the
 * largest maps, where a search holds a million cells.
 */
typedef struct SearchMarks {
    uint32_t nodeCount;
    uint32_t* costSoFar;
    uint32_t* parent;
    uint32_t* stamp;
    /* The search's buffer for tracing routes, which a restore borrows to check the parents. */
    uint32_t* scratch;
    uint32_t* currentStamp;
    RouteHeap* open;
} SearchMarks;

/* Writes the current stamp, the open list and the marked nodes of a search. */
void searchMarksSave(const SearchMarks* marks, ByteWriter* writer);

/*
 * Restores the marks of a search with the same number of nodes. It returns
 * false when the bytes are malformed or describe marks that a search could
 * not have made: a node outside the search, an open list that disagrees
 * with the positions, or parents that do not lead back to a start. Such
 * marks could make a later search read or write outside its memory.
 */
bool searchMarksRestore(const SearchMarks* marks, ByteReader* reader);
