#include "strategy/data/definitionsLoader.h"

#include "engine/core/stateHash.h"
#include "engine/data/loader.h"
#include "engine/platform/platform.h"
#include "strategy/data/componentParameters.h"
#include "strategy/data/economyDefinitions.h"

#include <stdio.h>
#include <string.h>

enum {
    PLACE_CAPACITY = 128,
    FILE_NAME_CAPACITY = 256,
    DEGREES_PER_TURN = 360,
};

static bool readTerrainClass(Loader* loader, uint32_t position, TerrainClass* terrainClass) {
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "terrain class %u", position);
    return loaderText(loader, place, "name", terrainClass->name, sizeof terrainClass->name) &&
           loaderOptionalBoolean(loader, place, "buildable", false, &terrainClass->buildable);
}

/*
 * Reads one element of a list. It is called with the element's table open,
 * with its position and with the definitions read so far.
 */
typedef bool (*ElementReader)(Loader* loader, const GameDefinitions* definitions, uint32_t position,
                              void* target);

/* Reads a global list of definitions, each of which is a table. */
static bool readList(Loader* loader, const GameDefinitions* definitions, const char* name,
                     uint32_t capacity, uint32_t* count, void* items, size_t itemSize,
                     ElementReader readElement) {
    if (!loaderOpenGlobal(loader, name)) {
        return false;
    }
    uint32_t length = scriptLength(loader->script);
    bool valid = *count + length <= capacity;
    if (!valid) {
        loaderFail(loader, "%s must list at most %u definitions", name, capacity - *count);
    }
    for (uint32_t position = 1; position <= length && valid; position++) {
        void* item = (unsigned char*)items + (size_t)(*count) * itemSize;
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "%s[%u] must be a table", name, position);
            break;
        }
        valid = readElement(loader, definitions, position, item);
        scriptClose(loader->script);
        *count += valid;
    }
    scriptClose(loader->script);
    return valid;
}

static bool readTerrainElement(Loader* loader, const GameDefinitions* definitions,
                               uint32_t position, void* target) {
    (void)definitions;
    return readTerrainClass(loader, position, target);
}

/*
 * Every cost must be positive. A terrain class that the costs table does
 * not mention keeps the cost zero, which means that it cannot be entered.
 */
static bool readCosts(Loader* loader, const GameDefinitions* definitions, const char* place,
                      MovementClass* movementClass) {
    if (!loaderOpenTable(loader, place, "costs")) {
        return false;
    }
    bool valid = true;
    for (uint32_t index = 0; index < definitions->terrainClassCount && valid; index++) {
        const char* terrainName = definitions->terrainClasses[index].name;
        if (scriptHasField(loader->script, terrainName)) {
            valid = loaderPositive(loader, place, terrainName, &movementClass->costs[index]);
        }
    }
    scriptClose(loader->script);
    return valid;
}

/*
 * Reads a movement class: its name and either its costs with the optional
 * climb, or flying = true with the altitude it flies at, in cells.
 */
static bool readMovementElement(Loader* loader, const GameDefinitions* definitions,
                                uint32_t position, void* target) {
    MovementClass* movementClass = target;
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "movement class %u", position);
    bool valid =
        loaderText(loader, place, "name", movementClass->name, sizeof movementClass->name) &&
        loaderOptionalBoolean(loader, place, "flying", false, &movementClass->flying);
    if (!valid) {
        return false;
    }
    if (!movementClass->flying) {
        return readCosts(loader, definitions, place, movementClass) &&
               loaderOptionalPositive(loader, place, "climb", 0, &movementClass->climb);
    }
    if (scriptHasField(loader->script, "costs") || scriptHasField(loader->script, "climb")) {
        return loaderFail(
            loader, "%s: a flying class flies over everything and has no costs or climb", place);
    }
    return loaderPositive(loader, place, "altitude", &movementClass->altitude);
}

static int32_t findMovementClass(const GameDefinitions* definitions, const char* name) {
    for (uint32_t index = 0; index < definitions->movementClassCount; index++) {
        if (strcmp(definitions->movementClasses[index].name, name) == 0) {
            return (int32_t)index;
        }
    }
    return -1;
}

/* Converts a number of degrees per second to angle steps per tick. */
static Angle turnRatePerTick(Fixed degreesPerSecond, uint32_t ticksPerSecond) {
    int64_t divisor = (int64_t)DEGREES_PER_TURN * ticksPerSecond;
    int64_t steps = ((int64_t)degreesPerSecond + divisor / 2) / divisor;
    return (Angle)(steps > ANGLE_HALF_TURN ? ANGLE_HALF_TURN : steps);
}

