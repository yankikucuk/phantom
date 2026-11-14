#include "multiplayer/multiplayerGame.h"

#include "simulation/world.h"

#include <stdio.h>
#include <string.h>

void multiplayerMatchSettings(const NetClient* client, const char* gameFolder,
                              MatchSettings* settings) {
    *settings = (MatchSettings){
        .gameFolder = gameFolder,
        .mapName = client->lobby.mapName,
        .seed = client->seed,
        .fogDisabled = !client->lobby.fogOfWar,
    };
    for (uint32_t slot = 0; slot < client->lobby.slotCount; slot++) {
        const NetSlot* place = &client->lobby.slots[slot];
        if (place->kind != NET_SLOT_COMPUTER) {
            continue;
        }
        MatchOpponent* opponent = &settings->opponents[settings->opponentCount++];
        *opponent = (MatchOpponent){.player = (uint8_t)slot,
                                    .difficulty = (OpponentDifficulty)place->difficulty};
        snprintf(opponent->script, sizeof opponent->script, "%s", place->script);
    }
}

/* Puts the commands of the turn that the tick starts into the match's queue. */
static bool queueTurn(NetClient* client, Match* match, uint32_t tick) {
    const NetTurn* turn = netLockstepTurnStartingAt(&client->lockstep, tick);
    for (uint32_t number = 0; turn != NULL && number < turn->count; number++) {
        if (!commandQueuePush(&match->queue, &turn->commands[number])) {
            return false;
        }
    }
    return true;
}

/* Lets computer opponents take over the slots whose players left, from the turn the relay named. */
static bool replaceLeavers(NetClient* client, Match* match, uint32_t tick, const char* gameFolder,
                           const MatchOpponent* replacement) {
    while (client->replacementsDone < client->replacementCount) {
        const NetReplacement* leaver = &client->replacements[client->replacementsDone];
        if (tick != netFirstTickOf(leaver->turn)) {
            /* A replacement for a turn the match has passed would split the machines apart. */
            return tick < netFirstTickOf(leaver->turn);
        }
        MatchOpponent settings = *replacement;
        settings.player = leaver->slot;
        if (!matchAddOpponent(match, gameFolder, &settings)) {
            return false;
        }
        client->replacementsDone++;
    }
    return true;
}

MultiplayerStep multiplayerStep(NetClient* client, Match* match, const char* gameFolder,
                                const MatchOpponent* replacement) {
    uint32_t tick = match->world.tick + 1;
    netClientSendCommands(client, tick);
    if (!netLockstepMayRun(&client->lockstep, tick)) {
        return MULTIPLAYER_WAITING;
    }
    if (!queueTurn(client, match, tick) ||
        !replaceLeavers(client, match, tick, gameFolder, replacement)) {
        return MULTIPLAYER_FAILED;
    }
    matchStep(match);
    if (tick % NET_TURN_TICKS == 0) {
        netClientSendHash(client, netTurnOf(tick), worldHash(&match->world));
    }
    return MULTIPLAYER_RAN;
}
