#include "strategy/data/economyDefinitions.h"

#include "strategy/data/definitionsLoader.h"

#include <stdio.h>
#include <string.h>

enum {
    PLACE_CAPACITY = 128,
    /* A harvester carries at most this many units, and a cell holds as many. */
    LARGEST_LOAD = 65535,
    LARGEST_STOCK = 1000000000,
    LARGEST_POWER = 100000,
};

static int32_t findResource(const GameDefinitions* definitions, const char* name) {
    for (uint32_t index = 0; index < definitions->resourceCount; index++) {
        if (strcmp(definitions->resources[index].name, name) == 0) {
            return (int32_t)index;
        }
    }
    return -1;
}

/* Converts an amount per second into an amount per tick in fixed point. */
static Fixed perTick(Fixed perSecond, uint32_t ticksPerSecond) {
    return fixedDivide(perSecond, fixedFromInt((int32_t)ticksPerSecond));
}

/* Reads the optional colour of a resource, which defaults to a light grey. */
static bool readResourceColor(Loader* loader, const char* place, ResourceType* resource) {
    int64_t channels[3] = {200, 200, 200};
    if (scriptHasField(loader->script, "color")) {
        bool valid = loaderOpenTable(loader, place, "color") && scriptLength(loader->script) == 3;
        for (uint32_t index = 0; index < 3 && valid; index++) {
            valid = scriptReadElementInteger(loader->script, index + 1, &channels[index]) ==
                        SCRIPT_READ_FOUND &&
                    channels[index] >= 0 && channels[index] <= 255;
        }
        scriptClose(loader->script);
        if (!valid) {
            return loaderFail(loader, "%s: color must list red, green and blue from 0 to 255",
                              place);
        }
    }
    resource->red = (uint8_t)channels[0];
    resource->green = (uint8_t)channels[1];
    resource->blue = (uint8_t)channels[2];
    return true;
}

/* Reads the optional label of the sidebar, which defaults to the name. */
static bool readResourceLabel(Loader* loader, const char* place, ResourceType* resource) {
    if (!scriptHasField(loader->script, "label")) {
        snprintf(resource->label, sizeof resource->label, "%s", resource->name);
        return true;
    }
    return loaderText(loader, place, "label", resource->label, sizeof resource->label);
}

static bool readResource(Loader* loader, GameDefinitions* definitions, uint32_t position) {
    ResourceType* resource = &definitions->resources[position - 1];
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "resource %u", position);
    int64_t stock = 0;
    if (!loaderText(loader, place, "name", resource->name, sizeof resource->name) ||
        !loaderInteger(loader, place, "startingStock", 0, LARGEST_STOCK, &stock) ||
        !readResourceLabel(loader, place, resource) ||
        !readResourceColor(loader, place, resource) ||
        !loaderOptionalPositive(loader, place, "regrowth", 0, &resource->regrowth)) {
        return false;
    }
    /* The types read so far are counted, so a name found among them is used twice. */
    if (findResource(definitions, resource->name) >= 0) {
        return loaderFail(loader, "%s: the name %s is used twice", place, resource->name);
    }
    resource->startingStock = (uint32_t)stock;
    definitions->resourceCount = position;
    return true;
}

bool economyReadResources(Loader* loader, GameDefinitions* definitions) {
    if (!scriptOpenGlobal(loader->script, "resources")) {
        return true;
    }
    uint32_t length = scriptLength(loader->script);
    bool valid = length <= DEFINITIONS_MAX_RESOURCES;
    if (!valid) {
        loaderFail(loader, "resources must list at most %d types", DEFINITIONS_MAX_RESOURCES);
    }
    for (uint32_t position = 1; position <= length && valid; position++) {
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "resources[%u] must be a table", position);
            break;
        }
        valid = readResource(loader, definitions, position);
        scriptClose(loader->script);
    }
    scriptClose(loader->script);
    return valid;
}

/* Reads a table of the rules that holds a single share under the key. */
static bool readRuleShare(Loader* loader, const char* table, const char* key, Fixed* value) {
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "rules.%s", table);
    if (!loaderOpenTable(loader, "rules", table)) {
        return false;
    }
    bool valid = loaderShare(loader, place, key, value);
    scriptClose(loader->script);
    return valid;
}