static bool readMovement(Loader* loader, const GameDefinitions* definitions, const char* place,
                         MovementDefinition* movement) {
    char className[DEFINITIONS_NAME_CAPACITY];
    Fixed speed = 0;
    Fixed turnRate = 0;
    if (!loaderOpenTable(loader, place, "movement")) {
        return false;
    }
    bool valid = loaderText(loader, place, "class", className, sizeof className) &&
                 loaderPositive(loader, place, "speed", &speed) &&
                 loaderPositive(loader, place, "turnRate", &turnRate);
    scriptClose(loader->script);
    if (!valid) {
        return false;
    }
    int32_t movementClass = findMovementClass(definitions, className);
    if (movementClass < 0) {
        return loaderFail(loader, "%s: the movement class %s does not exist", place, className);
    }
    movement->movementClass = (uint8_t)movementClass;
    movement->speed = fixedDivide(speed, fixedFromInt((int32_t)definitions->ticksPerSecond));
    movement->turnRate = turnRatePerTick(turnRate, definitions->ticksPerSecond);
    return true;
}

/*
 * Reads a weapon's optional projectile: its speed in cells per second, its
 * arc, "straight" or "ballistic", whether it homes, its splash radius in
 * cells, whether its splash hurts its owner's entities, its sprite, and the
 * decal it leaves where it lands.
 */
static bool readProjectile(Loader* loader, uint32_t ticksPerSecond, const char* place,
                           ProjectileDefinition* projectile) {
    if (!scriptHasField(loader->script, "projectile")) {
        return true;
    }
    if (!loaderOpenTable(loader, place, "projectile")) {
        return false;
    }
    Fixed speed = 0;
    char arc[DEFINITIONS_NAME_CAPACITY] = "straight";
    bool valid =
        loaderPositive(loader, place, "speed", &speed) &&
        loaderOptionalBoolean(loader, place, "homing", false, &projectile->homing) &&
        loaderOptionalBoolean(loader, place, "friendlyFire", false, &projectile->friendlyFire);
    if (valid && scriptHasField(loader->script, "arc")) {
        valid = loaderText(loader, place, "arc", arc, sizeof arc);
    }
    if (valid && scriptHasField(loader->script, "splashRadius")) {
        valid = loaderPositive(loader, place, "splashRadius", &projectile->splashRadius);
    }
    if (valid && scriptHasField(loader->script, "sprite")) {
        valid = loaderText(loader, place, "sprite", projectile->sprite, sizeof projectile->sprite);
        if (valid && !definitionsIsPlainName(projectile->sprite)) {
            valid = loaderFail(loader,
                               "%s: a projectile's sprite must start with a small letter and "
                               "hold only letters and digits",
                               place);
        }
    }
    if (valid && scriptHasField(loader->script, "crater")) {
        valid = loaderText(loader, place, "crater", projectile->crater, sizeof projectile->crater);
    }
    scriptClose(loader->script);
    if (!valid) {
        return false;
    }
    if (strcmp(arc, "straight") != 0 && strcmp(arc, "ballistic") != 0) {
        return loaderFail(loader, "%s: a projectile's arc must be straight or ballistic", place);
    }
    projectile->used = true;
    projectile->arc = strcmp(arc, "ballistic") == 0 ? PROJECTILE_BALLISTIC : PROJECTILE_STRAIGHT;
    projectile->speed = fixedDivide(speed, fixedFromInt((int32_t)ticksPerSecond));
    return true;
}

/*
 * Reads what a weapon hits, the optional list targets of "ground" and
 * "air"; without it, a weapon hits the ground alone.
 */
static bool readTargets(Loader* loader, const char* place, WeaponDefinition* weapon) {
    weapon->hitsAir = false;
    weapon->ignoresGround = false;
    if (!scriptHasField(loader->script, "targets")) {
        return true;
    }
    if (!loaderOpenTable(loader, place, "targets")) {
        return false;
    }
    bool hitsGround = false;
    uint32_t count = scriptLength(loader->script);
    bool valid = count > 0 || loaderFail(loader, "%s: targets lists ground, air or both", place);
    for (uint32_t position = 1; position <= count && valid; position++) {
        char name[DEFINITIONS_NAME_CAPACITY];
        valid = scriptReadElementText(loader->script, position, name, sizeof name) ==
                    SCRIPT_READ_FOUND ||
                loaderFail(loader, "%s: targets[%u] must be a name", place, position);
        if (valid && strcmp(name, "ground") == 0) {
            hitsGround = true;
        } else if (valid && strcmp(name, "air") == 0) {
            weapon->hitsAir = true;
        } else if (valid) {
            valid = loaderFail(loader, "%s: a weapon targets ground or air, not %s", place, name);
        }
    }
    scriptClose(loader->script);
    weapon->ignoresGround = !hitsGround;
    return valid;
}

static bool readWeapon(Loader* loader, uint32_t ticksPerSecond, const char* place,
                       WeaponDefinition* weapon) {
    Fixed cooldown = 0;
    if (!loaderOpenTable(loader, place, "weapon")) {
        return false;
    }
    bool valid = loaderPositive(loader, place, "range", &weapon->range) &&
                 loaderPositive(loader, place, "damage", &weapon->damage) &&
                 loaderPositive(loader, place, "cooldown", &cooldown) &&
                 readTargets(loader, place, weapon) &&
                 readProjectile(loader, ticksPerSecond, place, &weapon->projectile);
    scriptClose(loader->script);
    weapon->cooldownTicks = loaderSecondsToTicks(cooldown, ticksPerSecond);
    return valid;
}

