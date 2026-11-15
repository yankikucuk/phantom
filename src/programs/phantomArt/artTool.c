/*
 * The art tool phantomArt turns a game's models into the sprites that the
 * engine draws, as docs/decisions/spritesAndViews.md and
 * docs/decisions/thirdMilestoneSecondPart.md describe. It has two
 * commands. The game folder defaults to the current folder and the frames
 * to build/art/frames in it; the render scripts are tools/blender when the
 * tool runs in the engine's repository and the kit's own otherwise:
 *
 *   phantomArt render [--game folder] [--frames folder] [--blender program]
 *                     [--tools folder] [--force]
 *   phantomArt pack [--game folder] [--frames folder]
 *
 * With --mod, the tool works on a mod: the mod's definitions join the
 * game's, and it renders and packs only the sprites whose recipes lie in
 * the mod's models folder, into the mod's sprites folder, which the
 * engine loads beside the game's.
 *
 * The render command finds every sprite that the game's definitions name,
 * reads its recipe from the models folder and runs Blender without a
 * window on tools/blender/renderSprites.py, which renders the frames into
 * the frames folder. A sprite whose model script, recipe, render scripts
 * and view settings have not changed since its last render is skipped.
 * The pack command packs the rendered frames of both views into atlas
 * pages and a frame index in the game's sprites folder.
 */

#include "engine/art/renderCache.h"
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
    COMMAND_CAPACITY = 4096,
    /* A change to the job file or the frame layout raises this number, so all is rendered again. */
    JOB_FORMAT = 1,
};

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
} ToolSettings;

/* Everything the commands share: the settings, the game's view and the recipes of its sprites. */
typedef struct ArtWork {
    ToolSettings settings;
    /* The folders of the game and of the mod being worked on, where recipes and props are found. */
    ContentFolders content;
    GameDefinitions definitions;
    SpriteSettings sprites;
    uint32_t recipeCount;
    /* Every entity type and every prop may name a sprite of its own. */
    Recipe recipes[DEFINITIONS_MAX_ENTITY_TYPES + PROP_SET_MAX_PROPS];
} ArtWork;

static void printUsage(void) {
    fprintf(stderr, "usage: phantomArt render [--game folder] [--mod folder] [--frames folder]\n"
                    "                         [--blender program] [--tools folder] [--force]\n"
                    "       phantomArt pack [--game folder] [--mod folder] [--frames folder]\n");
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
        const char* value = index + 1 < argumentCount ? arguments[index + 1] : NULL;
        if (strcmp(option, "--force") == 0 && settings->render) {
            settings->force = true;
            continue;
        }
        if (value == NULL) {
            return false;
        }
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
        } else {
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

static void writeJobParts(FILE* file, const Recipe* recipe) {
    fprintf(file, "  \"parts\": [\n");
    for (uint32_t number = 0; number < recipe->partCount; number++) {
        const RecipePart* part = &recipe->parts[number];
        fprintf(file, "    {\"name\": \"%s\", \"turns\": %s, \"animations\": [", part->name,
                part->turns ? "true" : "false");
        for (uint32_t animation = 0; animation < part->animationCount; animation++) {
            fprintf(file, "%s{\"name\": \"%s\", \"frames\": %u}", animation > 0 ? ", " : "",
                    part->animations[animation].name, part->animations[animation].frameCount);
        }
        fprintf(file, "]}%s\n", number + 1 < recipe->partCount ? "," : "");
    }
    fprintf(file, "  ]\n");
}

/* Writes the job file that renderSprites.py reads. */
static bool writeJob(const ArtWork* work, const Recipe* recipe, const char* folder,
                     const char* jobPath) {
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
    fprintf(file, "}\n");
    bool written = !ferror(file);
    return fclose(file) == 0 && written;
}

/* Hashes everything that the frames of a recipe depend on. */
static bool renderKeyOf(const ArtWork* work, const Recipe* recipe, uint64_t* key) {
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
    const ViewDefinition* view = &work->definitions.view;
    renderKeyAddNumber(&hash, JOB_FORMAT);
    renderKeyAddNumber(&hash, view->pitchDegrees);
    renderKeyAddNumber(&hash, view->pixelsPerCell);
    renderKeyAddNumber(&hash, work->sprites.scale);
    renderKeyAddNumber(&hash, packageAlignment(&work->sprites));
    *key = hash.value;
    return true;
}

/* Runs Blender on the job, with its output in a log file beside the frames. */
static bool runBlender(const ArtWork* work, const char* folder, const char* jobPath) {
    char command[COMMAND_CAPACITY];
    int length = snprintf(command, sizeof command,
                          "\"%s\" --background --factory-startup --python "
                          "\"%s/renderSprites.py\" -- \"%s\" > \"%s/render.log\" 2>&1",
                          work->settings.blender, work->settings.toolsFolder, jobPath, folder);
    if (length < 0 || (size_t)length >= sizeof command || strchr(work->settings.blender, '"')) {
        fprintf(stderr, "phantomArt: the Blender command is too long or malformed\n");
        return false;
    }
    /*
     * Blender is a separate program, so the tool starts it through the
     * command processor, which C offers on every platform. The command is
     * built only from the tool's own options, with the program's path
     * checked for quotes above.
     */
    return system(command) == 0; // NOLINT(bugprone-command-processor)
}

/*
 * Renders one recipe unless its frames are current. It adds the seconds
 * that the render took, and returns false when the render failed.
 */
static bool renderRecipe(const ArtWork* work, const Recipe* recipe, double* seconds) {
    char folder[PATH_CAPACITY];
    char jobPath[PATH_CAPACITY + 16];
    char stampPath[PATH_CAPACITY + 16];
    snprintf(folder, sizeof folder, "%s/%s", work->settings.framesFolder, recipe->name);
    snprintf(jobPath, sizeof jobPath, "%s/job.json", folder);
    snprintf(stampPath, sizeof stampPath, "%s/stamp.txt", folder);
    uint64_t key = 0;
    if (!renderKeyOf(work, recipe, &key)) {
        return false;
    }
    if (!work->settings.force && renderCacheIsCurrent(stampPath, key)) {
        printf("%s: unchanged, skipped\n", recipe->name);
        return true;
    }
    /* A failed render must not leave the old stamp behind, or the next run would skip it. */
    remove(stampPath);
    double started = secondsNow();
    bool rendered = packageMakeFolders(folder) && writeJob(work, recipe, folder, jobPath) &&
                    runBlender(work, folder, jobPath) && renderCacheStore(stampPath, key);
    double elapsed = secondsNow() - started;
    if (!rendered) {
        fprintf(stderr, "phantomArt: rendering %s failed; see %s/render.log\n", recipe->name,
                folder);
        return false;
    }
    printf("%s: rendered in %.1f seconds\n", recipe->name, elapsed);
    *seconds += elapsed;
    return true;
}

static bool renderAll(const ArtWork* work) {
    double seconds = 0.0;
    for (uint32_t number = 0; number < work->recipeCount; number++) {
        if (!renderRecipe(work, &work->recipes[number], &seconds)) {
            return false;
        }
    }
    printf("rendered %u sprites in %.1f seconds\n", work->recipeCount, seconds);
    return true;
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
        done = work->settings.render ? renderAll(work) : packAll(work);
    }
    free(work);
    return done ? EXIT_SUCCESS : EXIT_FAILURE;
}
