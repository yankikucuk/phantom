#pragma once

#include "engine/core/stateHash.h"
#include "engine/data/loader.h"
#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The parts of the definitions that describe the economy: the resource
 * types, the rules of the game, and the components and build definitions
 * of harvesters, refineries, factories and everything that can be built.
 * The definitions loader calls these readers while it reads its files, so
 * this header is internal to src/data.
 *
 * Producers, prerequisites and free units name other entity types, which
 * may be defined later in the files. Those names are therefore resolved in
 * a second pass, once every entity type has been read.
 */

/* Reads the optional global list resources. A game without resources has none. */
bool economyReadResources(Loader* loader, GameDefinitions* definitions);

/* Reads the global table rules, which every game must give. */
bool economyReadRules(Loader* loader, GameDefinitions* definitions);

/*
 * Reads the economy's components of the entity type whose table is open:
 * harvester, refinery, factory, the power and the build definition. The
 * names of other entity types are left for economyLinkTypes.
 */
bool economyReadComponents(Loader* loader, const GameDefinitions* definitions, const char* place,
                           EntityDefinition* type);

/*
 * Resolves the producers and prerequisites of every build definition and
 * the free unit of every building, by reading the lists units and
 * buildings again. The units come first in the entity types, so the
 * building at position n of its list is the entity type unitCount + n - 1.
 */
bool economyLinkTypes(Loader* loader, GameDefinitions* definitions, uint32_t unitCount);

/* Feeds the economy's parts of an entity type into the definitions hash. */
void economyHashEntityType(StateHash* hash, const EntityDefinition* type);

/* Feeds the resource types and the rules into the definitions hash. */
void economyHashGame(StateHash* hash, const GameDefinitions* definitions);
