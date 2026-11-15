/*
 * Plays the test mission of the proving ground, the foothold, through a
 * match, as the program does. One scripted player takes the pass, silences
 * the enemy outpost by destroying its power plant and destroys the outpost,
 * which wins; another sends its army away, so the raids destroy its
 * construction yard, which loses. The winning game is played twice and
 * must give the same state hash on every tick, it is recorded and played
 * back to the same hashes, and a mission restored from its saved section
 * halfway through must continue exactly like the original.
 */

#include "check.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/match/match.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    LONGEST_GAME = 9000,
    /* The units of map.lua in their order: the blue base, its army and the red base. */
    BLUE_YARD = 0,
    BLUE_BARRACKS = 2,
    BLUE_HARVESTER = 4,
    BLUE_ARMY = 5,
    BLUE_ARMY_SIZE = 6,
    RED_OUTPOST = 11,
    RED_PLANT = 12,
    /* The reinforcements arrive after 45 seconds, and the restored game is split here. */
    AFTER_REINFORCEMENTS = 1400,
    HALFWAY = 1500,
};

static const char* const RECORDING = PHANTOM_TEST_OUTPUT "/foothold.phr";

/* What a scripted player has done so far, and what the game showed along the way. */
typedef struct Player {
    bool winning;
    uint32_t sequence;
    bool attackedOutpost;
    bool sawUnpoweredOutpost;
} Player;

static Match* startMission(const char* recordPath, const char* replayPath) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER,
        .missionName = "foothold",
        .seed = 2026,
        .recordPath = recordPath,
        .replayPath = replayPath,
    };
    bool started = matchStart(match, &settings);
    if (!started) {
        fprintf(stderr, "%s\n", match->error);
    }
    CHECK(started && match->mission != NULL);
    return match;
}

static void finishMatch(Match* match) {
    CHECK(matchEnd(match));
    free(match);
}

static Handle unitAt(const Match* match, uint32_t number) {
    return poolHandleAt(&match->world.entities, number);
}

static bool isAlive(const Match* match, uint32_t number) {
    return worldEntity(&match->world, unitAt(match, number)) != NULL;
}

static void queue(Match* match, Player* player, Command command) {
    command.tick = match->world.tick + 1;
    command.player = 0;
    command.sequence = player->sequence++;
    CHECK(commandQueuePush(&match->queue, &command));
}

/* Orders every blue unit that fights, which leaves out the harvesters. */
static void orderArmy(Match* match, Player* player, Command order) {
    const World* world = &match->world;
    order.entityCount = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES && order.entityCount < 64; index++) {
        const EntityRecord* record = worldEntity(world, unitAt(match, index));
        if (record != NULL && world->owners[index] == 0 &&
            (record->components & COMPONENT_WEAPON) && (record->components & COMPONENT_MOVEMENT)) {
            order.entities[order.entityCount++] = unitAt(match, index);
        }
    }
    queue(match, player, order);
}

static Command moveTo(int32_t x, int32_t y) {
    return (Command){
        .type = COMMAND_MOVE,
        .targetPosition = {fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0}};
}

static Command attack(const Match* match, uint32_t target) {
    return (Command){.type = COMMAND_ATTACK, .targetEntity = unitAt(match, target)};
}

/*
 * The winning player makes its barracks primary, takes the pass, attacks
 * the red power plant once its reinforcements have come, and the outpost
 * as soon as the plant is gone.
 */
static void playToWin(Match* match, Player* player) {
    uint32_t tick = match->world.tick;
    if (tick == 5) {
        Command primary = {.type = COMMAND_PRIMARY, .entityCount = 1};
        primary.entities[0] = unitAt(match, BLUE_BARRACKS);
        queue(match, player, primary);
        orderArmy(match, player, moveTo(19, 11));
    }
    if (tick == AFTER_REINFORCEMENTS) {
        orderArmy(match, player, attack(match, RED_PLANT));
    }
    if (tick > AFTER_REINFORCEMENTS && !isAlive(match, RED_PLANT) && !player->attackedOutpost) {
        orderArmy(match, player, attack(match, RED_OUTPOST));
        player->attackedOutpost = true;
    }
}