static bool readBuilding(Loader* loader, const char* place, BuildingDefinition* building) {
    int64_t width = 0;
    int64_t height = 0;
    if (!loaderOpenTable(loader, place, "building")) {
        return false;
    }
    bool valid = loaderInteger(loader, place, "width", 1, DEFINITIONS_MAX_FOOTPRINT, &width) &&
                 loaderInteger(loader, place, "height", 1, DEFINITIONS_MAX_FOOTPRINT, &height);
    scriptClose(loader->script);
    building->width = (uint8_t)width;
    building->height = (uint8_t)height;
    return valid;
}

/* Reads a component that holds a single positive number under the key. */
static bool readSingleValue(Loader* loader, const char* place, const char* component,
                            const char* key, Fixed* value) {
    if (!loaderOpenTable(loader, place, component)) {
        return false;
    }
    bool valid = loaderPositive(loader, place, key, value);
    scriptClose(loader->script);
    return valid;
}

/*
 * Reads the components that an entity type lists. A component that is
 * absent leaves its bit clear, and a component that is present must be
 * complete.
 */
static bool readComponents(Loader* loader, const GameDefinitions* definitions, const char* place,
                           EntityDefinition* type) {
    Script* script = loader->script;
    bool valid = true;
    if (valid && scriptHasField(script, "movement")) {
        type->components |= COMPONENT_MOVEMENT;
        valid = readMovement(loader, definitions, place, &type->movement);
    }
    if (valid && scriptHasField(script, "weapon")) {
        type->components |= COMPONENT_WEAPON;
        valid = readWeapon(loader, definitions->ticksPerSecond, place, &type->weapon);
    }
    if (valid && scriptHasField(script, "turret")) {
        type->components |= COMPONENT_TURRET;
        Fixed turnRate = 0;
        valid = readSingleValue(loader, place, "turret", "turnRate", &turnRate);
        type->turret.turnRate = turnRatePerTick(turnRate, definitions->ticksPerSecond);
    }
    if (valid && scriptHasField(script, "health")) {
        type->components |= COMPONENT_HEALTH;
        valid = readSingleValue(loader, place, "health", "maximum", &type->health.maximum);
    }
    if (valid && scriptHasField(script, "sight")) {
        type->components |= COMPONENT_SIGHT;
        valid = readSingleValue(loader, place, "sight", "range", &type->sight.range);
    }
    if (valid && scriptHasField(script, "building")) {
        type->components |= COMPONENT_BUILDING;
        valid = readBuilding(loader, place, &type->building);
    }
    if (valid && scriptHasField(script, "minimapProvider")) {
        type->building.providesMinimap = true;
        valid = loaderOpenTable(loader, place, "minimapProvider");
        if (valid) {
            scriptClose(script);
        }
        if (valid && !(type->components & COMPONENT_BUILDING)) {
            return loaderFail(loader, "%s: only a building can provide the minimap", place);
        }
    }
    if (valid && (type->components & COMPONENT_MOVEMENT) &&
        (type->components & COMPONENT_BUILDING)) {
        return loaderFail(loader, "%s: a building cannot have a movement component", place);
    }
    if (valid && (type->components & COMPONENT_TURRET) && !(type->components & COMPONENT_WEAPON)) {
        return loaderFail(loader, "%s: a turret needs a weapon component", place);
    }
    return valid;
}

bool definitionsIsPlainName(const char* name) {
    if (name[0] < 'a' || name[0] > 'z') {
        return false;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool lower = *letter >= 'a' && *letter <= 'z';
        bool upper = *letter >= 'A' && *letter <= 'Z';
        bool digit = *letter >= '0' && *letter <= '9';
        if (!lower && !upper && !digit) {
            return false;
        }
    }
    return true;
}

/* Reads the optional sprite name, which becomes part of file names. */
static bool readSprite(Loader* loader, const char* place, EntityDefinition* type) {
    if (!scriptHasField(loader->script, "sprite")) {
        return true;
    }
    if (!loaderText(loader, place, "sprite", type->sprite, sizeof type->sprite)) {
        return false;
    }
    if (!definitionsIsPlainName(type->sprite)) {
        return loaderFail(loader,
                          "%s: sprite must start with a small letter and hold only "
                          "letters and digits",
                          place);
    }
    return true;
}

/*
 * Reads the optional label of the sidebar's buttons, which defaults to the
 * name, the optional description of the button's tooltip, and the optional
 * hotkey that clicks the button, which must name a key of the platform.
 */
static bool readLabel(Loader* loader, const char* place, EntityDefinition* type) {
    if (!scriptHasField(loader->script, "label")) {
        snprintf(type->label, sizeof type->label, "%s", type->name);
    } else if (!loaderText(loader, place, "label", type->label, sizeof type->label)) {
        return false;
    }
    if (!loaderOptionalText(loader, place, "description", type->description,
                            sizeof type->description) ||
        !loaderOptionalText(loader, place, "hotkey", type->hotkey, sizeof type->hotkey)) {
        return false;
    }
    if (type->hotkey[0] != '\0' && platformKeyNamed(type->hotkey) < 0) {
        return loaderFail(loader, "%s: the hotkey %s is no key, such as \"T\" or \"F2\"", place,
                          type->hotkey);
    }
    return true;
}

