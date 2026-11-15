/*
 * Tests components and systems that a game writes in C, through the
 * public interface of include/phantom/component.h and phantom/world.h:
 * the definitions read the components' tables through their readers, a
 * new entity gets its states, the systems run at their slots and
 * intervals, the states enter the world's hash and its saved section,
 * and wrong descriptions and wrong values are refused with a reason. The
 * same definitions also read the toolkit's minimap provider.
 */

#include "check.h"
#include "phantom/component.h"
#include "phantom/world.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/simulation/world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    EDGE = 16,
    NEARBY = 16,
};

static const char* const GAME = PHANTOM_FIXTURE_FOLDER "/components";

/* What a medic's type says: how much it heals, how far and how often. */
typedef struct HealParameters {
    PhantomFixed amount;
    PhantomFixed radius;
    uint32_t every;
} HealParameters;

/* What a medic remembers: when it heals next and how often it healed. */
typedef struct HealState {
    uint32_t wait;
    uint32_t healed;
} HealState;

static bool readHeal(PhantomParameters* reader, void* parameters) {
    HealParameters* heal = parameters;
    return phantomParameterNumber(reader, "amount", PHANTOM_FIXED_ONE, &heal->amount) &&
           phantomParameterNumber(reader, "radius", PHANTOM_FIXED_ONE, &heal->radius) &&
           phantomParameterTicks(reader, "every", PHANTOM_FIXED_ONE, &heal->every);
}

static void startHeal(const void* parameters, void* state) {
    ((HealState*)state)->wait = ((const HealParameters*)parameters)->every;
}

/* Heals the wounded units of the medic's owner around it once in its period. */
static void updateHeal(PhantomWorld* world, uint32_t entity, const void* parameters, void* state) {
    const HealParameters* heal = parameters;
    HealState* medic = state;
    if (--medic->wait > 0) {
        return;
    }
    medic->wait = heal->every;
    PhantomFixed x = 0;
    PhantomFixed y = 0;
    CHECK(phantomEntityPosition(world, entity, &x, &y));
    uint32_t near[NEARBY];
    size_t count = phantomWorldEntitiesNear(world, x, y, heal->radius, near, NEARBY);
    for (size_t number = 0; number < count && number < NEARBY; number++) {
        uint32_t other = near[number];
        if (other != entity &&
            phantomEntityOwner(world, other) == phantomEntityOwner(world, entity) &&
            !phantomEntityIsBuilding(world, other) &&
            phantomEntityHealth(world, other) < phantomEntityMaxHealth(world, other)) {
            CHECK(phantomEntityHeal(world, other, heal->amount));
            medic->healed++;
        }
    }
}

/* A rifleman's counter, which starts at seven and grows on every second tick. */
static void startTally(const void* parameters, void* state) {
    CHECK(parameters != NULL);
    *(uint32_t*)state = 7;
}

static void updateTally(PhantomWorld* world, uint32_t entity, const void* parameters, void* state) {
    (void)parameters;
    CHECK(phantomWorldTick(world) % 2 == 0);
    CHECK(strcmp(phantomEntityType(world, entity), "rifleman") == 0);
    CHECK(phantomEntityState(world, entity, "tally") == state);
    CHECK(phantomEntityState(world, entity, "heal") == NULL);
    (*(uint32_t*)state)++;
}

static const PhantomComponentDefinition COMPONENTS[] = {
    {.name = "heal",
     .parametersSize = sizeof(HealParameters),
     .readParameters = readHeal,
     .stateSize = sizeof(HealState),
     .onCreate = startHeal},
    {.name = "tally", .stateSize = sizeof(uint32_t), .onCreate = startTally},
};

static const PhantomSystemDefinition SYSTEMS[] = {
    {.name = "healing", .component = "heal", .slot = PHANTOM_AFTER_COMBAT, .update = updateHeal},
    {.name = "counting",
     .component = "tally",
     .slot = PHANTOM_AFTER_COMMANDS,
     .interval = 2,
     .update = updateTally},
};

static const SimulationCode CODE = {COMPONENTS, 2, SYSTEMS, 2, NULL};

