#pragma once

#include "check.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

/*
 * Small file helpers for the tests that build folders of their own in the
 * test output folder, written once for POSIX systems and Windows.
 */

/* Creates a folder, and does nothing when it exists already. */
static inline void makeTestFolder(const char* path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0755);
#endif
}

/* Copies a whole file, which the tests keep small. */
static inline void copyTestFile(const char* from, const char* to) {
    FILE* source = fopen(from, "rb");
    CHECK(source != NULL);
    long length = -1;
    if (fseek(source, 0, SEEK_END) == 0) {
        length = ftell(source);
    }
    CHECK(length >= 0 && fseek(source, 0, SEEK_SET) == 0);
    unsigned char* bytes = malloc((size_t)length + 1);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)length, source) == (size_t)length);
    fclose(source);
    FILE* target = fopen(to, "wb");
    CHECK(target != NULL && fwrite(bytes, 1, (size_t)length, target) == (size_t)length);
    fclose(target);
    free(bytes);
}