/* These are the Lua names of the placeholder shapes, in the order of PlaceholderShape. */
static const char* const PLACEHOLDER_NAMES[] = {"body", "disc", "block"};

/*
 * Reads the optional placeholder shape. Buildings default to a block and
 * every other entity to a vehicle body.
 */
static bool readPlaceholder(Loader* loader, const char* place, EntityDefinition* type) {
    type->placeholder =
        (type->components & COMPONENT_BUILDING) ? PLACEHOLDER_BLOCK : PLACEHOLDER_BODY;
    if (!scriptHasField(loader->script, "placeholder")) {
        return true;
    }
    char name[DEFINITIONS_NAME_CAPACITY];
    if (!loaderText(loader, place, "placeholder", name, sizeof name)) {
        return false;
    }
    for (uint32_t shape = 0; shape < sizeof PLACEHOLDER_NAMES / sizeof PLACEHOLDER_NAMES[0];
         shape++) {
        if (strcmp(name, PLACEHOLDER_NAMES[shape]) == 0) {
            type->placeholder = (PlaceholderShape)shape;
            return true;
        }
    }
    return loaderFail(loader, "%s: placeholder must be body, disc or block", place);
}

/*
 * Reads the tables of the game's own components that the entity type
 * holds, each through its component's reader, into the type's block of
 * parameters.
 */
static bool readGameComponents(Loader* loader, const GameDefinitions* definitions,
                               const char* place, EntityDefinition* type) {
    const SimulationCode* code = definitions->code;
    for (uint32_t number = 0; code != NULL && number < code->componentCount; number++) {
        const PhantomComponentDefinition* component = &code->components[number];
        if (!scriptHasField(loader->script, component->name)) {
            continue;
        }
        if (!loaderOpenTable(loader, place, component->name)) {
            return false;
        }
        type->gameComponents |= 1U << number;
        PhantomParameters reader = {.loader = loader,
                                    .ticksPerSecond = definitions->ticksPerSecond};
        snprintf(reader.place, sizeof reader.place, "%s.%s", place, component->name);
        void* parameters =
            type->gameParameters + definitions->componentLayout.parameterOffsets[number];
        /* Nothing failed yet, so an error written from here on is the reader's. */
        loader->error[0] = '\0';
        bool valid =
            component->readParameters == NULL || component->readParameters(&reader, parameters);
        scriptClose(loader->script);
        if (!valid) {
            /* A reader that refused without saying why still names the table. */
            if (loader->error[0] == '\0') {
                loaderFail(loader, "%s: the values are not valid", reader.place);
            }
            return false;
        }
    }
    return true;
}

static bool readEntityElement(Loader* loader, const GameDefinitions* definitions, uint32_t position,
                              void* target) {
    EntityDefinition* type = target;
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "entity type %u", position);
    if (!loaderText(loader, place, "name", type->name, sizeof type->name)) {
        return false;
    }
    snprintf(place, sizeof place, "%s", type->name);
    if (definitionsFindEntityType(definitions, type->name) >= 0) {
        return loaderFail(loader, "%s: the name is used twice", place);
    }
    return loaderPositive(loader, place, "radius", &type->radius) &&
           readComponents(loader, definitions, place, type) &&
           economyReadComponents(loader, definitions, place, type) &&
           readGameComponents(loader, definitions, place, type) &&
           readSprite(loader, place, type) && readLabel(loader, place, type) &&
           readPlaceholder(loader, place, type);
}

/*
 * Reads the view's optional ambient light, a table of red, green and blue
 * from 0 to 2, each defaulting to one, the light the art was rendered in,
 * and keeps it in percent.
 */
static bool readAmbient(Loader* loader, ViewDefinition* view) {
    for (int channel = 0; channel < 3; channel++) {
        view->ambientPercent[channel] = 100;
    }
    if (!scriptHasField(loader->script, "ambient")) {
        return true;
    }
    if (!loaderOpenTable(loader, "game view", "ambient")) {
        return false;
    }
    static const char* const channels[] = {"red", "green", "blue"};
    bool valid = true;
    for (int channel = 0; channel < 3 && valid; channel++) {
        Fixed value = FIXED_ONE;
        if (scriptHasField(loader->script, channels[channel])) {
            valid = loaderNumber(loader, "game view.ambient", channels[channel], &value);
        }
        if (valid && (value < 0 || value > 2 * FIXED_ONE)) {
            valid =
                loaderFail(loader, "game view.ambient: %s must lie from 0 to 2", channels[channel]);
        }
        view->ambientPercent[channel] = (uint16_t)((int64_t)value * 100 / FIXED_ONE);
    }
    scriptClose(loader->script);
    return valid;
}

