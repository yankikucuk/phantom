#include "engine/core/byteStream.h"
#include "check.h"

#include <stdint.h>
#include <string.h>

/* Numbers are written lowest byte first, and texts carry their length. */
static void testWritesLittleEndian(void) {
    ByteWriter writer = {0};
    byteWriteNumber(&writer, 0x0102030405060708ULL, 8);
    byteWriteNumber(&writer, 0xabcd, 2);
    byteWriteText(&writer, "ok");
    const uint8_t expected[] = {8, 7, 6, 5, 4, 3, 2, 1, 0xcd, 0xab, 2, 0, 'o', 'k'};
    CHECK(!writer.failed);
    CHECK(writer.size == sizeof expected);
    CHECK(memcmp(writer.bytes, expected, sizeof expected) == 0);
    byteWriterRelease(&writer);
    CHECK(writer.bytes == NULL && writer.size == 0);
}

/* What a writer wrote, a reader reads back, and the writer grows past its first block. */
static void testRoundTrip(void) {
    ByteWriter writer = {0};
    for (uint32_t number = 0; number < 5000; number++) {
        byteWriteNumber(&writer, number, 4);
    }
    byteWriteText(&writer, "phantom");
    ByteReader reader = byteReaderOf(writer.bytes, writer.size);
    bool same = true;
    for (uint32_t number = 0; number < 5000; number++) {
        same &= byteReadNumber(&reader, 4) == number;
    }
    CHECK(same);
    char text[16];
    byteReadText(&reader, text, sizeof text);
    CHECK(strcmp(text, "phantom") == 0);
    CHECK(!reader.broken && byteReaderRemaining(&reader) == 0);
    byteWriterRelease(&writer);
}

/* Reading past the end breaks the reader for good, and a broken reader returns zeros. */
static void testReaderBreaks(void) {
    const uint8_t bytes[] = {1, 2, 3};
    ByteReader reader = byteReaderOf(bytes, sizeof bytes);
    CHECK(byteReadNumber(&reader, 2) == 0x0201);
    CHECK(byteReadNumber(&reader, 4) == 0);
    CHECK(reader.broken);
    CHECK(byteRead(&reader, 1) == NULL);
    CHECK(byteReaderRemaining(&reader) == 0);

    const uint8_t longText[] = {5, 0, 'a', 'b', 'c', 'd', 'e'};
    ByteReader textReader = byteReaderOf(longText, sizeof longText);
    char small[4] = "xyz";
    byteReadText(&textReader, small, sizeof small);
    CHECK(textReader.broken && small[0] == '\0');
}

int main(void) {
    testWritesLittleEndian();
    testRoundTrip();
    testReaderBreaks();
    return EXIT_SUCCESS;
}
