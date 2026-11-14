/*
 * The entry point of Phantom. It reads the settings from the command line
 * and starts a match, on a map or as a mission, which it then either shows
 * in a window with the interface of the local player, or runs headless and
 * reports its final state hash and the mission's outcome. Both ways can
 * record a replay or play one back, and a headless run can also draw its
 * last tick into a PNG file.
 */

#include "data/definitionsLoader.h"
#include "data/terrainSet.h"
#include "interface/interface.h"
#include "match/match.h"
#include "platform/graphics.h"
#include "platform/platform.h"
#include "render/camera.h"
#include "render/renderer.h"
#include "simulation/world.h"

#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The settings that a run can change. Zero ticks means no limit. */
typedef struct Settings {
    bool headless;
    uint32_t tickLimit;
    /* The view replaces the game's own choice when it is set. */
    bool viewChosen;
    ViewProjection view;
    /* A headless run draws its last tick into this PNG file when it is set. */
    const char* dumpPath;
    MatchSettings match;
} Settings;

static const Settings DEFAULT_SETTINGS = {
    .headless = false,
    .tickLimit = 0,
    .match = {.gameFolder = "games/proving", .mapName = "crossing", .seed = 1},
};

/* A headless run without a tick limit or a replay stops after this many ticks. */
static const uint32_t DEFAULT_HEADLESS_TICKS = 600;

/*
 * When a frame takes very long, for example while the window is dragged,
 * the simulation catches up by at most this many ticks. Otherwise slow
 * frames would cause ever more ticks and the game would never recover.
 */
static const uint64_t MAX_TICKS_PER_FRAME = 8;

static const uint64_t NANOSECONDS_PER_SECOND = 1000000000;

/* The window shows the interface of this player. Players count from zero here. */
static const uint8_t LOCAL_PLAYER = 0;

/* A frame dump leaves this many pixels of background around the map. */
static const float DUMP_MARGIN = 32.0F;

static void printUsage(void) {
    fprintf(stderr, "usage: phantom [--headless] [--ticks count] [--seed number]\n"
                    "               [--game folder] [--map name | --mission name]\n"
                    "               [--view front|isometric]\n"
                    "               [--record file.phr] [--replay file.phr]\n"
                    "               [--dump file.png]\n");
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

/* Reads an option that takes a text value, which must not be empty. */
static bool parseText(const char* option, const char* name, const char* value,
                      const char** result) {
    if (strcmp(option, name) != 0 || value[0] == '\0') {
        return false;
    }
    *result = value;
    return true;
}

static bool parseSettings(int argumentCount, char** arguments, Settings* settings) {
    *settings = DEFAULT_SETTINGS;
    MatchSettings* match = &settings->match;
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
        } else if (strcmp(option, "--view") == 0 &&
                   definitionsParseProjection(value, &settings->view)) {
            settings->viewChosen = true;
        } else if (strcmp(option, "--seed") == 0 && parseNumber(value, UINT64_MAX, &number)) {
            match->seed = number;
        } else if (!parseText(option, "--game", value, &match->gameFolder) &&
                   !parseText(option, "--map", value, &match->mapName) &&
                   !parseText(option, "--mission", value, &match->missionName) &&
                   !parseText(option, "--record", value, &match->recordPath) &&
                   !parseText(option, "--replay", value, &match->replayPath) &&
                   !parseText(option, "--dump", value, &settings->dumpPath)) {
            return false;
        }
        index++;
    }
    return true;
}

static Match* startMatch(const Settings* settings) {
    Match* match = malloc(sizeof *match);
    if (match == NULL) {
        fprintf(stderr, "phantom: there is not enough memory for the match\n");
        return NULL;
    }
    if (!matchStart(match, &settings->match)) {
        fprintf(stderr, "phantom: %s\n", match->error);
        free(match);
        return NULL;
    }
    return match;
}

/* Ends the match and reports a failed recording. It returns whether all went well. */
static bool endMatch(Match* match) {
    bool written = matchEnd(match);
    if (!written) {
        fprintf(stderr, "phantom: the replay could not be written completely\n");
    }
    free(match);
    return written;
}

/* Prints the outcome of a playback. It returns whether the replay was reproduced. */
static bool reportReplay(const Match* match) {
    if (match->reader.broken) {
        printf("replay broken after tick %" PRIu32 "\n", match->world.tick);
        return false;
    }
    if (match->firstMismatchTick != 0) {
        printf("replay differs from tick %" PRIu32 "\n", match->firstMismatchTick);
        return false;
    }
    printf("replay verified: %" PRIu32 " ticks, %" PRIu32 " hashes match\n", match->world.tick,
           match->hashesChecked);
    return true;
}

static bool shouldStop(const Match* match, const Settings* settings) {
    if (settings->tickLimit != 0 && match->world.tick >= settings->tickLimit) {
        return true;
    }
    return (match->replaying && match->replayFinished) || matchMissionOver(match);
}