bool economyReadRules(Loader* loader, GameDefinitions* definitions) {
    GameRules* rules = &definitions->rules;
    int64_t distance = 0;
    Fixed repairSpeed = 0;
    if (!loaderOpenGlobal(loader, "rules")) {
        return false;
    }
    bool valid = loaderInteger(loader, "rules", "placementDistance", 0, DEFINITIONS_MAX_FOOTPRINT,
                               &distance) &&
                 loaderShare(loader, "rules", "sellShare", &rules->sellShare) &&
                 readRuleShare(loader, "repair", "speed", &repairSpeed) &&
                 readRuleShare(loader, "repair", "costShare", &rules->repairShare) &&
                 readRuleShare(loader, "power", "shortageSpeed", &rules->shortageSpeed);
    scriptClose(loader->script);
    rules->placementDistance = (uint32_t)distance;
    rules->repairPerTick = perTick(repairSpeed, definitions->ticksPerSecond);
    return valid;
}

static bool readResourceName(Loader* loader, const GameDefinitions* definitions, const char* place,
                             const char* name, uint8_t* resource) {
    int32_t found = findResource(definitions, name);
    if (found < 0) {
        return loaderFail(loader, "%s: the resource %s does not exist", place, name);
    }
    *resource = (uint8_t)found;
    return true;
}

static bool readHarvester(Loader* loader, const GameDefinitions* definitions, const char* place,
                          HarvesterDefinition* harvester) {
    char resourceName[DEFINITIONS_NAME_CAPACITY];
    int64_t capacity = 0;
    Fixed gatherRate = 0;
    Fixed unloadRate = 0;
    if (!loaderOpenTable(loader, place, "harvester")) {
        return false;
    }
    bool valid = loaderText(loader, place, "resource", resourceName, sizeof resourceName) &&
                 loaderInteger(loader, place, "capacity", 1, LARGEST_LOAD, &capacity) &&
                 loaderPositive(loader, place, "gatherRate", &gatherRate) &&
                 loaderPositive(loader, place, "unloadRate", &unloadRate);
    scriptClose(loader->script);
    harvester->capacity = (uint32_t)capacity;
    harvester->gatherPerTick = perTick(gatherRate, definitions->ticksPerSecond);
    harvester->unloadPerTick = perTick(unloadRate, definitions->ticksPerSecond);
    return valid &&
           readResourceName(loader, definitions, place, resourceName, &harvester->resource);
}

/* Reads the list of resource names that a refinery accepts. */
static bool readAccepted(Loader* loader, const GameDefinitions* definitions, const char* place,
                         RefineryDefinition* refinery) {
    if (!loaderOpenTable(loader, place, "accepts")) {
        return false;
    }
    bool valid = true;
    uint32_t count = scriptLength(loader->script);
    for (uint32_t position = 1; position <= count && valid; position++) {
        char name[DEFINITIONS_NAME_CAPACITY];
        uint8_t resource = 0;
        valid = scriptReadElementText(loader->script, position, name, sizeof name) ==
                    SCRIPT_READ_FOUND ||
                loaderFail(loader, "%s: refinery.accepts[%u] must be a name", place, position);
        valid = valid && readResourceName(loader, definitions, place, name, &resource);
        refinery->accepts |= valid ? 1U << resource : 0;
    }
    scriptClose(loader->script);
    return valid;
}

static bool readRefinery(Loader* loader, const GameDefinitions* definitions, const char* place,
                         RefineryDefinition* refinery) {
    if (!loaderOpenTable(loader, place, "refinery")) {
        return false;
    }
    bool valid = readAccepted(loader, definitions, place, refinery);
    scriptClose(loader->script);
    return valid;
}

static bool readFactory(Loader* loader, const char* place, FactoryDefinition* factory) {
    int64_t queueLength = 0;
    if (!loaderOpenTable(loader, place, "factory")) {
        return false;
    }
    bool valid =
        loaderInteger(loader, place, "queueLength", 1, DEFINITIONS_MAX_QUEUE, &queueLength);
    scriptClose(loader->script);
    factory->queueLength = (uint32_t)queueLength;
    return valid;
}

/* Reads the cost table, whose keys are resource names and whose values are whole amounts. */
static bool readCost(Loader* loader, const GameDefinitions* definitions, const char* place,
                     BuildDefinition* build) {
    if (!loaderOpenTable(loader, place, "cost")) {
        return false;
    }
    bool valid = true;
    for (uint32_t resource = 0; resource < definitions->resourceCount && valid; resource++) {
        const char* name = definitions->resources[resource].name;
        int64_t amount = 0;
        if (scriptHasField(loader->script, name)) {
            valid = loaderInteger(loader, place, name, 0, LARGEST_STOCK, &amount);
        }
        build->cost[resource] = (uint32_t)amount;
    }
    scriptClose(loader->script);
    return valid;
}