static bool readView(Loader* loader, ViewDefinition* view) {
    char projection[DEFINITIONS_NAME_CAPACITY];
    int64_t pitch = 0;
    int64_t pixelsPerCell = 0;
    if (!loaderOpenTable(loader, "game", "view")) {
        return false;
    }
    bool valid = loaderText(loader, "game view", "projection", projection, sizeof projection) &&
                 loaderInteger(loader, "game view", "pitch", 1, 89, &pitch) &&
                 loaderInteger(loader, "game view", "pixelsPerCell", 4, 256, &pixelsPerCell) &&
                 readAmbient(loader, view);
    scriptClose(loader->script);
    if (!valid) {
        return false;
    }
    if (!viewParseProjection(projection, &view->projection)) {
        return loaderFail(loader, "game view: projection must be front or isometric");
    }
    view->pitchDegrees = (uint32_t)pitch;
    view->pixelsPerCell = (uint32_t)pixelsPerCell;
    return true;
}

/* These are the Lua names of the font roles, in the order of FontRole. */
static const char* const FONT_ROLE_NAMES[FONT_ROLE_COUNT] = {"text", "heading"};

/*
 * Tells whether a path stays inside the game folder: it must be relative
 * and must not climb out of the folder through "..".
 */
static bool staysInsideFolder(const char* path) {
    return path[0] != '\0' && path[0] != '/' && path[0] != '\\' && strstr(path, "..") == NULL &&
           strchr(path, ':') == NULL;
}

/*
 * Reads the optional list of fallback font files of one role, whose table
 * is open. Each must be a relative path inside the game folder.
 */
static bool readFontFallbacks(Loader* loader, const char* place, FontDefinition* font) {
    if (!scriptHasField(loader->script, "fallbacks")) {
        return true;
    }
    if (!loaderOpenTable(loader, place, "fallbacks")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count <= FONT_FALLBACK_CAPACITY;
    if (!valid) {
        loaderFail(loader, "%s: fallbacks must list at most %u files", place,
                   (unsigned)FONT_FALLBACK_CAPACITY);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        char* file = font->fallbacks[position - 1];
        valid = scriptReadElementText(loader->script, position, file, DEFINITIONS_PATH_CAPACITY) ==
                    SCRIPT_READ_FOUND &&
                staysInsideFolder(file);
        if (!valid) {
            loaderFail(loader, "%s: fallbacks[%u] must be a relative path inside the game folder",
                       place, position);
        }
    }
    font->fallbackCount = valid ? count : 0;
    scriptClose(loader->script);
    return valid;
}

/* Reads the font of one role, whose table is open. */
static bool readFont(Loader* loader, const char* place, FontDefinition* font) {
    int64_t size = 0;
    int64_t smallest = 0;
    bool valid = loaderText(loader, place, "file", font->file, sizeof font->file) &&
                 loaderInteger(loader, place, "size", 6, 96, &size);
    if (!valid) {
        return false;
    }
    smallest = size;
    if (scriptHasField(loader->script, "smallest") &&
        !loaderInteger(loader, place, "smallest", 6, size, &smallest)) {
        return false;
    }
    if (!staysInsideFolder(font->file)) {
        return loaderFail(loader, "%s: file must be a relative path inside the game folder", place);
    }
    font->size = (uint32_t)size;
    font->smallest = (uint32_t)smallest;
    return readFontFallbacks(loader, place, font);
}

/*
 * Reads the optional fonts of the game. A role that the table leaves out
 * keeps an empty file, and the interface then writes it in another role's
 * font.
 */
static bool readFonts(Loader* loader, GameDefinitions* definitions) {
    if (!scriptHasField(loader->script, "fonts")) {
        return true;
    }
    if (!loaderOpenTable(loader, "game", "fonts")) {
        return false;
    }
    bool valid = true;
    for (uint32_t role = 0; role < FONT_ROLE_COUNT && valid; role++) {
        if (!scriptHasField(loader->script, FONT_ROLE_NAMES[role])) {
            continue;
        }
        char place[PLACE_CAPACITY];
        snprintf(place, sizeof place, "game fonts.%s", FONT_ROLE_NAMES[role]);
        valid = loaderOpenTable(loader, "game fonts", FONT_ROLE_NAMES[role]);
        if (valid) {
            valid = readFont(loader, place, &definitions->fonts[role]);
            scriptClose(loader->script);
        }
    }
    scriptClose(loader->script);
    return valid;
}

/* Runs every definition file that game.lua lists, in the listed order. */
static bool runDefinitionFiles(Loader* loader, const char* gameFolder) {
    if (!loaderOpenTable(loader, "game", "definitions")) {
        return false;
    }
    bool valid = true;
    uint32_t count = scriptLength(loader->script);
    for (uint32_t position = 1; position <= count && valid; position++) {
        char file[FILE_NAME_CAPACITY];
        valid =
            scriptReadElementText(loader->script, position, file, sizeof file) == SCRIPT_READ_FOUND;
        if (!valid) {
            loaderFail(loader, "game: definitions[%u] must be a file name", position);
        } else {
            valid = loaderRun(loader, gameFolder, file);
        }
    }
    scriptClose(loader->script);
    return valid;
}

/*
 * Reads the optional name of the intro video, which must hold letters and
 * digits alone, as the names of a mission's videos do, so it stays in the
 * videos folder.
 */
static bool readIntroVideo(Loader* loader, GameDefinitions* definitions) {
    if (!loaderOptionalText(loader, "game", "intro", definitions->introVideo,
                            sizeof definitions->introVideo)) {
        return false;
    }
    for (const char* letter = definitions->introVideo; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return loaderFail(loader, "game: intro must name a video by letters and digits");
        }
    }
    return true;
}

