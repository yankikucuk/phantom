/*
 * Runs every fuzz target over its seeds and many mutations of them on
 * every build, so the readers of outside data meet broken input all the
 * time and not only in a fuzzing session. The seeds come from a short game
 * played on the crossing; the mutations flip, overwrite, insert, remove and
 * cut bytes, chosen by a fixed seed so every run tries the same inputs. A
 * target must not crash; the sanitize build also catches reads and writes
 * out of bounds. The seeds are written to fuzzCorpus/<target> in the test
 * output, where a libFuzzer session can start from them.
 */

#include "check.h"
#include "fuzzTargets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#endif

/* Makes a folder; one that exists already is fine. */
static void makeFolder(const char* path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0755);
#endif
}

enum {
    MAX_SEEDS = 8,
    /* Each target tries this many mutations of its seeds. */
    MUTATIONS = 1500,
    PATH_CAPACITY = 1024,
};

typedef struct Seeds {
    uint32_t count;
    uint8_t* bytes[MAX_SEEDS];
    size_t sizes[MAX_SEEDS];
    const char* name;
} Seeds;

static uint64_t randomState = 0x9E3779B97F4A7C15ULL;

static uint32_t nextRandom(void) {
    randomState ^= randomState << 13;
    randomState ^= randomState >> 7;
    randomState ^= randomState << 17;
    return (uint32_t)(randomState >> 32);
}

static void keepSeed(const uint8_t* bytes, size_t size, void* context) {
    Seeds* seeds = context;
    if (seeds->count == MAX_SEEDS) {
        return;
    }
    uint8_t* copy = malloc(size > 0 ? size : 1);
    CHECK(copy != NULL);
    memcpy(copy, bytes, size);
    seeds->bytes[seeds->count] = copy;
    seeds->sizes[seeds->count] = size;
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, PHANTOM_TEST_OUTPUT "/fuzzCorpus/%s/seed%u", seeds->name,
             seeds->count);
    FILE* file = fopen(path, "wb");
    if (file != NULL) {
        fwrite(bytes, 1, size, file);
        fclose(file);
    }
    seeds->count++;
}

/* Changes a copy of the seed in one of several ways, as fuzzers do. */
static size_t mutate(const uint8_t* seed, size_t size, uint8_t* out, size_t capacity) {
    size_t length = size < capacity ? size : capacity;
    memcpy(out, seed, length);
    uint32_t changes = 1 + nextRandom() % 4;
    for (uint32_t change = 0; change < changes && length > 0; change++) {
        size_t at = nextRandom() % length;
        switch (nextRandom() % 6) {
        case 0:
            out[at] ^= (uint8_t)(1U << (nextRandom() % 8));
            break;
        case 1: {
            /* An extreme number, as counts and sizes are the weak places. */
            static const uint8_t extremes[] = {0x00, 0x01, 0x7F, 0x80, 0xFF};
            size_t width = 1 + nextRandom() % 4;
            for (size_t index = 0; index < width && at + index < length; index++) {
                out[at + index] = extremes[nextRandom() % sizeof extremes];
            }
            break;
        }
        case 2:
            if (length < capacity) {
                memmove(out + at + 1, out + at, length - at);
                out[at] = (uint8_t)nextRandom();
                length++;
            }
            break;
        case 3:
            memmove(out + at, out + at + 1, length - at - 1);
            length--;
            break;
        case 4:
            length = at;
            break;
        default:
            out[at] = (uint8_t)nextRandom();
            break;
        }
    }
    return length;
}

static void runTarget(const FuzzTargetInfo* info) {
    Seeds seeds = {.name = info->name};
    char folder[PATH_CAPACITY];
    snprintf(folder, sizeof folder, PHANTOM_TEST_OUTPUT "/fuzzCorpus/%s", info->name);
    makeFolder(folder);
    CHECK(fuzzTargetSeeds(info->name, keepSeed, &seeds) && seeds.count > 0);
    size_t largest = 0;
    for (uint32_t number = 0; number < seeds.count; number++) {
        info->target(seeds.bytes[number], seeds.sizes[number]);
        largest = seeds.sizes[number] > largest ? seeds.sizes[number] : largest;
    }
    size_t capacity = largest + 64;
    uint8_t* input = malloc(capacity);
    CHECK(input != NULL);
    for (uint32_t round = 0; round < MUTATIONS; round++) {
        uint32_t number = nextRandom() % seeds.count;
        size_t size = mutate(seeds.bytes[number], seeds.sizes[number], input, capacity);
        info->target(input, size);
    }
    /* Nothing at all, and a single byte, are inputs too. */
    info->target(input, 0);
    info->target(input, 1);
    free(input);
    for (uint32_t number = 0; number < seeds.count; number++) {
        free(seeds.bytes[number]);
    }
    printf("fuzzSmokeTest: %s survived %u inputs\n", info->name, MUTATIONS + seeds.count + 2);
}

int main(void) {
    makeFolder(PHANTOM_TEST_OUTPUT "/fuzzCorpus");
    CHECK(fuzzTargetsPrepare(PHANTOM_GAME_FOLDER, PHANTOM_TEST_OUTPUT));
    for (uint32_t index = 0; index < FUZZ_TARGET_COUNT; index++) {
        runTarget(&FUZZ_TARGETS[index]);
    }
    fuzzTargetsRelease();
    return EXIT_SUCCESS;
}
