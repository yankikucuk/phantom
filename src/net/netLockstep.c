#include "net/netLockstep.h"

#include <stdlib.h>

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

bool netLockstepTakeOutgoing(NetLockstep* lockstep, uint32_t tick, NetTurn* outgoing) {
    uint32_t turn = netTurnOf(tick) + NET_INPUT_DELAY;
    if (!startsTurn(tick) || turn < lockstep->nextSendTurn) {
        return false;
    }
    outgoing->turn = turn;
    outgoing->count = 0;
    uint32_t effect = netFirstTickOf(turn);
    /* Every command waiting in the outbox is due, whatever tick the interface gave it. */
    Command taken[COMMAND_QUEUE_CAPACITY];
    uint32_t count = commandQueueTake(&lockstep->outbox, UINT32_MAX, taken, COMMAND_QUEUE_CAPACITY);
    for (uint32_t number = 0; number < count && outgoing->count < NET_MAX_TURN_COMMANDS; number++) {
        taken[number].tick = effect;
        outgoing->commands[outgoing->count++] = taken[number];
    }
    lockstep->nextSendTurn = turn + 1;
    return true;
}

bool netLockstepDeliver(NetLockstep* lockstep, const NetTurn* turn) {
    uint32_t current = lockstep->running ? lockstep->runningTurn + 1 : NET_INPUT_DELAY;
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
    return turn < NET_INPUT_DELAY || (lockstep->running && lockstep->runningTurn == turn) ||
           (lockstep->arrived[slot] && lockstep->arrivedTurn[slot] == turn);
}

const NetTurn* netLockstepTurnStartingAt(NetLockstep* lockstep, uint32_t tick) {
    uint32_t turn = netTurnOf(tick);
    uint32_t slot = turn % NET_LOCKSTEP_WINDOW;
    if (!startsTurn(tick) || turn < NET_INPUT_DELAY || !lockstep->arrived[slot] ||
        lockstep->arrivedTurn[slot] != turn) {
        return NULL;
    }
    /* The slot is free for the turn a window ahead once the match has taken this one. */
    lockstep->arrived[slot] = false;
    lockstep->running = true;
    lockstep->runningTurn = turn;
    return &lockstep->turns[slot];
}
