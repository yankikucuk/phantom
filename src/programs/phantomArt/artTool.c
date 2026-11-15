/*
 * The art tool phantomArt turns a game's models into the sprites that the
 * engine draws, as docs/decisions/spritesAndViews.md,
 * docs/decisions/thirdMilestoneSecondPart.md and
 * docs/decisions/tenthMilestoneArt.md describe. It has two commands. The
 * game folder defaults to the current folder and the frames to
 * build/art/frames in it; the render scripts are tools/blender when the
 * tool runs in the engine's repository and the kit's own otherwise:
 *
 *   phantomArt render [--game folder] [--frames folder] [--blender program]
 *                     [--tools folder] [--jobs count] [--both-views] [--force]
 *   phantomArt pack [--game folder] [--frames folder] [--both-views]
 *
 * With --mod, the tool works on a mod: the mod's definitions join the
 * game's, and it renders and packs only the sprites whose recipes lie in
 * the mod's models folder, into the mod's sprites folder, which the
 * engine loads beside the game's.
 *
 * The render command finds every sprite that the game's definitions name,
 * reads its recipe from the models folder and runs Blender without a
 * window on tools/blender/renderSprites.py, which renders the frames into
 * the frames folder. Several models render at once, one Blender each, up
 * to the job count; every model writes only its own folder, so the frames
 * are the same whatever the count. A game draws only the camera view of
 * its game.lua, so only that view is rendered and packed unless
 * --both-views asks for both. A view of a sprite whose model script,
 * recipe, render scripts, Blender version and view settings have not
 * changed since its last render is skipped. The pack command packs the
 * rendered frames into atlas pages and a frame index in the game's
 * sprites folder.
 */

#include "engine/art/renderCache.h"
#include "engine/platform/childProcess.h"
#include "engine/terrain/propSet.h"
#include "phantom/game.h"
#include "strategy/art/recipe.h"
#include "strategy/art/spritePackage.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mods.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    ERROR_CAPACITY = 512,
    PATH_CAPACITY = 512,
    VERSION_CAPACITY = 256,
    VIEW_COUNT = 2,
    /* A change to the job file or the frame layout raises this number, so all is rendered again. */
    JOB_FORMAT = 2,
    /* The most Blenders that run at once; more would only share the same cores. */
    MAX_JOBS = 16,
    /* A machine with at least this many cores runs two Blenders unless told otherwise. */
    DEFAULT_JOBS_FROM_CORES = 8,
    /* How long the tool waits between looks at the running Blenders. */
    POLL_MILLISECONDS = 100,
};

static const char* const VIEW_NAMES[VIEW_COUNT] = {"front", "isometric"};
static const ViewProjection VIEW_PROJECTIONS[VIEW_COUNT] = {VIEW_FRONT, VIEW_ISOMETRIC};

#ifdef __APPLE__
static const char* const DEFAULT_BLENDER = "/Applications/Blender.app/Contents/MacOS/Blender";
#else
static const char* const DEFAULT_BLENDER = "blender";
#endif

typedef struct ToolSettings {
    bool render;
    const char* gameFolder;
    /*
     * The folder of a mod, or NULL: the tool then renders and packs only
     * the sprites whose recipes the mod brings, into the mod's sprites.
     */
    const char* mod;
    const char* framesFolder;
    const char* blender;
    const char* toolsFolder;
    bool force;
    /* Whether both camera views are rendered and packed, instead of the game's own. */
    bool bothViews;
    /* How many Blenders may run at once, or zero to let the tool choose. */
    uint32_t jobs;
} ToolSettings;

/* Everything the commands share: the settings, the game's view and the recipes of its sprites. */
typedef struct ArtWork {
    ToolSettings settings;
    /* The folders of the game and of the mod being worked on, where recipes and props are found. */
    ContentFolders content;
    GameDefinitions definitions;
    SpriteSettings sprites;
    PackageViews views;
    /* The first line that Blender prints for --version, which the render keys include. */
    char blenderVersion[VERSION_CAPACITY];
    uint32_t recipeCount;
    /* Every entity type and every prop may name a sprite of its own. */
    Recipe recipes[DEFINITIONS_MAX_ENTITY_TYPES + PROP_SET_MAX_PROPS];
} ArtWork;

static void printUsage(void) {
    fprintf(stderr, "usage: phantomArt render [--game folder] [--mod folder] [--frames folder]\n"
                    "                         [--blender program] [--tools folder] [--jobs count]\n"
                    "                         [--both-views] [--force]\n"
                    "       phantomArt pack [--game folder] [--mod folder] [--frames folder]\n"
                    "                       [--both-views]\n");
}

