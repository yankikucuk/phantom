#include "network/netLockstep.h"

#include <stdlib.h>
#include <string.h>

bool netLockstepCreate(NetLockstep* lockstep) {
    *lockstep = (NetLockstep){.nextSendTurn = NET_INPUT_DELAY};
    lockstep->turns = calloc(NET_LOCKSTEP_WINDOW, sizeof(NetTurn));
    return lockstep->turns != NULL;
}

void netLockstepDestroy(NetLockstep* lockstep) {
    free(lockstep->turns);
    *lockstep = (NetLockstep){0};
}

static bool startsTurn(uint32_t tick) {
    return tick >= 1 && (tick - 1) % NET_TURN_TICKS == 0;
}

void netLockstepStartAt(NetLockstep* lockstep, uint32_t turn, bool joined) {
    lockstep->firstTurn = joined ? turn - NET_INPUT_DELAY : turn;
    /* A joined player sends nothing until the relay hands the slot over. */
    lockstep->nextSendTurn = joined ? UINT32_MAX : turn + NET_INPUT_DELAY;
    lockstep->running = false;
    memset(lockstep->arrived, 0, sizeof lockstep->arrived);
}

void netLockstepTakeOver(NetLockstep* lockstep, uint32_t fromTurn, uint32_t nextTick,
                         uint32_t* firstEmpty, uint32_t* lastEmpty) {
    /* A tick that starts a turn sends for the turn NET_INPUT_DELAY ahead in the usual way. */
    bool startsTurn = nextTick >= 1 && (nextTick - 1) % NET_TURN_TICKS == 0;
    uint32_t usual = netTurnOf(nextTick) + NET_INPUT_DELAY + (startsTurn ? 0 : 1);
    *firstEmpty = fromTurn;
    *lastEmpty = usual > fromTurn ? usual - 1 : fromTurn - 1;
    lockstep->nextSendTurn = usual > fromTurn ? usual : fromTurn;
    /* Orders given while the slot was not the player's are dropped. */
    lockstep->outboxCount = 0;
}

bool netLockstepQueue(NetLockstep* lockstep, const NetCommand* command) {
    if (lockstep->outboxCount == NET_MAX_TURN_COMMANDS) {
        return false;
    }
    lockstep->outbox[lockstep->outboxCount++] = *command;
    return true;
}

bool netLockstepTakeOutgoing(NetLockstep* lockstep, uint32_t tick, NetTurn* outgoing) {
    uint32_t turn = netTurnOf(tick) + NET_INPUT_DELAY;
    if (!startsTurn(tick) || turn < lockstep->nextSendTurn) {
        return false;
    }
    outgoing->turn = turn;
    outgoing->count = 0;
    /* Every command waiting in the outbox is due, in the order it was given. */
    for (uint32_t number = 0; number < lockstep->outboxCount; number++) {
        outgoing->commands[outgoing->count++] = lockstep->outbox[number];
    }
    lockstep->outboxCount = 0;
    lockstep->nextSendTurn = turn + 1;
    return true;
}

bool netLockstepDeliver(NetLockstep* lockstep, const NetTurn* turn) {
    uint32_t current =
        lockstep->running ? lockstep->runningTurn + 1 : lockstep->firstTurn + NET_INPUT_DELAY;
    uint32_t slot = turn->turn % NET_LOCKSTEP_WINDOW;
    if (turn->turn < current || turn->turn >= current + NET_LOCKSTEP_WINDOW ||
        (lockstep->arrived[slot] && lockstep->arrivedTurn[slot] == turn->turn)) {
        return false;
    }
    lockstep->turns[slot] = *turn;
    lockstep->arrived[slot] = true;
    lockstep->arrivedTurn[slot] = turn->turn;
    return true;
}

bool netLockstepMayRun(const NetLockstep* lockstep, uint32_t tick) {
    uint32_t turn = netTurnOf(tick);
    uint32_t slot = turn % NET_LOCKSTEP_WINDOW;
    return turn < lockstep->firstTurn + NET_INPUT_DELAY ||
           (lockstep->running && lockstep->runningTurn == turn) ||
           (lockstep->arrived[slot] && lockstep->arrivedTurn[slot] == turn);
}

const NetTurn* netLockstepTurnStartingAt(NetLockstep* lockstep, uint32_t tick) {
    uint32_t turn = netTurnOf(tick);
    uint32_t slot = turn % NET_LOCKSTEP_WINDOW;
    if (!startsTurn(tick) || turn < lockstep->firstTurn + NET_INPUT_DELAY ||
        !lockstep->arrived[slot] || lockstep->arrivedTurn[slot] != turn) {
        return NULL;
    }
    /* The slot is free for the turn a window ahead once the match has taken this one. */
    lockstep->arrived[slot] = false;
    lockstep->running = true;
    lockstep->runningTurn = turn;
    return &lockstep->turns[slot];
}