static bool readGame(Loader* loader, const char* gameFolder, GameDefinitions* definitions) {
    int64_t ticksPerSecond = 0;
    if (!loaderRun(loader, gameFolder, "game.lua") || !loaderOpenGlobal(loader, "game")) {
        return false;
    }
    bool valid =
        loaderText(loader, "game", "title", definitions->title, sizeof definitions->title) &&
        loaderInteger(loader, "game", "ticksPerSecond", 1, 1000, &ticksPerSecond) &&
        loaderOptionalBoolean(loader, "game", "fogOfWar", true, &definitions->fogOfWar) &&
        loaderOptionalPositive(loader, "game", "sightEyeHeight", DEFINITIONS_DEFAULT_EYE_HEIGHT,
                               &definitions->sightEyeHeight) &&
        readIntroVideo(loader, definitions) && readView(loader, &definitions->view) &&
        readFonts(loader, definitions) && runDefinitionFiles(loader, gameFolder);
    scriptClose(loader->script);
    definitions->ticksPerSecond = (uint32_t)ticksPerSecond;
    return valid;
}

/*
 * Resolves the inheritance of the units and buildings, in Lua before they
 * are read, as decision 47 settled. A definition with base = "name"
 * starts as a copy of the definition of that name in the same list and
 * overrides what it gives itself: tables of named fields, such as the
 * weapon or the cost, are merged field by field, while lists, such as the
 * producers, replace the parent's whole. Definitions marked abstract = true
 * are templates for others and leave the list. A missing parent, a parent
 * of the other list and a cycle of parents are refused. Merging gives the
 * same tables in any order of traversal, so the result is deterministic.
 */
static const char INHERITANCE_SOURCE[] =
    "local function isList(value)\n"
    "    return type(value) == 'table' and #value > 0\n"
    "end\n"
    "local function copy(value)\n"
    "    if type(value) ~= 'table' then return value end\n"
    "    local result = {}\n"
    "    for key, inner in pairs(value) do result[key] = copy(inner) end\n"
    "    return result\n"
    "end\n"
    "local function merge(parent, child)\n"
    "    local result = copy(parent)\n"
    "    for key, value in pairs(child) do\n"
    "        local inherited = result[key]\n"
    "        if type(value) == 'table' and type(inherited) == 'table'\n"
    "                and not isList(value) and not isList(inherited) then\n"
    "            result[key] = merge(inherited, value)\n"
    "        else\n"
    "            result[key] = copy(value)\n"
    "        end\n"
    "    end\n"
    "    return result\n"
    "end\n"
    "local function namesOf(list)\n"
    "    local names = {}\n"
    "    for _, definition in ipairs(list or {}) do\n"
    "        if type(definition) == 'table' and type(definition.name) == 'string' then\n"
    "            names[definition.name] = definition\n"
    "        end\n"
    "    end\n"
    "    return names\n"
    "end\n"
    "local function resolveList(listName, otherName)\n"
    "    local list = _ENV[listName]\n"
    "    if type(list) ~= 'table' then return end\n"
    "    local names = namesOf(list)\n"
    "    local others = namesOf(_ENV[otherName])\n"
    "    local resolved = {}\n"
    "    local resolving = {}\n"
    "    local function resolve(definition)\n"
    "        local name = definition.name\n"
    "        if resolved[name] then return resolved[name] end\n"
    "        if resolving[name] then\n"
    "            error(listName .. ': the bases of ' .. name .. ' lead back to it', 0)\n"
    "        end\n"
    "        local result = definition\n"
    "        local base = definition.base\n"
    "        if base ~= nil then\n"
    "            local parent = names[base]\n"
    "            if parent == nil and others[base] ~= nil then\n"
    "                error(listName .. ': ' .. name .. ' cannot be based on ' .. base ..\n"
    "                      ', which is one of the ' .. otherName, 0)\n"
    "            elseif parent == nil then\n"
    "                error(listName .. ': the base ' .. tostring(base) .. ' of ' .. name ..\n"
    "                      ' does not exist', 0)\n"
    "            end\n"
    "            resolving[name] = true\n"
    "            local child = copy(definition)\n"
    "            child.abstract = nil\n"
    "            result = merge(resolve(parent), child)\n"
    "            resolving[name] = nil\n"
    "        end\n"
    "        result = copy(result)\n"
    "        result.base = nil\n"
    "        result.abstract = definition.abstract\n"
    "        resolved[name] = result\n"
    "        return result\n"
    "    end\n"
    "    local kept = {}\n"
    "    for _, definition in ipairs(list) do\n"
    "        if type(definition) == 'table' and type(definition.name) == 'string' then\n"
    "            local result = resolve(definition)\n"
    "            if not result.abstract then\n"
    "                result.abstract = nil\n"
    "                kept[#kept + 1] = result\n"
    "            end\n"
    "        else\n"
    "            kept[#kept + 1] = definition\n"
    "        end\n"
    "    end\n"
    "    _ENV[listName] = kept\n"
    "end\n"
    "resolveList('units', 'buildings')\n"
    "resolveList('buildings', 'units')\n";