/* Tells whether a file can be opened for reading. */
static bool fileExists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

/*
 * Chooses the folder of the render scripts when the command line names
 * none: tools/blender when the tool runs in the engine's repository, or
 * else the scripts that the kit installs beside the tool, in
 * share/phantom/blender next to its bin folder.
 */
static void chooseToolsFolder(const char* program, ToolSettings* settings, char* buffer,
                              size_t capacity) {
    if (fileExists("tools/blender/renderSprites.py")) {
        return;
    }
    const char* slash = strrchr(program, '/');
    const char* backslash = strrchr(program, '\\');
    if (backslash != NULL && (slash == NULL || backslash > slash)) {
        slash = backslash;
    }
    int folderLength = slash != NULL ? (int)(slash - program) : 1;
    const char* folder = slash != NULL ? program : ".";
    snprintf(buffer, capacity, "%.*s/../share/phantom/blender", folderLength, folder);
    settings->toolsFolder = buffer;
}

/* Reads the job count, a whole number from 1 to MAX_JOBS. */
static bool parseJobs(const char* value, uint32_t* jobs) {
    char* end = NULL;
    long count = strtol(value, &end, 10);
    if (end == value || *end != '\0' || count < 1 || count > MAX_JOBS) {
        return false;
    }
    *jobs = (uint32_t)count;
    return true;
}

/* Reads an option without a value. It returns false when the option is not one of them. */
static bool parseSwitch(const char* option, ToolSettings* settings) {
    if (strcmp(option, "--force") == 0 && settings->render) {
        settings->force = true;
    } else if (strcmp(option, "--both-views") == 0) {
        settings->bothViews = true;
    } else {
        return false;
    }
    return true;
}

/* Reads an option with its value. It returns false when the option or the value is wrong. */
static bool parseValue(const char* option, const char* value, ToolSettings* settings) {
    if (strcmp(option, "--game") == 0) {
        settings->gameFolder = value;
    } else if (strcmp(option, "--mod") == 0) {
        settings->mod = value;
    } else if (strcmp(option, "--frames") == 0) {
        settings->framesFolder = value;
    } else if (strcmp(option, "--blender") == 0 && settings->render) {
        settings->blender = value;
    } else if (strcmp(option, "--tools") == 0 && settings->render) {
        settings->toolsFolder = value;
    } else if (strcmp(option, "--jobs") == 0 && settings->render) {
        return parseJobs(value, &settings->jobs);
    } else {
        return false;
    }
    return true;
}

static bool parseSettings(int argumentCount, char** arguments, ToolSettings* settings) {
    *settings = (ToolSettings){
        .gameFolder = ".",
        .framesFolder = "build/art/frames",
        .blender = getenv("PHANTOM_BLENDER") != NULL ? getenv("PHANTOM_BLENDER") : DEFAULT_BLENDER,
        .toolsFolder = "tools/blender",
    };
    if (argumentCount < 2) {
        return false;
    }
    static char installedTools[PATH_CAPACITY];
    chooseToolsFolder(arguments[0], settings, installedTools, sizeof installedTools);
    settings->render = strcmp(arguments[1], "render") == 0;
    if (!settings->render && strcmp(arguments[1], "pack") != 0) {
        return false;
    }
    for (int index = 2; index < argumentCount; index++) {
        const char* option = arguments[index];
        if (parseSwitch(option, settings)) {
            continue;
        }
        if (index + 1 >= argumentCount || !parseValue(option, arguments[index + 1], settings)) {
            return false;
        }
        index++;
    }
    return true;
}