/* The losing player sends its army away from the base, so nothing defends the yard. */
static void playToLose(Match* match, Player* player) {
    if (match->world.tick == 5 || match->world.tick == AFTER_REINFORCEMENTS) {
        orderArmy(match, player, moveTo(10, 21));
    }
}

/* Queues the player's orders for the coming tick and runs it. */
static void playTick(Match* match, Player* player) {
    if (!match->replaying) {
        if (player->winning) {
            playToWin(match, player);
        } else {
            playToLose(match, player);
        }
    }
    matchStep(match);
    const PlayerEconomy* red = &match->world.players[1];
    player->sawUnpoweredOutpost |= isAlive(match, RED_OUTPOST) && red->powerUsed > red->powerMade;
}

static const MissionObjective* objective(const MissionStatus* status, const char* key) {
    for (uint32_t number = 0; number < status->objectiveCount; number++) {
        if (strcmp(status->objectives[number].key, key) == 0) {
            return &status->objectives[number];
        }
    }
    CHECK(false);
    return NULL;
}

/* Plays a game to its end and returns the state hash after every tick. */
static uint32_t playGame(Match* match, Player* player, uint64_t* hashes) {
    while (!matchMissionOver(match) && match->world.tick < LONGEST_GAME) {
        playTick(match, player);
        hashes[match->world.tick] = worldHash(&match->world);
    }
    return match->world.tick;
}

static uint64_t winningHashes[LONGEST_GAME + 1];
static uint64_t otherHashes[LONGEST_GAME + 1];

static void testWinningGame(void) {
    Match* match = startMission(RECORDING, NULL);
    Player player = {.winning = true};
    uint32_t lastTick = playGame(match, &player, winningHashes);
    const MissionStatus* status = matchMissionStatus(match);
    CHECK(matchMissionOver(match) && lastTick < 6000);
    CHECK(status->outcomes[0] == MISSION_WON && status->outcomes[1] == MISSION_LOST);
    CHECK(objective(status, "pass")->state == MISSION_OBJECTIVE_DONE);
    CHECK(objective(status, "outpost")->state == MISSION_OBJECTIVE_DONE);
    CHECK(objective(status, "yard")->state == MISSION_OBJECTIVE_OPEN);
    CHECK(strcmp(status->title, "Foothold") == 0);
    CHECK(player.sawUnpoweredOutpost && !isAlive(match, RED_OUTPOST) && isAlive(match, BLUE_YARD));
    CHECK(missionErrorCount(match->mission) == 0);
    /* A mission that is over runs no more ticks. */
    matchStep(match);
    CHECK(match->world.tick == lastTick);
    printf("the foothold was won on tick %u\n", lastTick);
    finishMatch(match);

    /* The same game played again gives the same hash on every tick. */
    Match* again = startMission(NULL, NULL);
    Player second = {.winning = true};
    CHECK(playGame(again, &second, otherHashes) == lastTick);
    CHECK(memcmp(winningHashes + 1, otherHashes + 1, sizeof(uint64_t) * lastTick) == 0);
    finishMatch(again);

    /* The replay reproduces the game, mission and all, tick by tick. */
    Match* playback = startMission(NULL, RECORDING);
    Player watcher = {.winning = true};
    while (!playback->replayFinished && !matchMissionOver(playback)) {
        playTick(playback, &watcher);
        CHECK(worldHash(&playback->world) == winningHashes[playback->world.tick]);
    }
    CHECK(playback->world.tick == lastTick && playback->firstMismatchTick == 0);
    CHECK(matchMissionStatus(playback)->outcomes[0] == MISSION_WON);
    finishMatch(playback);
}

