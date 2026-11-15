#include "phantom/mission.h"

#include "strategy/mission/missionActions.h"

#include <string.h>

/*
 * The public functions of missions in C. Each one hands its arguments to
 * the runtime's shared action, as the Lua interface of mods does, and
 * records a refusal as the mission's latest error instead of raising one.
 */

static Mission* runtimeOf(PhantomMission* mission) {
    return (Mission*)mission;
}

static const Mission* readRuntimeOf(const PhantomMission* mission) {
    return (const Mission*)mission;
}

/* Records the refusal of an action, and tells whether the action was done. */
static bool done(const PhantomMission* mission, const char* action, const char* refusal) {
    if (refusal != NULL) {
        missionRecordRefusal((Mission*)mission, action, refusal);
    }
    return refusal == NULL;
}

uint32_t phantomMissionTick(const PhantomMission* mission) {
    return missionWorld(readRuntimeOf(mission))->tick;
}

uint32_t phantomMissionTicksPerSecond(const PhantomMission* mission) {
    return missionWorld(readRuntimeOf(mission))->definitions.ticksPerSecond;
}

int64_t phantomMissionRandom(PhantomMission* mission, int64_t low, int64_t high) {
    int64_t result = low;
    done(mission, "phantomMissionRandom",
         missionRandomBetween(runtimeOf(mission), low, high, &result));
    return result;
}

bool phantomMissionStartTimer(PhantomMission* mission, const char* name, int seconds) {
    return done(mission, "phantomMissionStartTimer",
                missionStartTimerFor(runtimeOf(mission), name, seconds, false));
}

bool phantomMissionStartInterval(PhantomMission* mission, const char* name, int seconds) {
    return done(mission, "phantomMissionStartInterval",
                missionStartTimerFor(runtimeOf(mission), name, seconds, true));
}

bool phantomMissionStopTimer(PhantomMission* mission, const char* name) {
    return done(mission, "phantomMissionStopTimer",
                missionStopTimerNamed(runtimeOf(mission), name));
}

bool phantomMissionWatchArea(PhantomMission* mission, const char* name, int x, int y, int width,
                             int height) {
    return done(mission, "phantomMissionWatchArea",
                missionWatchRectangle(runtimeOf(mission), name, x, y, width, height));
}

bool phantomMissionWatchMapArea(PhantomMission* mission, const char* name) {
    return done(mission, "phantomMissionWatchMapArea", missionWatchPlace(runtimeOf(mission), name));
}

bool phantomMissionRevealArea(PhantomMission* mission, const char* name, int player) {
    return done(mission, "phantomMissionRevealArea",
                missionRevealPlace(runtimeOf(mission), name, player));
}

bool phantomMissionMapArea(const PhantomMission* mission, const char* name, int* x, int* y,
                           int* width, int* height) {
    const MissionPlace* place = missionFindPlace(readRuntimeOf(mission), name);
    if (place == NULL) {
        return false;
    }
    *x = place->x;
    *y = place->y;
    *width = place->width;
    *height = place->height;
    return true;
}

bool phantomMissionSetTitle(PhantomMission* mission, const char* text) {
    return done(mission, "phantomMissionSetTitle", missionSetTitleText(runtimeOf(mission), text));
}

bool phantomMissionShowMessage(PhantomMission* mission, const char* text, int seconds) {
    return done(mission, "phantomMissionShowMessage",
                missionShowMessageFor(runtimeOf(mission), text, seconds < 0 ? -1 : seconds));
}

bool phantomMissionSetObjective(PhantomMission* mission, const char* key, const char* text) {
    return done(mission, "phantomMissionSetObjective",
                missionSetObjectiveText(runtimeOf(mission), key, text));
}

bool phantomMissionCompleteObjective(PhantomMission* mission, const char* key) {
    return done(mission, "phantomMissionCompleteObjective",
                missionSettleObjective(runtimeOf(mission), key, MISSION_OBJECTIVE_DONE));
}

bool phantomMissionFailObjective(PhantomMission* mission, const char* key) {
    return done(mission, "phantomMissionFailObjective",
                missionSettleObjective(runtimeOf(mission), key, MISSION_OBJECTIVE_FAILED));
}

bool phantomMissionWin(PhantomMission* mission, int player) {
    return done(mission, "phantomMissionWin",
                missionDecide(runtimeOf(mission), player, MISSION_WON));
}

bool phantomMissionLose(PhantomMission* mission, int player) {
    return done(mission, "phantomMissionLose",
                missionDecide(runtimeOf(mission), player, MISSION_LOST));
}

bool phantomMissionPlaySound(PhantomMission* mission, const char* path, int x, int y) {
    return done(mission, "phantomMissionPlaySound",
                missionPlaySoundAt(runtimeOf(mission), path, true, x, y));
}

bool phantomMissionPlaySoundEverywhere(PhantomMission* mission, const char* path) {
    return done(mission, "phantomMissionPlaySoundEverywhere",
                missionPlaySoundAt(runtimeOf(mission), path, false, 0, 0));
}

bool phantomMissionPlayMusic(PhantomMission* mission, const char* name) {
    return done(mission, "phantomMissionPlayMusic",
                missionPlayMusicNamed(runtimeOf(mission), name));
}

bool phantomMissionPlayVideo(PhantomMission* mission, const char* name) {
    return done(mission, "phantomMissionPlayVideo",
                missionPlayVideoNamed(runtimeOf(mission), name));
}

