#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Byte streams for the binary files of the engine, such as the sections of
 * a saved game. Numbers are written little-endian with a given number of
 * bytes, so a file reads the same on every machine, whatever the layout of
 * the structures in memory. A text is its length as two bytes followed by
 * its bytes.
 *
 * Neither stream stops at the first error. A writer that runs out of
 * memory and a reader that runs past its end only remember the failure,
 * and every later call does nothing, so a caller checks once at the end.
 */

/* A buffer that grows while bytes are written. The caller frees it with byteWriterRelease. */
typedef struct ByteWriter {
    uint8_t* bytes;
    size_t size;
    size_t capacity;
    bool failed;
} ByteWriter;

/* A cursor over bytes that the caller owns. A broken reader returns zeros and NULL. */
typedef struct ByteReader {
    const uint8_t* bytes;
    size_t size;
    size_t offset;
    bool broken;
} ByteReader;

/* Appends bytes. */
void byteWrite(ByteWriter* writer, const void* bytes, size_t count);

/* Appends the lowest byteCount bytes of a number, lowest first. byteCount is at most 8. */
void byteWriteNumber(ByteWriter* writer, uint64_t value, size_t byteCount);

/* Appends a text of at most 65535 bytes; a longer text fails the writer. */
void byteWriteText(ByteWriter* writer, const char* text);

/* Frees the writer's buffer and leaves it empty. */
void byteWriterRelease(ByteWriter* writer);

/* Starts reading the given bytes. */
ByteReader byteReaderOf(const uint8_t* bytes, size_t size);

/* Returns the next bytes and moves past them, or NULL when fewer remain. */
const uint8_t* byteRead(ByteReader* reader, size_t count);

/* Reads a number of byteCount bytes, lowest first. */
uint64_t byteReadNumber(ByteReader* reader, size_t byteCount);

/*
 * Reads a text into a buffer of the given capacity and ends it with a zero
 * byte. A text that does not fit breaks the reader and leaves the buffer
 * empty.
 */
void byteReadText(ByteReader* reader, char* buffer, size_t capacity);

/* Returns how many bytes are left to read. */
size_t byteReaderRemaining(const ByteReader* reader);
