#pragma once

/*
 * The capacities of the names and paths that definitions of every layer
 * use. A name, such as that of a material, a sprite or an entity type,
 * holds at most DEFINITIONS_NAME_CAPACITY bytes with its terminating zero,
 * and a path inside a game folder at most DEFINITIONS_PATH_CAPACITY.
 */
enum {
    DEFINITIONS_NAME_CAPACITY = 32,
    DEFINITIONS_PATH_CAPACITY = 128,
};
