#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * A running 64-bit FNV-1a hash. The simulation feeds its state into it
 * field by field, and two runs that end with the same hash are taken to
 * be identical. Numbers are always fed in little-endian byte order, so
 * the hash is the same on every machine.
 */
typedef struct StateHash {
    uint64_t value;
} StateHash;

/* Returns a hash that has not been fed anything yet. */
StateHash stateHashBegin(void);

/* Feeds a sequence of bytes into the hash. */
void stateHashBytes(StateHash* hash, const void* bytes, size_t count);

/* Feeds a 32-bit number into the hash. */
void stateHashUint32(StateHash* hash, uint32_t value);

/* Feeds a 64-bit number into the hash. */
void stateHashUint64(StateHash* hash, uint64_t value);