/* Reads the entity types: the units first and the buildings after them. */
static bool readEntityTypes(Loader* loader, GameDefinitions* definitions) {
    if (!loaderRunText(loader, "=inheritance", INHERITANCE_SOURCE)) {
        return false;
    }
    bool valid = readList(loader, definitions, "units", DEFINITIONS_MAX_ENTITY_TYPES,
                          &definitions->entityTypeCount, definitions->entityTypes,
                          sizeof(EntityDefinition), readEntityElement);
    uint32_t unitCount = definitions->entityTypeCount;
    return valid &&
           readList(loader, definitions, "buildings", DEFINITIONS_MAX_ENTITY_TYPES,
                    &definitions->entityTypeCount, definitions->entityTypes,
                    sizeof(EntityDefinition), readEntityElement) &&
           economyLinkTypes(loader, definitions, unitCount);
}

bool definitionsLoad(const char* gameFolder, GameDefinitions* definitions, char* error,
                     size_t errorCapacity) {
    return definitionsLoadForGame(gameFolder, NULL, NULL, definitions, error, errorCapacity);
}

/* Runs the definition files of every mod, in the order of the mods. */
static bool runModFiles(Loader* loader, const ModSet* mods) {
    bool valid = true;
    for (uint32_t number = 0; valid && mods != NULL && number < mods->count; number++) {
        const Mod* mod = &mods->mods[number];
        for (uint32_t file = 0; valid && file < mod->definitionCount; file++) {
            valid = loaderRun(loader, mod->folder, mod->definitions[file]);
        }
    }
    return valid;
}

bool definitionsLoadForGame(const char* gameFolder, const SimulationCode* code, const ModSet* mods,
                            GameDefinitions* definitions, char* error, size_t errorCapacity) {
    *definitions = (GameDefinitions){.code = code};
    if (mods != NULL && mods->count > 0) {
        definitions->mods = mods;
        StateHash hash = stateHashBegin();
        modsHash(&hash, mods);
        definitions->modsHash = hash.value;
    }
    if (!gameComponentsLayOut(code, &definitions->componentLayout, error, errorCapacity)) {
        return false;
    }
    Loader loader;
    bool loaded =
        loaderBegin(&loader, error, errorCapacity) && readGame(&loader, gameFolder, definitions) &&
        runModFiles(&loader, mods) &&
        readList(&loader, definitions, "terrainClasses", DEFINITIONS_MAX_TERRAIN_CLASSES,
                 &definitions->terrainClassCount, definitions->terrainClasses, sizeof(TerrainClass),
                 readTerrainElement) &&
        readList(&loader, definitions, "movementClasses", DEFINITIONS_MAX_MOVEMENT_CLASSES,
                 &definitions->movementClassCount, definitions->movementClasses,
                 sizeof(MovementClass), readMovementElement) &&
        economyReadResources(&loader, definitions) && economyReadRules(&loader, definitions) &&
        readEntityTypes(&loader, definitions);
    for (uint32_t index = 0; loaded && index < definitions->entityTypeCount; index++) {
        definitions->minimapNeedsProvider |=
            definitions->entityTypes[index].building.providesMinimap;
    }
    loaderEnd(&loader);
    return loaded;
}

int32_t definitionsFindEntityType(const GameDefinitions* definitions, const char* name) {
    for (uint32_t index = 0; index < definitions->entityTypeCount; index++) {
        if (strcmp(definitions->entityTypes[index].name, name) == 0) {
            return (int32_t)index;
        }
    }
    return -1;
}

int32_t definitionsFindTerrainClass(const GameDefinitions* definitions, const char* name) {
    for (uint32_t index = 0; index < definitions->terrainClassCount; index++) {
        if (strcmp(definitions->terrainClasses[index].name, name) == 0) {
            return (int32_t)index;
        }
    }
    return -1;
}

static void hashName(StateHash* hash, const char* name) {
    stateHashBytes(hash, name, strlen(name) + 1);
}

static void hashEntityType(StateHash* hash, const EntityDefinition* type) {
    hashName(hash, type->name);
    stateHashUint32(hash, type->components);
    stateHashUint32(hash, (uint32_t)type->radius);
    stateHashUint32(hash, type->movement.movementClass);
    stateHashUint32(hash, (uint32_t)type->movement.speed);
    stateHashUint32(hash, type->movement.turnRate);
    stateHashUint32(hash, (uint32_t)type->weapon.range);
    stateHashUint32(hash, (uint32_t)type->weapon.damage);
    stateHashUint32(hash, type->weapon.cooldownTicks);
    /* A weapon that hits the ground alone hashes as before air units existed. */
    if (type->weapon.hitsAir || type->weapon.ignoresGround) {
        stateHashUint32(hash, type->weapon.hitsAir);
        stateHashUint32(hash, type->weapon.ignoresGround);
    }
    /* A weapon without a projectile hashes as before projectiles existed, keeping old hashes. */
    if (type->weapon.projectile.used) {
        const ProjectileDefinition* projectile = &type->weapon.projectile;
        stateHashUint32(hash, projectile->arc);
        stateHashUint32(hash, projectile->homing);
        stateHashUint32(hash, projectile->friendlyFire);
        stateHashUint32(hash, (uint32_t)projectile->speed);
        stateHashUint32(hash, (uint32_t)projectile->splashRadius);
    }
    stateHashUint32(hash, (uint32_t)type->health.maximum);
    stateHashUint32(hash, (uint32_t)type->sight.range);
    stateHashUint32(hash, type->building.width);
    stateHashUint32(hash, type->building.height);
    stateHashUint32(hash, type->turret.turnRate);
    economyHashEntityType(hash, type);
}

