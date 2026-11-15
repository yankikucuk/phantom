#include "strategy/audio/battleMusic.h"

#include <string.h>

/* World positions are Q16.16 numbers; the audio works in world units as floats. */
static const float FIXED_SCALE = 1.0F / 65536.0F;

/* Counts the local player's entities that lost health since the snapshot before, and remembers
 * every health. */
static uint32_t countAttacked(BattleWatch* watch, const WorldSnapshot* snapshot,
                              uint8_t localPlayer) {
    bool following = watch->watched && snapshot->tick == watch->tick + 1;
    uint32_t attacked = 0;
    for (uint32_t number = 0; number < snapshot->entityCount; number++) {
        const EntityView* entity = &snapshot->entities[number];
        uint32_t slot = handleIndex(entity->entity);
        bool known = handleEquals(watch->entities[slot], entity->entity);
        attacked += following && known && entity->owner == localPlayer &&
                    entity->health < watch->healths[slot];
        watch->entities[slot] = entity->entity;
        watch->healths[slot] = entity->health;
    }
    watch->tick = snapshot->tick;
    watch->watched = true;
    return attacked;
}

/* Tells whether one of the local player's entities stands within the distance of the place. */
static bool nearForces(const WorldSnapshot* snapshot, uint8_t localPlayer, float x, float y,
                       float nearCells) {
    for (uint32_t number = 0; number < snapshot->entityCount; number++) {
        const EntityView* entity = &snapshot->entities[number];
        if (entity->owner != localPlayer) {
            continue;
        }
        float apartX = (float)entity->position.x * FIXED_SCALE - x;
        float apartY = (float)entity->position.y * FIXED_SCALE - y;
        if (apartX * apartX + apartY * apartY <= nearCells * nearCells) {
            return true;
        }
    }
    return false;
}

/* Tells whether the event is a shot, a landing or a death, which is what a battle sounds like. */
static bool isCombat(const WorldEvent* event) {
    switch ((WorldEventKind)event->kind) {
    case WORLD_EVENT_SHOT:
    case WORLD_EVENT_IMPACT:
        return true;
    case WORLD_EVENT_REMOVED:
        return !event->sold;
    default:
        return false;
    }
}

/*
 * Counts the combat that the local player hears near its forces. Its own
 * events count at once; another's must be heard and lie near one of the
 * player's entities.
 */
static uint32_t countCombat(const WorldSnapshot* snapshot, const VisibilityView* visibility,
                            uint8_t localPlayer, float nearCells) {
    uint32_t combat = 0;
    for (uint32_t number = 0; number < snapshot->eventCount; number++) {
        const WorldEvent* event = &snapshot->events[number];
        if (!isCombat(event)) {
            continue;
        }
        if (event->owner == localPlayer) {
            combat++;
            continue;
        }
        bool heard = visibilitySeenAt(visibility, event->position.x, event->position.y);
        combat += heard && nearForces(snapshot, localPlayer, (float)event->position.x * FIXED_SCALE,
                                      (float)event->position.y * FIXED_SCALE, nearCells);
    }
    return combat;
}

BattleObservation battleObserve(BattleWatch* watch, const WorldSnapshot* snapshot,
                                const VisibilityView* visibility, uint8_t localPlayer,
                                float nearCells) {
    BattleObservation observation = {
        .attacked = countAttacked(watch, snapshot, localPlayer),
        .combat = countCombat(snapshot, visibility, localPlayer, nearCells),
    };
    return observation;
}

void battleMoodStart(BattleMood* mood) {
    memset(mood, 0, sizeof *mood);
}

/* Returns the fiercest level whose entry the measure has reached, the calmest when none. */
static uint32_t levelReached(const BattleMusic* music, float measure) {
    uint32_t reached = 0;
    for (uint32_t level = 1; level < music->levelCount; level++) {
        if (measure >= music->levels[level].enter) {
            reached = level;
        }
    }
    return reached;
}

bool battleMoodStep(BattleMood* mood, const BattleMusic* music, BattleObservation observation) {
    if (music->levelCount == 0) {
        return false;
    }
    mood->measure = mood->measure * music->keepPerTick +
                    (float)observation.attacked * music->attackedPoints +
                    (float)observation.combat * music->combatPoints;
    uint32_t reached = levelReached(music, mood->measure);
    if (reached > mood->level) {
        /* A fiercer level starts at once. */
        mood->level = reached;
        mood->calmTicks = 0;
        return true;
    }
    if (mood->level == 0) {
        return false;
    }
    const BattleLevel* playing = &music->levels[mood->level];
    mood->calmTicks = mood->measure < playing->leave ? mood->calmTicks + 1 : 0;
    if (mood->calmTicks < playing->lingerTicks) {
        return false;
    }
    /*
     * After lingering calm, the music falls to the level that the measure
     * still reaches, which lies below, as a level is left below its entry.
     */
    mood->level = reached;
    mood->calmTicks = 0;
    return true;
}

uint32_t battleMoodNextPiece(BattleMood* mood, const BattleMusic* music) {
    const BattleLevel* level = &music->levels[mood->level];
    uint32_t* next = &mood->nextPieces[mood->level];
    uint32_t piece = level->pieces[*next % level->pieceCount];
    *next = (*next + 1) % level->pieceCount;
    return piece;
}