static bool readBuild(Loader* loader, const GameDefinitions* definitions, const char* place,
                      BuildDefinition* build) {
    Fixed seconds = 0;
    if (!loaderOpenTable(loader, place, "build")) {
        return false;
    }
    bool valid = readCost(loader, definitions, place, build) &&
                 loaderPositive(loader, place, "time", &seconds);
    scriptClose(loader->script);
    build->ticks = loaderSecondsToTicks(seconds, definitions->ticksPerSecond);
    return valid;
}

/*
 * Reads the optional power of a building, which is positive when it makes
 * power, whether the power it makes follows its health, and whether the
 * building needs power to operate.
 */
static bool readPower(Loader* loader, const char* place, BuildingDefinition* building) {
    if (!loaderOpenTable(loader, place, "building")) {
        return false;
    }
    int64_t power = 0;
    bool valid = (!scriptHasField(loader->script, "power") ||
                  loaderInteger(loader, place, "power", -LARGEST_POWER, LARGEST_POWER, &power)) &&
                 loaderOptionalBoolean(loader, place, "powerFollowsHealth", false,
                                       &building->powerFollowsHealth) &&
                 loaderOptionalBoolean(loader, place, "needsPower", false, &building->needsPower);
    scriptClose(loader->script);
    building->power = (int32_t)power;
    return valid;
}

/* Reads a component that is present, after setting its bit. */
static bool hasComponent(Loader* loader, const char* key, uint32_t flag, EntityDefinition* type) {
    if (!scriptHasField(loader->script, key)) {
        return false;
    }
    type->components |= flag;
    return true;
}

bool economyReadComponents(Loader* loader, const GameDefinitions* definitions, const char* place,
                           EntityDefinition* type) {
    bool valid = true;
    if (hasComponent(loader, "harvester", COMPONENT_HARVESTER, type)) {
        valid = readHarvester(loader, definitions, place, &type->harvester);
    }
    if (valid && hasComponent(loader, "refinery", COMPONENT_REFINERY, type)) {
        valid = readRefinery(loader, definitions, place, &type->refinery);
    }
    if (valid && hasComponent(loader, "factory", COMPONENT_FACTORY, type)) {
        valid = readFactory(loader, place, &type->factory);
    }
    if (valid && scriptHasField(loader->script, "build")) {
        type->buildable = true;
        valid = readBuild(loader, definitions, place, &type->build);
    }
    if (valid && (type->components & COMPONENT_BUILDING)) {
        valid = readPower(loader, place, &type->building);
    }
    if (!valid) {
        return false;
    }
    if ((type->components & COMPONENT_HARVESTER) && !(type->components & COMPONENT_MOVEMENT)) {
        return loaderFail(loader, "%s: a harvester needs a movement component", place);
    }
    uint32_t onlyBuildings = COMPONENT_REFINERY | COMPONENT_FACTORY;
    if ((type->components & onlyBuildings) && !(type->components & COMPONENT_BUILDING)) {
        return loaderFail(loader, "%s: a refinery or a factory needs a building component", place);
    }
    return true;
}

/*
 * Reads an optional list of entity type names into a set. Every named type
 * must have all the components of the required bits.
 */
static bool readTypeSet(Loader* loader, const GameDefinitions* definitions, const char* place,
                        const char* key, uint32_t required, EntityTypeSet* set) {
    if (!scriptHasField(loader->script, key)) {
        return true;
    }
    if (!loaderOpenTable(loader, place, key)) {
        return false;
    }
    bool valid = true;
    uint32_t count = scriptLength(loader->script);
    for (uint32_t position = 1; position <= count && valid; position++) {
        char name[DEFINITIONS_NAME_CAPACITY];
        valid = scriptReadElementText(loader->script, position, name, sizeof name) ==
                    SCRIPT_READ_FOUND ||
                loaderFail(loader, "%s: %s[%u] must be a name", place, key, position);
        int32_t found = valid ? definitionsFindEntityType(definitions, name) : -1;
        if (valid && found < 0) {
            valid = loaderFail(loader, "%s: the entity type %s does not exist", place, name);
        } else if (valid && (definitions->entityTypes[found].components & required) != required) {
            valid = loaderFail(loader, "%s: %s cannot be listed in %s", place, name, key);
        }
        if (valid && found >= 0) {
            *set |= (EntityTypeSet)1 << found;
        }
    }
    scriptClose(loader->script);
    return valid;
}

