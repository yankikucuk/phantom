#pragma once

#include "engine/core/stateHash.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The render cache lets the art tool skip models that have not changed.
 * A key is a hash over everything that a model's frames depend on: the
 * bytes of the model script, its recipe and the render tool's scripts, the
 * version of Blender, the camera view and the settings of the game's view
 * and sprites. After a successful render
 * the tool stores the key in a stamp file beside the frames, and the next
 * run renders the model again only when the key differs.
 *
 * The hash is the engine's 64-bit FNV-1a, which is enough to notice a
 * change; nothing here has to resist a deliberate collision.
 */

/* Starts a key. */
StateHash renderKeyBegin(void);

/* Adds the bytes of a file to the key. It returns false when the file cannot be read. */
bool renderKeyAddFile(StateHash* key, const char* path);

/* Adds a number, such as a view setting, to the key. */
void renderKeyAddNumber(StateHash* key, uint32_t number);

/*
 * Adds a text, such as the version of the renderer or the name of a view,
 * to the key, ended by its length so that two texts in a row stay apart.
 */
void renderKeyAddText(StateHash* key, const char* text);

/* Tells whether the stamp file holds the key, which means the frames are up to date. */
bool renderCacheIsCurrent(const char* stampPath, uint64_t key);

/* Writes the key into the stamp file. It returns false when the file cannot be written. */
bool renderCacheStore(const char* stampPath, uint64_t key);