/*
 * The game's own components join the hash with their names, sizes and
 * every type's parameters, only when the game has any, so the hashes of
 * games without them stay as they were.
 */
static void hashGameComponents(StateHash* hash, const GameDefinitions* definitions) {
    const SimulationCode* code = definitions->code;
    if (code == NULL || code->componentCount == 0) {
        return;
    }
    for (uint32_t number = 0; number < code->componentCount; number++) {
        hashName(hash, code->components[number].name);
        stateHashUint32(hash, (uint32_t)code->components[number].parametersSize);
        stateHashUint32(hash, (uint32_t)code->components[number].stateSize);
    }
    for (uint32_t index = 0; index < definitions->entityTypeCount; index++) {
        const EntityDefinition* type = &definitions->entityTypes[index];
        stateHashUint32(hash, type->gameComponents);
        stateHashBytes(hash, type->gameParameters, sizeof type->gameParameters);
    }
}

/*
 * The hash covers everything that the simulation reads. The title, the
 * view settings, the fonts, the sprites, the labels, the placeholders and
 * the colours of resources only change how the game looks, so they are
 * left out.
 */
uint64_t definitionsHash(const GameDefinitions* definitions) {
    StateHash hash = stateHashBegin();
    stateHashUint32(&hash, definitions->ticksPerSecond);
    stateHashUint32(&hash, definitions->fogOfWar);
    /*
     * The eye height came after games had been recorded, so it joins the
     * hash only when a game sets one of its own; the hashes of the others
     * stay as they were.
     */
    if (definitions->sightEyeHeight != DEFINITIONS_DEFAULT_EYE_HEIGHT) {
        stateHashUint32(&hash, (uint32_t)definitions->sightEyeHeight);
    }
    stateHashUint32(&hash, definitions->terrainClassCount);
    for (uint32_t index = 0; index < definitions->terrainClassCount; index++) {
        hashName(&hash, definitions->terrainClasses[index].name);
        stateHashUint32(&hash, definitions->terrainClasses[index].buildable);
    }
    stateHashUint32(&hash, definitions->movementClassCount);
    for (uint32_t index = 0; index < definitions->movementClassCount; index++) {
        const MovementClass* movementClass = &definitions->movementClasses[index];
        hashName(&hash, movementClass->name);
        for (uint32_t terrain = 0; terrain < definitions->terrainClassCount; terrain++) {
            stateHashUint32(&hash, (uint32_t)movementClass->costs[terrain]);
        }
        /* Only flying and climbing classes add to the hash, so the hashes of others stay. */
        if (movementClass->flying) {
            stateHashUint32(&hash, (uint32_t)movementClass->altitude);
        }
        if (movementClass->climb > 0) {
            stateHashUint32(&hash, (uint32_t)movementClass->climb);
        }
    }
    economyHashGame(&hash, definitions);
    stateHashUint32(&hash, definitions->entityTypeCount);
    for (uint32_t index = 0; index < definitions->entityTypeCount; index++) {
        hashEntityType(&hash, &definitions->entityTypes[index]);
    }
    hashGameComponents(&hash, definitions);
    /* Active mods join the hash, so only machines with the same mods play together. */
    if (definitions->modsHash != 0) {
        stateHashUint64(&hash, definitions->modsHash);
    }
    /*
     * The minimap changes nothing in the simulation, but games that differ
     * in it are different games; it joins only when a game uses it, so the
     * hashes of the others stay as they were.
     */
    if (definitions->minimapNeedsProvider) {
        for (uint32_t index = 0; index < definitions->entityTypeCount; index++) {
            stateHashUint32(&hash, definitions->entityTypes[index].building.providesMinimap);
        }
    }
    return hash.value;
}

TerrainClassNames definitionsTerrainClassNames(const GameDefinitions* definitions) {
    TerrainClassNames classes = {.count = definitions->terrainClassCount};
    for (uint32_t index = 0; index < definitions->terrainClassCount; index++) {
        classes.names[index] = definitions->terrainClasses[index].name;
    }
    return classes;
}

bool definitionsLoadTerrainSet(const ContentFolders* content, const char* name,
                               const GameDefinitions* definitions, TerrainSet* set, char* error,
                               size_t errorCapacity) {
    TerrainClassNames classes = definitionsTerrainClassNames(definitions);
    return terrainSetLoad(content, name, &classes, set, error, errorCapacity);
}