static bool linkBuild(Loader* loader, const GameDefinitions* definitions, const char* place,
                      BuildDefinition* build) {
    if (!loaderOpenTable(loader, place, "build")) {
        return false;
    }
    bool valid = readTypeSet(loader, definitions, place, "producedBy", COMPONENT_FACTORY,
                             &build->producers) &&
                 readTypeSet(loader, definitions, place, "requires", COMPONENT_BUILDING,
                             &build->prerequisites);
    scriptClose(loader->script);
    return valid;
}

/* Resolves the free unit of a building, which must be able to move. */
static bool linkFreeUnit(Loader* loader, const GameDefinitions* definitions, const char* place,
                         BuildingDefinition* building) {
    if (!loaderOpenTable(loader, place, "building")) {
        return false;
    }
    bool valid = true;
    if (scriptHasField(loader->script, "freeUnit")) {
        char name[DEFINITIONS_NAME_CAPACITY];
        valid = loaderText(loader, place, "freeUnit", name, sizeof name);
        int32_t found = valid ? definitionsFindEntityType(definitions, name) : -1;
        if (valid &&
            (found < 0 || !(definitions->entityTypes[found].components & COMPONENT_MOVEMENT))) {
            valid = loaderFail(loader, "%s: freeUnit must name a unit that moves", place);
        }
        building->hasFreeUnit = valid;
        building->freeUnit = (uint16_t)(valid ? found : 0);
    }
    scriptClose(loader->script);
    return valid;
}

static bool linkList(Loader* loader, GameDefinitions* definitions, const char* name,
                     uint32_t firstType) {
    if (!loaderOpenGlobal(loader, name)) {
        return false;
    }
    bool valid = true;
    uint32_t count = scriptLength(loader->script);
    for (uint32_t position = 1; position <= count && valid; position++) {
        EntityDefinition* type = &definitions->entityTypes[firstType + position - 1];
        scriptOpenElement(loader->script, position);
        if (type->buildable) {
            valid = linkBuild(loader, definitions, type->name, &type->build);
        }
        if (valid && (type->components & COMPONENT_BUILDING)) {
            valid = linkFreeUnit(loader, definitions, type->name, &type->building);
        }
        scriptClose(loader->script);
    }
    scriptClose(loader->script);
    return valid;
}

bool economyLinkTypes(Loader* loader, GameDefinitions* definitions, uint32_t unitCount) {
    return linkList(loader, definitions, "units", 0) &&
           linkList(loader, definitions, "buildings", unitCount);
}

void economyHashEntityType(StateHash* hash, const EntityDefinition* type) {
    stateHashUint32(hash, (uint32_t)type->building.power);
    stateHashUint32(hash, type->building.needsPower);
    stateHashUint32(hash, type->building.hasFreeUnit);
    stateHashUint32(hash, type->building.freeUnit);
    /* Only a building whose power follows its health adds to the hash, so other games keep theirs.
     */
    if (type->building.powerFollowsHealth) {
        stateHashUint32(hash, type->building.powerFollowsHealth);
    }
    stateHashUint32(hash, type->harvester.resource);
    stateHashUint32(hash, type->harvester.capacity);
    stateHashUint32(hash, (uint32_t)type->harvester.gatherPerTick);
    stateHashUint32(hash, (uint32_t)type->harvester.unloadPerTick);
    stateHashUint32(hash, type->refinery.accepts);
    stateHashUint32(hash, type->factory.queueLength);
    stateHashUint32(hash, type->buildable);
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        stateHashUint32(hash, type->build.cost[resource]);
    }
    stateHashUint32(hash, type->build.ticks);
    stateHashUint64(hash, type->build.producers);
    stateHashUint64(hash, type->build.prerequisites);
}

void economyHashGame(StateHash* hash, const GameDefinitions* definitions) {
    stateHashUint32(hash, definitions->resourceCount);
    for (uint32_t index = 0; index < definitions->resourceCount; index++) {
        const ResourceType* resource = &definitions->resources[index];
        stateHashBytes(hash, resource->name, strlen(resource->name) + 1);
        stateHashUint32(hash, resource->startingStock);
        /* A resource that does not regrow hashes as before regrowth existed. */
        if (resource->regrowth > 0) {
            stateHashUint32(hash, (uint32_t)resource->regrowth);
        }
    }
    const GameRules* rules = &definitions->rules;
    stateHashUint32(hash, rules->placementDistance);
    stateHashUint32(hash, (uint32_t)rules->sellShare);
    stateHashUint32(hash, (uint32_t)rules->repairPerTick);
    stateHashUint32(hash, (uint32_t)rules->repairShare);
    stateHashUint32(hash, (uint32_t)rules->shortageSpeed);
}