static bool knowsRecipe(const ArtWork* work, const char* name) {
    for (uint32_t number = 0; number < work->recipeCount; number++) {
        if (strcmp(work->recipes[number].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* Returns the folder that the sprites are written to: the mod's, or else the game's. */
static const char* workFolder(const ArtWork* work) {
    return work->settings.mod != NULL ? work->settings.mod : work->settings.gameFolder;
}

/*
 * Loads the recipe of a sprite, unless it is unnamed or loaded already,
 * from the folder of the work. Working on a mod, a sprite whose recipe the
 * mod does not bring is the game's, and is left to the game's sheet.
 */
static bool addRecipe(ArtWork* work, const char* sprite, char* error, size_t errorCapacity) {
    if (sprite[0] == '\0' || knowsRecipe(work, sprite)) {
        return true;
    }
    char recipeFile[PATH_CAPACITY];
    snprintf(recipeFile, sizeof recipeFile, "models/%s.lua", sprite);
    if (work->settings.mod != NULL &&
        strcmp(contentFolderOf(&work->content, recipeFile), work->settings.mod) != 0) {
        return true;
    }
    if (work->recipeCount == sizeof work->recipes / sizeof work->recipes[0]) {
        snprintf(error, errorCapacity, "the game names too many sprites");
        return false;
    }
    bool loaded = recipeLoad(workFolder(work), sprite, &work->recipes[work->recipeCount], error,
                             errorCapacity);
    work->recipeCount += loaded;
    return loaded;
}

/*
 * Loads the definitions, the sprite settings and the recipe of every
 * sprite that the entity types, their projectiles and the props of the
 * game name.
 */
static bool loadWork(ArtWork* work) {
    char error[ERROR_CAPACITY];
    const char* game = work->settings.gameFolder;
    static PropSet props;
    static ModSet mods;
    const char* paths[] = {work->settings.mod};
    uint32_t allParts = PHANTOM_MOD_DEFINITIONS | PHANTOM_MOD_MAPS | PHANTOM_MOD_MISSIONS |
                        PHANTOM_MOD_OPPONENTS | PHANTOM_MOD_BEHAVIOURS;
    bool loaded = work->settings.mod == NULL ||
                  modsLoad(&mods, paths, 1, work->settings.mod, allParts, error, sizeof error);
    const ModSet* activeMods = work->settings.mod != NULL ? &mods : NULL;
    work->content = modsContent(activeMods, game);
    loaded =
        loaded &&
        definitionsLoadForGame(game, NULL, activeMods, &work->definitions, error, sizeof error) &&
        spriteSettingsLoad(game, &work->sprites, error, sizeof error) &&
        propSetLoad(&work->content, &props, error, sizeof error);
    for (uint32_t type = 0; loaded && type < work->definitions.entityTypeCount; type++) {
        const EntityDefinition* entityType = &work->definitions.entityTypes[type];
        loaded = addRecipe(work, entityType->sprite, error, sizeof error) &&
                 addRecipe(work, entityType->weapon.projectile.sprite, error, sizeof error);
    }
    for (uint32_t prop = 0; loaded && prop < props.count; prop++) {
        loaded = addRecipe(work, props.props[prop].sprite, error, sizeof error);
    }
    if (!loaded) {
        fprintf(stderr, "phantomArt: %s\n", error);
    }
    return loaded;
}

/* Returns the seconds of a monotonic-enough clock, which only times the renders. */
static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* Writes a JSON string, escaping the characters that JSON requires. */
static void writeJsonText(FILE* file, const char* text) {
    fputc('"', file);
    for (const char* letter = text; *letter != '\0'; letter++) {
        if (*letter == '"' || *letter == '\\') {
            fputc('\\', file);
        }
        fputc(*letter, file);
    }
    fputc('"', file);
}

/* Chooses the views to work on: both when asked, or else the one that the game's view uses. */
static void chooseViews(ArtWork* work) {
    if (work->settings.bothViews) {
        work->views = PACKAGE_BOTH_VIEWS;
    } else {
        work->views = work->definitions.view.projection == VIEW_FRONT ? PACKAGE_FRONT_VIEW
                                                                      : PACKAGE_ISOMETRIC_VIEW;
    }
}

/*
 * Asks Blender for its version, whose first line goes into every render
 * key, so that frames rendered by another version of Blender are rendered
 * again.
 */
static bool readBlenderVersion(ArtWork* work) {
    const char* arguments[] = {work->settings.blender, "--version", NULL};
    char output[VERSION_CAPACITY];
    if (!childProcessRunForOutput(arguments, output, sizeof output)) {
        fprintf(stderr, "phantomArt: %s --version did not run; name Blender with --blender\n",
                work->settings.blender);
        return false;
    }
    output[strcspn(output, "\r\n")] = '\0';
    snprintf(work->blenderVersion, sizeof work->blenderVersion, "%s", output);
    printf("rendering with %s\n", work->blenderVersion);
    return true;
}

static void writeJobParts(FILE* file, const Recipe* recipe) {
    fprintf(file, "  \"parts\": [\n");
    for (uint32_t number = 0; number < recipe->partCount; number++) {
        const RecipePart* part = &recipe->parts[number];
        fprintf(file,
                "    {\"name\": \"%s\", \"turns\": %s, \"pivot\": [%.6f, %.6f], \"animations\": [",
                part->name, part->turns ? "true" : "false", (double)part->pivotX / FIXED_ONE,
                (double)part->pivotY / FIXED_ONE);
        for (uint32_t animation = 0; animation < part->animationCount; animation++) {
            fprintf(file, "%s{\"name\": \"%s\", \"frames\": %u}", animation > 0 ? ", " : "",
                    part->animations[animation].name, part->animations[animation].frameCount);
        }
        fprintf(file, "]}%s\n", number + 1 < recipe->partCount ? "," : "");
    }
    fprintf(file, "  ],\n");
}

/* Writes the job file that renderSprites.py reads, for the views that are stale. */
static bool writeJob(const ArtWork* work, const Recipe* recipe, const char* folder,
                     const char* jobPath, const bool stale[VIEW_COUNT]) {
    FILE* file = fopen(jobPath, "w");
    if (file == NULL) {
        return false;
    }
    char path[PATH_CAPACITY];
    fprintf(file, "{\n  \"model\": ");
    snprintf(path, sizeof path, "%s/models/%s", workFolder(work), recipe->model);
    writeJsonText(file, path);
    fprintf(file, ",\n  \"output\": ");
    writeJsonText(file, folder);
    fprintf(file, ",\n  \"blend\": ");
    snprintf(path, sizeof path, "%s/%s.blend", folder, recipe->name);
    writeJsonText(file, path);
    const ViewDefinition* view = &work->definitions.view;
    fprintf(file,
            ",\n  \"pitch\": %u,\n  \"pixelsPerCell\": %u,\n  \"scale\": %u,\n"
            "  \"alignment\": %u,\n  \"facings\": %u,\n",
            view->pitchDegrees, view->pixelsPerCell, work->sprites.scale,
            packageAlignment(&work->sprites), recipe->facingCount);
    writeJobParts(file, recipe);
    fprintf(file, "  \"views\": [");
    bool first = true;
    for (uint32_t number = 0; number < VIEW_COUNT; number++) {
        if (stale[number]) {
            fprintf(file, "%s\"%s\"", first ? "" : ", ", VIEW_NAMES[number]);
            first = false;
        }
    }
    fprintf(file, "]\n}\n");
    bool written = !ferror(file);
    return fclose(file) == 0 && written;
}

/* Hashes everything that the frames of a recipe in one view depend on. */
static bool renderKeyOf(const ArtWork* work, const Recipe* recipe, uint32_t view, uint64_t* key) {
    const char* game = workFolder(work);
    const char* tools = work->settings.toolsFolder;
    char paths[4][PATH_CAPACITY];
    snprintf(paths[0], PATH_CAPACITY, "%s/models/%s", game, recipe->model);
    snprintf(paths[1], PATH_CAPACITY, "%s/models/%s.lua", game, recipe->name);
    snprintf(paths[2], PATH_CAPACITY, "%s/renderSprites.py", tools);
    snprintf(paths[3], PATH_CAPACITY, "%s/modelKit.py", tools);
    StateHash hash = renderKeyBegin();
    for (int file = 0; file < 4; file++) {
        if (!renderKeyAddFile(&hash, paths[file])) {
            fprintf(stderr, "phantomArt: %s cannot be read\n", paths[file]);
            return false;
        }
    }
    const ViewDefinition* definition = &work->definitions.view;
    renderKeyAddNumber(&hash, JOB_FORMAT);
    renderKeyAddNumber(&hash, definition->pitchDegrees);
    renderKeyAddNumber(&hash, definition->pixelsPerCell);
    renderKeyAddNumber(&hash, work->sprites.scale);
    renderKeyAddNumber(&hash, packageAlignment(&work->sprites));
    renderKeyAddText(&hash, work->blenderVersion);
    renderKeyAddText(&hash, VIEW_NAMES[view]);
    *key = hash.value;
    return true;
}

/* A model to render: the views whose frames are stale, their keys, and its Blender once started. */
typedef struct RenderTask {
    const Recipe* recipe;
    char folder[PATH_CAPACITY];
    bool stale[VIEW_COUNT];
    uint64_t keys[VIEW_COUNT];
    ChildProcess* process;
    double started;
} RenderTask;

static void stampPathOf(const RenderTask* task, uint32_t view, char* buffer, size_t capacity) {
    snprintf(buffer, capacity, "%s/%s/stamp.txt", task->folder, VIEW_NAMES[view]);
}

/*
 * Finds the views of a recipe whose frames are stale. It returns false
 * when a file of the key cannot be read; a recipe with nothing stale is
 * reported as skipped.
 */
static bool prepareTask(const ArtWork* work, const Recipe* recipe, RenderTask* task) {
    *task = (RenderTask){.recipe = recipe};
    snprintf(task->folder, sizeof task->folder, "%s/%s", work->settings.framesFolder, recipe->name);
    for (uint32_t view = 0; view < VIEW_COUNT; view++) {
        if (!packageIncludesView(work->views, VIEW_PROJECTIONS[view])) {
            continue;
        }
        if (!renderKeyOf(work, recipe, view, &task->keys[view])) {
            return false;
        }
        char stamp[PATH_CAPACITY + 32];
        stampPathOf(task, view, stamp, sizeof stamp);
        task->stale[view] = work->settings.force || !renderCacheIsCurrent(stamp, task->keys[view]);
    }
    return true;
}

static bool hasStaleView(const RenderTask* task) {
    return task->stale[0] || task->stale[1];
}

/*
 * Chooses how many Blenders run at once. Cycles already spreads one render
 * over every core, so the default is small; see tenthMilestoneArt.md for
 * the measurements behind it.
 */
static uint32_t jobCount(const ArtWork* work) {
    if (work->settings.jobs > 0) {
        return work->settings.jobs;
    }
    /* Two Blenders fill the gaps that one leaves between renders; more only share the cores. */
    return childProcessCoreCount() >= DEFAULT_JOBS_FROM_CORES ? 2 : 1;
}

/*
 * Starts Blender on a task's job, with its output in a log beside the
 * frames. The stale stamps go first, so a failed render is never skipped
 * later. The cores are shared out between the Blenders that run at once.
 */
static bool startTask(const ArtWork* work, RenderTask* task, uint32_t jobs) {
    char jobPath[PATH_CAPACITY + 16];
    char logPath[PATH_CAPACITY + 16];
    char script[PATH_CAPACITY + 32];
    snprintf(jobPath, sizeof jobPath, "%s/job.json", task->folder);
    snprintf(logPath, sizeof logPath, "%s/render.log", task->folder);
    snprintf(script, sizeof script, "%s/renderSprites.py", work->settings.toolsFolder);
    for (uint32_t view = 0; view < VIEW_COUNT; view++) {
        char stamp[PATH_CAPACITY + 32];
        stampPathOf(task, view, stamp, sizeof stamp);
        if (task->stale[view]) {
            remove(stamp);
        }
    }
    if (!packageMakeFolders(task->folder) ||
        !writeJob(work, task->recipe, task->folder, jobPath, task->stale)) {
        fprintf(stderr, "phantomArt: the job of %s cannot be written\n", task->recipe->name);
        return false;
    }
    uint32_t threads = childProcessCoreCount() / jobs;
    char threadText[16];
    snprintf(threadText, sizeof threadText, "%u", jobs > 1 && threads > 0 ? threads : 0);
    /*
     * Blender exits with 0 when the script raises an exception, unless
     * --python-exit-code says otherwise, which must come before --python.
     */
    const char* arguments[] = {work->settings.blender,
                               "--background",
                               "--factory-startup",
                               "--threads",
                               threadText,
                               "--python-exit-code",
                               "1",
                               "--python",
                               script,
                               "--",
                               jobPath,
                               NULL};
    task->started = secondsNow();
    task->process = childProcessStart(arguments, logPath);
    return task->process != NULL;
}

/*
 * Ends a task whose Blender has exited: stores the stamps of its views
 * when it succeeded and reports it. It returns false when the render
 * failed.
 */
static bool finishTask(RenderTask* task, int status, double* seconds) {
    childProcessRelease(task->process);
    task->process = NULL;
    double elapsed = secondsNow() - task->started;
    bool stored = status == 0;
    for (uint32_t view = 0; view < VIEW_COUNT && stored; view++) {
        char stamp[PATH_CAPACITY + 32];
        stampPathOf(task, view, stamp, sizeof stamp);
        stored = !task->stale[view] || renderCacheStore(stamp, task->keys[view]);
    }
    if (!stored) {
        fprintf(stderr, "phantomArt: rendering %s failed; see %s/render.log\n", task->recipe->name,
                task->folder);
        return false;
    }
    printf("%s: rendered in %.1f seconds\n", task->recipe->name, elapsed);
    *seconds += elapsed;
    return true;
}

/*
 * Looks once at every running task and finishes those whose Blender has
 * exited. It returns how many are still running, and clears the success
 * flag when a render failed.
 */
static uint32_t collectTasks(RenderTask* tasks, uint32_t count, double* seconds, bool* succeeded) {
    uint32_t running = 0;
    for (uint32_t number = 0; number < count; number++) {
        RenderTask* task = &tasks[number];
        int status = 0;
        if (task->process == NULL) {
            continue;
        }
        if (childProcessFinished(task->process, false, &status)) {
            *succeeded = finishTask(task, status, seconds) && *succeeded;
        } else {
            running++;
        }
    }
    return running;
}

/*
 * Runs the stale tasks, at most the job count at once. After a failure no
 * further task starts, but those that run are waited for, so no Blender is
 * left behind.
 */
static bool runTasks(const ArtWork* work, RenderTask* tasks, uint32_t count, double* seconds) {
    uint32_t jobs = jobCount(work);
    uint32_t next = 0;
    uint32_t running = 0;
    bool succeeded = true;
    printf("rendering with up to %u Blender%s at once\n", jobs, jobs == 1 ? "" : "s");
    for (;;) {
        while (succeeded && running < jobs && next < count) {
            succeeded = startTask(work, &tasks[next++], jobs);
            running += succeeded;
        }
        uint32_t stillRunning = collectTasks(tasks, count, seconds, &succeeded);
        if (stillRunning == 0 && (!succeeded || next == count)) {
            return succeeded;
        }
        if (stillRunning == running) {
            childProcessPause(POLL_MILLISECONDS);
        }
        running = stillRunning;
    }
}

static bool renderAll(ArtWork* work) {
    if (!readBlenderVersion(work)) {
        return false;
    }
    RenderTask* tasks = calloc(work->recipeCount > 0 ? work->recipeCount : 1, sizeof *tasks);
    if (tasks == NULL) {
        return false;
    }
    uint32_t staleCount = 0;
    bool prepared = true;
    for (uint32_t number = 0; number < work->recipeCount && prepared; number++) {
        prepared = prepareTask(work, &work->recipes[number], &tasks[staleCount]);
        if (prepared && !hasStaleView(&tasks[staleCount])) {
            printf("%s: unchanged, skipped\n", work->recipes[number].name);
        } else {
            staleCount++;
        }
    }
    double seconds = 0.0;
    double started = secondsNow();
    bool rendered = prepared && runTasks(work, tasks, staleCount, &seconds);
    free(tasks);
    if (rendered) {
        printf("rendered %u of %u sprites in %.1f seconds, %.1f seconds of Blender\n", staleCount,
               work->recipeCount, secondsNow() - started, seconds);
    }
    return rendered;
}

static bool packAll(const ArtWork* work) {
    if (work->recipeCount == 0) {
        printf("no definition names a sprite, so there is nothing to pack\n");
        return true;
    }
    char output[PATH_CAPACITY];
    snprintf(output, sizeof output, "%s/sprites", workFolder(work));
    PackageSettings settings = {
        .framesFolder = work->settings.framesFolder,
        .outputFolder = output,
        .gameTitle = work->definitions.title,
        .view = work->definitions.view,
        .sprites = work->sprites,
        .pageWidth = PACKAGE_PAGE_WIDTH,
        .pageHeightLimit = PACKAGE_PAGE_HEIGHT_LIMIT,
        .views = work->views,
    };
    char error[ERROR_CAPACITY];
    double started = secondsNow();
    if (!packageSprites(&settings, work->recipes, work->recipeCount, error, sizeof error)) {
        fprintf(stderr, "phantomArt: %s\n", error);
        return false;
    }
    printf("packed %u sprites into %s in %.1f seconds\n", work->recipeCount, output,
           secondsNow() - started);
    return true;
}

int main(int argumentCount, char** arguments) {
    ArtWork* work = calloc(1, sizeof *work);
    if (work == NULL) {
        return EXIT_FAILURE;
    }
    bool done = false;
    if (!parseSettings(argumentCount, arguments, &work->settings)) {
        printUsage();
    } else if (loadWork(work)) {
        chooseViews(work);
        done = work->settings.render ? renderAll(work) : packAll(work);
    }
    free(work);
    return done ? EXIT_SUCCESS : EXIT_FAILURE;
}