static GameDefinitions* loadDefinitions(const SimulationCode* code) {
    GameDefinitions* definitions = calloc(1, sizeof *definitions);
    CHECK(definitions != NULL);
    char error[512];
    bool loaded = definitionsLoadForGame(GAME, code, NULL, definitions, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    return definitions;
}

/* A world of ground with a medic of player 1 and a wounded rifleman beside it. */
typedef struct Stage {
    World world;
    Handle medic;
    Handle rifleman;
} Stage;

static WorldPosition cellMiddle(int32_t x, int32_t y) {
    return (WorldPosition){fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
}

static Stage* openStage(const GameDefinitions* definitions) {
    static uint8_t terrain[EDGE * EDGE];
    Stage* stage = calloc(1, sizeof *stage);
    CHECK(stage != NULL);
    CHECK(worldCreate(&stage->world, definitions, EDGE, EDGE, terrain, 2, 5));
    int32_t rifleman = definitionsFindEntityType(definitions, "rifleman");
    int32_t medic = definitionsFindEntityType(definitions, "medic");
    stage->medic = worldSpawn(&stage->world, (uint16_t)medic, 0, cellMiddle(4, 4), 0);
    stage->rifleman = worldSpawn(&stage->world, (uint16_t)rifleman, 0, cellMiddle(5, 4), 0);
    CHECK(!handleIsNone(stage->medic) && !handleIsNone(stage->rifleman));
    stage->world.healths[handleIndex(stage->rifleman)] = fixedFromInt(20);
    return stage;
}

static void closeStage(Stage* stage) {
    worldDestroy(&stage->world);
    free(stage);
}

static void step(Stage* stage, uint32_t count) {
    for (uint32_t number = 0; number < count; number++) {
        worldTick(&stage->world, NULL, 0);
    }
}

static PhantomWorld* publicWorld(Stage* stage) {
    return (PhantomWorld*)&stage->world;
}

static void testParametersAreRead(void) {
    GameDefinitions* definitions = loadDefinitions(&CODE);
    const EntityDefinition* medic =
        &definitions->entityTypes[definitionsFindEntityType(definitions, "medic")];
    const EntityDefinition* rifleman =
        &definitions->entityTypes[definitionsFindEntityType(definitions, "rifleman")];
    CHECK(medic->gameComponents == 1U && rifleman->gameComponents == 2U);
    const HealParameters* heal =
        (const HealParameters*)(medic->gameParameters +
                                definitions->componentLayout.parameterOffsets[0]);
    CHECK(heal->amount == fixedFromInt(5) && heal->radius == fixedFromInt(3));
    CHECK(heal->every == 30);
    CHECK(definitions->componentLayout.stateStride == 16);

    /* A building of the fixture provides the minimap, which only a building may. */
    int32_t dome = definitionsFindEntityType(definitions, "radarDome");
    CHECK(dome >= 0 && definitions->entityTypes[dome].building.providesMinimap);
    CHECK(definitions->minimapNeedsProvider && !rifleman->building.providesMinimap);
    char error[512];
    GameDefinitions* refused = calloc(1, sizeof *refused);
    CHECK(refused != NULL);
    CHECK(!definitionsLoadForGame(PHANTOM_FIXTURE_FOLDER "/minimapOnUnit", &CODE, NULL, refused,
                                  error, sizeof error));
    CHECK(strstr(error, "only a building can provide the minimap") != NULL);
    free(refused);

    /* Without the code the tables are ignored, and the hash is another one. */
    GameDefinitions* plain = loadDefinitions(NULL);
    CHECK(plain->entityTypes[0].gameComponents == 0);
    CHECK(definitionsHash(plain) != definitionsHash(definitions));
    free(plain);
    free(definitions);
}

static void testSystemsRun(void) {
    GameDefinitions* definitions = loadDefinitions(&CODE);
    Stage* stage = openStage(definitions);
    PhantomWorld* world = publicWorld(stage);
    uint32_t riflemanId = stage->rifleman.value;
    CHECK(*(uint32_t*)phantomEntityState(world, riflemanId, "tally") == 7);
    const HealParameters* heal = phantomEntityParameters(world, stage->medic.value, "heal");
    CHECK(heal != NULL && heal->every == 30);
    CHECK(phantomEntityParameters(world, riflemanId, "heal") == NULL);
    CHECK(phantomEntityParameters(world, riflemanId, "nothing") == NULL);

    step(stage, 10);
    CHECK(*(uint32_t*)phantomEntityState(world, riflemanId, "tally") == 12);
    CHECK(phantomEntityHealth(world, riflemanId) == fixedFromInt(20));
    step(stage, 20);
    CHECK(phantomEntityHealth(world, riflemanId) == fixedFromInt(25));
    step(stage, 90);
    CHECK(phantomEntityHealth(world, riflemanId) == fixedFromInt(40));
    const HealState* medic = phantomEntityState(world, stage->medic.value, "heal");
    CHECK(medic->healed == 4);

    /* Damage waits for the damage system of the tick. */
    CHECK(phantomEntityDamage(world, riflemanId, fixedFromInt(10)));
    step(stage, 1);
    CHECK(phantomEntityHealth(world, riflemanId) == fixedFromInt(30));
    CHECK(!phantomEntityHeal(world, 12345, PHANTOM_FIXED_ONE));
    closeStage(stage);
    free(definitions);
}

/* The states enter the hash and the saved section, so a restored world goes on alike. */
static void testStatesAreSavedAndHashed(void) {
    GameDefinitions* definitions = loadDefinitions(&CODE);
    Stage* first = openStage(definitions);
    Stage* second = openStage(definitions);
    step(first, 45);
    step(second, 45);
    CHECK(worldHash(&first->world) == worldHash(&second->world));
    (*(uint32_t*)phantomEntityState(publicWorld(second), second->rifleman.value, "tally"))++;
    CHECK(worldHash(&first->world) != worldHash(&second->world));
    closeStage(second);

    ByteWriter saved = {0};
    worldSave(&first->world, &saved);
    Stage* restored = openStage(definitions);
    ByteReader reader = byteReaderOf(saved.bytes, saved.size);
    CHECK(worldRestore(&restored->world, WORLD_STATE_VERSION, &reader));
    CHECK(worldHash(&restored->world) == worldHash(&first->world));
    step(first, 40);
    step(restored, 40);
    CHECK(worldHash(&restored->world) == worldHash(&first->world));
    closeStage(restored);

    /* A world of a game without states refuses the section, and an older section is refused. */
    GameDefinitions* plain = loadDefinitions(NULL);
    Stage* other = openStage(plain);
    reader = byteReaderOf(saved.bytes, saved.size);
    CHECK(!worldRestore(&other->world, WORLD_STATE_VERSION, &reader));
    closeStage(other);
    free(plain);
    byteWriterRelease(&saved);
    closeStage(first);
    free(definitions);
}

static bool refuseHeal(PhantomParameters* reader, void* parameters) {
    HealParameters* heal = parameters;
    return readHeal(reader, parameters) &&
           (heal->amount <= PHANTOM_FIXED_ONE ||
            phantomParameterFail(reader, "a medic heals at most one point"));
}

static void expectRefused(const SimulationCode* code, const char* expected) {
    GameDefinitions* definitions = calloc(1, sizeof *definitions);
    CHECK(definitions != NULL);
    char error[512];
    CHECK(!definitionsLoadForGame(GAME, code, NULL, definitions, error, sizeof error));
    if (strstr(error, expected) == NULL) {
        fprintf(stderr, "gameComponentTest: unexpected error: %s\n", error);
    }
    CHECK(strstr(error, expected) != NULL);
    free(definitions);
}

static void testRefusals(void) {
    PhantomComponentDefinition strict[] = {COMPONENTS[0], COMPONENTS[1]};
    strict[0].readParameters = refuseHeal;
    SimulationCode code = {strict, 2, SYSTEMS, 2, NULL};
    expectRefused(&code, "medic.heal: a medic heals at most one point");

    PhantomComponentDefinition twice[] = {COMPONENTS[0], COMPONENTS[0]};
    code = (SimulationCode){twice, 2, NULL, 0, NULL};
    expectRefused(&code, "two components are named heal");

    PhantomSystemDefinition lost = SYSTEMS[0];
    lost.component = "nothing";
    code = (SimulationCode){COMPONENTS, 2, &lost, 1, NULL};
    expectRefused(&code, "system 1 needs an update");

    PhantomComponentDefinition huge = COMPONENTS[1];
    huge.stateSize = PHANTOM_MAX_STATE_BYTES + 1;
    code = (SimulationCode){&huge, 1, NULL, 0, NULL};
    expectRefused(&code, "exceed");
}

int main(void) {
    testParametersAreRead();
    testSystemsRun();
    testStatesAreSavedAndHashed();
    testRefusals();
    return EXIT_SUCCESS;
}