bool phantomMissionShowVideoPanel(PhantomMission* mission, const char* name) {
    return done(mission, "phantomMissionShowVideoPanel",
                missionShowVideoPanelNamed(runtimeOf(mission), name));
}

/* The array that a question fills, and how many units it found. */
typedef struct UnitArray {
    const Mission* mission;
    PhantomUnit* units;
    size_t capacity;
    size_t count;
} UnitArray;

static void collectUnit(void* context, const MissionUnit* unit) {
    UnitArray* array = context;
    if (array->units != NULL && array->count < array->capacity) {
        array->units[array->count] = missionPublicUnit(array->mission, unit);
    }
    array->count++;
}

/* The array of ids that creating units fills, and how many were created. */
typedef struct IdArray {
    uint32_t* ids;
    size_t capacity;
    size_t count;
} IdArray;

static void collectId(void* context, const MissionUnit* unit) {
    IdArray* array = context;
    if (array->ids != NULL && array->count < array->capacity) {
        array->ids[array->count] = unit->id;
    }
    array->count++;
}

size_t phantomMissionUnitsInArea(const PhantomMission* mission, int x, int y, int width, int height,
                                 int player, PhantomUnit* units, size_t capacity) {
    const Mission* runtime = readRuntimeOf(mission);
    UnitArray array = {runtime, units, capacity, 0};
    bool asked = done(mission, "phantomMissionUnitsInArea",
                      missionUnitsInRectangle(runtime, x, y, width, height, player,
                                              (MissionVisitor){collectUnit, &array}));
    return asked ? array.count : 0;
}

size_t phantomMissionBuildings(const PhantomMission* mission, int player, PhantomUnit* units,
                               size_t capacity) {
    const Mission* runtime = readRuntimeOf(mission);
    UnitArray array = {runtime, units, capacity, 0};
    bool asked = done(mission, "phantomMissionBuildings",
                      missionBuildingsOf(runtime, player, (MissionVisitor){collectUnit, &array}));
    return asked ? array.count : 0;
}

bool phantomMissionUnit(const PhantomMission* mission, uint32_t id, PhantomUnit* unit) {
    const Mission* runtime = readRuntimeOf(mission);
    MissionUnit found = {0};
    if (!missionUnitById(runtime, id, &found)) {
        return false;
    }
    *unit = missionPublicUnit(runtime, &found);
    return true;
}

uint32_t phantomMissionResources(const PhantomMission* mission, int player, const char* resource) {
    const World* world = missionWorld(readRuntimeOf(mission));
    for (uint32_t number = 0; resource != NULL && number < world->definitions.resourceCount;
         number++) {
        if (strcmp(world->definitions.resources[number].name, resource) == 0) {
            uint32_t amount = 0;
            bool asked = done(mission, "phantomMissionResources",
                              missionStockOf(readRuntimeOf(mission), player, number, &amount));
            return asked ? amount : 0;
        }
    }
    done(mission, "phantomMissionResources", "the game has no resource of this name");
    return 0;
}

bool phantomMissionCell(const PhantomMission* mission, int x, int y, PhantomCell* cell) {
    const Mission* runtime = readRuntimeOf(mission);
    const World* world = missionWorld(runtime);
    MissionCell found = {0};
    if (!done(mission, "phantomMissionCell", missionCellAt(runtime, x, y, &found))) {
        return false;
    }
    *cell = (PhantomCell){
        .terrain = world->definitions.terrainClasses[found.terrainClass].name,
        .buildable = found.buildable,
        .occupied = found.occupied,
        .resource = found.resource >= 0 ? world->definitions.resources[found.resource].name : NULL,
        .amount = found.amount,
    };
    return true;
}

size_t phantomMissionCreateUnits(PhantomMission* mission, int player, const char* type, int x,
                                 int y, int count, int degrees, uint32_t* ids, size_t capacity) {
    IdArray array = {ids, capacity, 0};
    bool created = done(mission, "phantomMissionCreateUnits",
                        missionCreateUnits(runtimeOf(mission), player, type, x, y, count, degrees,
                                           (MissionVisitor){collectId, &array}));
    return created ? array.count : 0;
}

uint32_t phantomMissionCreateBuilding(PhantomMission* mission, int player, const char* type, int x,
                                      int y, PhantomBuildingOptions options) {
    uint32_t id = 0;
    IdArray array = {&id, 1, 0};
    BuildingCreation creation = {options.underConstruction, options.checkRules};
    done(mission, "phantomMissionCreateBuilding",
         missionCreateBuildings(runtimeOf(mission), player, type, x, y, creation,
                                (MissionVisitor){collectId, &array}));
    return id;
}

bool phantomMissionMove(PhantomMission* mission, const uint32_t* ids, size_t count, int x, int y) {
    if ((ids == NULL && count > 0) || count > WORLD_MAX_ENTITIES) {
        return done(mission, "phantomMissionMove", "the ids are missing or too many");
    }
    return done(mission, "phantomMissionMove",
                missionMoveUnits(runtimeOf(mission), ids, (uint32_t)count, x, y));
}

bool phantomMissionAttack(PhantomMission* mission, const uint32_t* ids, size_t count,
                          uint32_t target) {
    if ((ids == NULL && count > 0) || count > WORLD_MAX_ENTITIES) {
        return done(mission, "phantomMissionAttack", "the ids are missing or too many");
    }
    return done(mission, "phantomMissionAttack",
                missionAttackWith(runtimeOf(mission), ids, (uint32_t)count, target));
}