/* Prints how the mission ended for every player whose outcome is decided, and its errors. */
static void reportMission(const Match* match) {
    const MissionStatus* status = matchMissionStatus(match);
    if (status == NULL) {
        return;
    }
    printf("mission:");
    const char* separator = " ";
    for (uint32_t player = 0; player < match->world.playerCount; player++) {
        if (status->outcomes[player] != MISSION_UNDECIDED) {
            printf("%splayer %u %s", separator, player + 1,
                   status->outcomes[player] == MISSION_WON ? "won" : "lost");
            separator = ", ";
        }
    }
    printf("%s\n", status->over ? "" : " undecided");
    if (missionErrorCount(match->mission) > 0) {
        printf("mission: %u script errors, the last: %s\n", missionErrorCount(match->mission),
               missionLastError(match->mission));
    }
}

/* Returns the game's view, with the projection that the command line chose, if any. */
static ViewDefinition chosenView(const Match* match, const Settings* settings) {
    ViewDefinition view = match->definitions.view;
    if (settings->viewChosen) {
        view.projection = settings->view;
    }
    return view;
}

/* Creates the renderer for the match's map, with the terrain set that the map names. */
static Renderer* createRenderer(Platform* platform, const Match* match, const Settings* settings) {
    TerrainSet terrainSet;
    char error[MATCH_ERROR_CAPACITY];
    if (!terrainSetLoad(settings->match.gameFolder, match->map.terrainSet, &match->definitions,
                        &terrainSet, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return NULL;
    }
    ViewDefinition view = chosenView(match, settings);
    return rendererCreate(platform, &match->definitions, &view, &match->map, &terrainSet,
                          settings->match.gameFolder);
}

/* Draws one frame of the scene offscreen and writes it to the file. */
static bool saveFrame(Platform* platform, Renderer* renderer, const Camera* camera,
                      const RenderScene* scene, const char* path) {
    renderFrame(renderer, camera, scene);
    GraphicsImage image;
    if (!graphicsReadFrame(platform, &image)) {
        return false;
    }
    bool saved = graphicsSaveImage(path, &image);
    graphicsFreeImage(&image);
    return saved;
}

/*
 * Draws the scene of a frame dump: the last tick of the match, with the
 * sidebar of the local player along the right edge of the image.
 */
static bool drawDump(Platform* platform, Renderer* renderer, const Camera* camera,
                     const Match* match, const char* path) {
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    Interface* interface = malloc(sizeof *interface);
    bool saved = false;
    if (snapshot != NULL && interface != NULL) {
        worldPublish(&match->world, snapshot);
        interfaceCreate(interface, LOCAL_PLAYER);
        InterfaceView view = {
            &match->definitions,
            &match->map,
            snapshot,
            NULL,
            camera->viewWidth + SIDEBAR_WIDTH,
            camera->viewHeight,
            rendererFonts(renderer),
            matchMissionStatus(match),
        };
        interfaceDescribe(interface, &view);
        RenderOverlay overlay = {0};
        RenderPanel panel;
        interfacePanel(interface, &panel);
        RenderScene scene = {
            &match->definitions, &match->map, snapshot, snapshot, 1.0F, &overlay, &panel,
        };
        saved = saveFrame(platform, renderer, camera, &scene, path);
    }
    free(interface);
    free(snapshot);
    return saved;
}

/*
 * Draws the last tick of a headless run into a PNG file, in an image just
 * large enough to show the whole map in the chosen view, with the sidebar
 * beside it.
 */
static bool dumpFrame(const Match* match, const Settings* settings) {
    ViewDefinition view = chosenView(match, settings);
    Camera camera;
    cameraCreate(&camera, &view, (float)match->map.width, (float)match->map.height);
    float width = 0.0F;
    float height = 0.0F;
    cameraMapExtent(&camera, &width, &height);
    int mapWidth = (int)ceilf(width + 2.0F * DUMP_MARGIN);
    int imageHeight = (int)ceilf(height + 2.0F * DUMP_MARGIN);
    cameraSetViewSize(&camera, (float)mapWidth, (float)imageHeight);
    Platform* platform = platformCreateOffscreen(mapWidth + SIDEBAR_WIDTH, imageHeight);
    Renderer* renderer = platform == NULL ? NULL : createRenderer(platform, match, settings);
    bool saved =
        renderer != NULL && drawDump(platform, renderer, &camera, match, settings->dumpPath);
    if (renderer != NULL) {
        rendererDestroy(renderer);
    }
    if (platform != NULL) {
        platformDestroy(platform);
    }
    if (saved) {
        printf("frame saved to %s\n", settings->dumpPath);
    }
    return saved;
}

static int runHeadless(const Settings* settings) {
    Match* match = startMatch(settings);
    if (match == NULL) {
        return EXIT_FAILURE;
    }
    Settings limited = *settings;
    if (limited.tickLimit == 0 && !match->replaying) {
        limited.tickLimit = DEFAULT_HEADLESS_TICKS;
    }
    while (!shouldStop(match, &limited)) {
        matchStep(match);
    }
    printf("tick %" PRIu32 " hash 0x%016" PRIx64 "\n", match->world.tick, worldHash(&match->world));
    reportMission(match);
    bool reproduced = !match->replaying || reportReplay(match);
    bool dumped = settings->dumpPath == NULL || dumpFrame(match, settings);
    bool written = endMatch(match);
    return reproduced && dumped && written ? EXIT_SUCCESS : EXIT_FAILURE;
}

/* The screen keeps the state of the window that lives across frames. */
typedef struct Screen {
    Platform* platform;
    Renderer* renderer;
    Camera camera;
    Interface interface;
    PlatformInput input;
    WorldSnapshot* previous;
    WorldSnapshot* current;
} Screen;

static void advanceTick(Match* match, Screen* screen) {
    WorldSnapshot* swap = screen->previous;
    screen->previous = screen->current;
    screen->current = swap;
    matchStep(match);
    worldPublish(&match->world, screen->current);
}

/*
 * Draws one frame. The map fills the window left of the sidebar, so the
 * camera's view is that area, and the sidebar covers the rest.
 */
static void drawFrame(Match* match, Screen* screen, float blend, float seconds) {
    int width = 0;
    int height = 0;
    platformWindowSize(screen->platform, &width, &height);
    float mapWidth = fmaxf((float)width - SIDEBAR_WIDTH, 1.0F);
    cameraSetViewSize(&screen->camera, mapWidth, (float)height);
    CommandQueue* queue = match->replaying ? NULL : &match->queue;
    InterfaceView view = {
        &match->definitions,
        &match->map,
        screen->current,
        queue,
        (float)width,
        (float)height,
        rendererFonts(screen->renderer),
        matchMissionStatus(match),
    };
    interfaceUpdate(&screen->interface, &screen->input, &screen->camera, &view, seconds);
    RenderOverlay overlay;
    interfaceOverlay(&screen->interface, &overlay);
    RenderPanel panel;
    interfacePanel(&screen->interface, &panel);
    RenderScene scene = {
        &match->definitions,
        &match->map,
        screen->previous,
        screen->current,
        blend,
        &overlay,
        &panel,
    };
    renderFrame(screen->renderer, &screen->camera, &scene);
}

/*
 * Runs the main loop. The simulation advances in fixed ticks paid for out
 * of an accumulator of elapsed time, and every frame is drawn between the
 * last two ticks, using the time left in the accumulator as the blend.
 */
static void runMainLoop(Match* match, Screen* screen, const Settings* settings) {
    worldPublish(&match->world, screen->previous);
    worldPublish(&match->world, screen->current);
    uint64_t tickLength = NANOSECONDS_PER_SECOND / match->definitions.ticksPerSecond;
    uint64_t accumulator = 0;
    uint64_t lastTime = platformNanoseconds();
    bool reported = false;
    while (platformPollEvents(screen->platform, &screen->input)) {
        uint64_t now = platformNanoseconds();
        uint64_t elapsed = now - lastTime;
        lastTime = now;
        accumulator += elapsed;
        if (accumulator > MAX_TICKS_PER_FRAME * tickLength) {
            accumulator = MAX_TICKS_PER_FRAME * tickLength;
        }
        while (accumulator >= tickLength && !shouldStop(match, settings)) {
            advanceTick(match, screen);
            accumulator -= tickLength;
        }
        if (settings->tickLimit != 0 && match->world.tick >= settings->tickLimit) {
            return;
        }
        /* A finished replay stays on the screen until the window is closed. */
        if (match->replaying && match->replayFinished && !reported) {
            reportReplay(match);
            reported = true;
        }
        float blend = (float)accumulator / (float)tickLength;
        if (shouldStop(match, settings)) {
            blend = 1.0F;
        }
        drawFrame(match, screen, blend, (float)elapsed / (float)NANOSECONDS_PER_SECOND);
    }
}

static int runWindowed(const Settings* settings) {
    Match* match = startMatch(settings);
    if (match == NULL) {
        return EXIT_FAILURE;
    }
    Screen screen = {0};
    screen.previous = malloc(sizeof(WorldSnapshot));
    screen.current = malloc(sizeof(WorldSnapshot));
    screen.platform = platformCreate("Phantom", 1280, 720);
    if (screen.platform != NULL) {
        screen.renderer = createRenderer(screen.platform, match, settings);
    }
    bool ready = screen.previous != NULL && screen.current != NULL && screen.renderer != NULL;
    if (ready) {
        ViewDefinition view = chosenView(match, settings);
        cameraCreate(&screen.camera, &view, (float)match->map.width, (float)match->map.height);
        interfaceCreate(&screen.interface, LOCAL_PLAYER);
        runMainLoop(match, &screen, settings);
    }
    /* The renderer's textures and buffers belong to the platform's device, so it goes first. */
    if (screen.renderer != NULL) {
        rendererDestroy(screen.renderer);
    }
    if (screen.platform != NULL) {
        platformDestroy(screen.platform);
    }
    free(screen.previous);
    free(screen.current);
    bool written = endMatch(match);
    return ready && written ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argumentCount, char** arguments) {
    Settings settings;
    if (!parseSettings(argumentCount, arguments, &settings)) {
        printUsage();
        return EXIT_FAILURE;
    }
    return settings.headless ? runHeadless(&settings) : runWindowed(&settings);
}
