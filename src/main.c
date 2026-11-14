/*
 * The entry point of Phantom. It reads the settings from the command line
 * and then either opens a window and runs the main loop, or runs the
 * simulation headless and prints its final state hash.
 */

#include "platform/platform.h"
#include "render/renderer.h"
#include "simulation/world.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The settings that a run can change. Zero ticks means no limit. */
typedef struct Settings {
    bool headless;
    uint32_t tickLimit;
    uint32_t ticksPerSecond;
    uint64_t seed;
} Settings;

static const Settings DEFAULT_SETTINGS = {
    .headless = false,
    .tickLimit = 0,
    .ticksPerSecond = 30,
    .seed = 1,
};

/* A headless run without a tick limit stops after this many ticks. */
static const uint32_t DEFAULT_HEADLESS_TICKS = 600;

/*
 * When a frame takes very long, for example while the window is dragged,
 * the simulation catches up by at most this many ticks. Otherwise slow
 * frames would cause ever more ticks and the game would never recover.
 */
static const uint64_t MAX_TICKS_PER_FRAME = 8;

static const uint64_t NANOSECONDS_PER_SECOND = 1000000000;

static void printUsage(void) {
    fprintf(stderr, "usage: phantom [--headless] [--ticks count] [--tick-rate ticks-per-second] "
                    "[--seed number]\n");
}

/* Reads a whole decimal number between 1 and the maximum, inclusive. */
static bool parseNumber(const char* text, uint64_t maximum, uint64_t* result) {
    char* end = NULL;
    unsigned long long value = strtoull(text, &end, 10);
    if (text[0] < '0' || text[0] > '9' || *end != '\0' || value == 0 || value > maximum) {
        return false;
    }
    *result = value;
    return true;
}

static bool parseSettings(int argumentCount, char** arguments, Settings* settings) {
    *settings = DEFAULT_SETTINGS;
    for (int index = 1; index < argumentCount; index++) {
        const char* option = arguments[index];
        const char* value = index + 1 < argumentCount ? arguments[index + 1] : "";
        uint64_t number = 0;
        if (strcmp(option, "--headless") == 0) {
            settings->headless = true;
            continue;
        }
        if (strcmp(option, "--ticks") == 0 && parseNumber(value, UINT32_MAX, &number)) {
            settings->tickLimit = (uint32_t)number;
        } else if (strcmp(option, "--tick-rate") == 0 && parseNumber(value, 1000, &number)) {
            settings->ticksPerSecond = (uint32_t)number;
        } else if (strcmp(option, "--seed") == 0 && parseNumber(value, UINT64_MAX, &number)) {
            settings->seed = number;
        } else {
            return false;
        }
        index++;
    }
    return true;
}

/* Creates the world with one marker in the middle. */
static bool createWorld(World* world, const Settings* settings) {
    if (!worldCreate(world, settings->seed, settings->ticksPerSecond)) {
        fprintf(stderr, "phantom: the world could not be created\n");
        return false;
    }
    Fixed middle = fixedFromInt(WORLD_SIZE / 2);
    worldSpawn(world, (WorldPosition){middle, middle, 0});
    return true;
}

static int runHeadless(const Settings* settings) {
    World world;
    if (!createWorld(&world, settings)) {
        return EXIT_FAILURE;
    }
    uint32_t ticks = settings->tickLimit != 0 ? settings->tickLimit : DEFAULT_HEADLESS_TICKS;
    for (uint32_t tick = 0; tick < ticks; tick++) {
        worldTick(&world, NULL, 0);
    }
    printf("tick %" PRIu32 " hash 0x%016" PRIx64 "\n", world.tick, worldHash(&world));
    worldDestroy(&world);
    return EXIT_SUCCESS;
}

/*
 * Runs the main loop. The simulation advances in fixed ticks paid for out
 * of an accumulator of elapsed time, and every frame is drawn between the
 * last two ticks, using the time left in the accumulator as the blend.
 */
static void runMainLoop(Platform* platform, World* world, const Settings* settings) {
    WorldSnapshot snapshots[2];
    WorldSnapshot* previous = &snapshots[0];
    WorldSnapshot* current = &snapshots[1];
    worldPublish(world, previous);
    worldPublish(world, current);

    uint64_t tickLength = NANOSECONDS_PER_SECOND / settings->ticksPerSecond;
    uint64_t accumulator = 0;
    uint64_t lastTime = platformNanoseconds();
    while (platformPollEvents(platform)) {
        uint64_t now = platformNanoseconds();
        accumulator += now - lastTime;
        lastTime = now;
        if (accumulator > MAX_TICKS_PER_FRAME * tickLength) {
            accumulator = MAX_TICKS_PER_FRAME * tickLength;
        }
        while (accumulator >= tickLength) {
            WorldSnapshot* swap = previous;
            previous = current;
            current = swap;
            worldTick(world, NULL, 0);
            worldPublish(world, current);
            accumulator -= tickLength;
        }
        if (settings->tickLimit != 0 && world->tick >= settings->tickLimit) {
            return;
        }
        float blend = (float)accumulator / (float)tickLength;
        renderFrame(platform, previous, current, blend);
    }
}

static int runWindowed(const Settings* settings) {
    World world;
    if (!createWorld(&world, settings)) {
        return EXIT_FAILURE;
    }
    Platform* platform = platformCreate("Phantom", 1280, 720);
    if (platform == NULL) {
        worldDestroy(&world);
        return EXIT_FAILURE;
    }
    runMainLoop(platform, &world, settings);
    platformDestroy(platform);
    worldDestroy(&world);
    return EXIT_SUCCESS;
}

int main(int argumentCount, char** arguments) {
    Settings settings;
    if (!parseSettings(argumentCount, arguments, &settings)) {
        printUsage();
        return EXIT_FAILURE;
    }
    return settings.headless ? runHeadless(&settings) : runWindowed(&settings);
}