static void testLosingGame(void) {
    Match* match = startMission(NULL, NULL);
    Player player = {.winning = false};
    uint32_t lastTick = playGame(match, &player, otherHashes);
    const MissionStatus* status = matchMissionStatus(match);
    CHECK(matchMissionOver(match));
    CHECK(status->outcomes[0] == MISSION_LOST && status->outcomes[1] == MISSION_WON);
    CHECK(objective(status, "yard")->state == MISSION_OBJECTIVE_FAILED);
    CHECK(objective(status, "outpost")->state == MISSION_OBJECTIVE_OPEN);
    CHECK(!isAlive(match, BLUE_YARD) && isAlive(match, RED_OUTPOST));
    CHECK(missionErrorCount(match->mission) == 0);
    printf("the foothold was lost on tick %u\n", lastTick);
    finishMatch(match);
}

/* Reads the mission script of the foothold, as the match does. */
static char* readScript(void) {
    FILE* file = fopen(PHANTOM_GAME_FOLDER "/maps/foothold/mission.lua", "rb");
    CHECK(file != NULL);
    static char text[65536];
    size_t length = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[length] = '\0';
    return text;
}

/*
 * Two winning games run to the same tick. The second then replaces its
 * mission by a fresh one of the same script that restores the first's
 * saved section without starting, and both must go on identically.
 */
static void testRestoredMissionContinues(void) {
    Match* original = startMission(NULL, NULL);
    Match* restored = startMission(NULL, NULL);
    Player first = {.winning = true};
    Player second = {.winning = true};
    while (original->world.tick < HALFWAY) {
        playTick(original, &first);
        playTick(restored, &second);
    }
    MissionBytes saved;
    char error[512];
    CHECK(missionSave(original->mission, &saved, error, sizeof error));
    missionDestroy(restored->mission);
    restored->mission =
        missionCreate(&restored->world, "=foothold", readScript(), 1, error, sizeof error);
    CHECK(restored->mission != NULL);
    CHECK(missionRestore(restored->mission, saved.bytes, saved.size, error, sizeof error));
    missionFreeBytes(&saved);
    while (!matchMissionOver(original) && original->world.tick < LONGEST_GAME) {
        playTick(original, &first);
        playTick(restored, &second);
        CHECK(worldHash(&original->world) == worldHash(&restored->world));
    }
    CHECK(matchMissionOver(restored));
    CHECK(matchMissionStatus(restored)->outcomes[0] == MISSION_WON);
    MissionBytes end;
    MissionBytes restoredEnd;
    CHECK(missionSave(original->mission, &end, error, sizeof error));
    CHECK(missionSave(restored->mission, &restoredEnd, error, sizeof error));
    CHECK(end.size == restoredEnd.size && memcmp(end.bytes, restoredEnd.bytes, end.size) == 0);
    missionFreeBytes(&end);
    missionFreeBytes(&restoredEnd);
    finishMatch(original);
    finishMatch(restored);
}

/* A replay of a mission refuses to play when the script has changed since. */
static void testChangedScriptIsRefused(void) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    FILE* source = fopen(RECORDING, "rb");
    CHECK(source != NULL);
    static uint8_t bytes[1 << 20];
    size_t size = fread(bytes, 1, sizeof bytes, source);
    fclose(source);
    /* The mission's hash lies at byte 45 of the header. */
    bytes[45] ^= 1;
    const char* tampered = PHANTOM_TEST_OUTPUT "/footholdTampered.phr";
    FILE* target = fopen(tampered, "wb");
    CHECK(target != NULL && fwrite(bytes, 1, size, target) == size);
    fclose(target);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .replayPath = tampered};
    CHECK(!matchStart(match, &settings));
    CHECK(strstr(match->error, "mission") != NULL);
    free(match);
}

int main(void) {
    testWinningGame();
    testLosingGame();
    testRestoredMissionContinues();
    testChangedScriptIsRefused();
    return EXIT_SUCCESS;
}
