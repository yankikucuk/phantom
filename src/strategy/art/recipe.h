#pragma once

#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The render recipes of spritesAndViews.md. Every sprite has a model
 * script and a recipe in the game's models folder, both named after the
 * sprite, such as models/tank.py and models/tank.lua. The recipe says in
 * how many facings the model is rendered, which parts it has, which parts
 * turn on their own, and which animations each part plays with how many
 * frames. Only the art tool reads recipes; the engine reads the frame
 * index that the tool packs from them.
 */

enum {
    RECIPE_MAX_PARTS = 4,
    RECIPE_MAX_ANIMATIONS = 8,
    RECIPE_MAX_FACINGS = 64,
    RECIPE_MAX_FRAMES = 64,
    RECIPE_PATH_CAPACITY = 64,
};

typedef struct RecipeAnimation {
    char name[DEFINITIONS_NAME_CAPACITY];
    uint32_t frameCount;
    /* The speed at which the renderer plays the frames, or zero for a single frame. */
    uint32_t framesPerSecond;
} RecipeAnimation;

/*
 * A part is drawn over the parts before it, and a turning part follows its
 * own angle. A turning part turns about the vertical axis through its
 * pivot, a point of the model on the ground in cells, x forward and y to
 * the left of the model at rest, as docs/decisions/tenthMilestoneArt.md
 * describes; it is the origin unless the recipe gives pivot = { x = ..,
 * y = .. }. Only a turning part may have a pivot.
 */
typedef struct RecipePart {
    char name[DEFINITIONS_NAME_CAPACITY];
    bool turns;
    Fixed pivotX;
    Fixed pivotY;
    uint32_t animationCount;
    RecipeAnimation animations[RECIPE_MAX_ANIMATIONS];
} RecipePart;

typedef struct Recipe {
    char name[DEFINITIONS_NAME_CAPACITY];
    /* The model script, named relative to the models folder. */
    char model[RECIPE_PATH_CAPACITY];
    uint32_t facingCount;
    uint32_t partCount;
    RecipePart parts[RECIPE_MAX_PARTS];
} Recipe;

/*
 * The settings that every sprite of a game shares, from the sprites table
 * of game.lua: the pixel scale at which the frames are rendered, and how
 * many levels the packer keeps, each half the scale of the one before.
 */
typedef struct SpriteSettings {
    uint32_t scale;
    uint32_t levelCount;
} SpriteSettings;

/*
 * Loads the recipe models/<name>.lua of the game. It returns false and
 * writes the reason into the error buffer when the file is missing or a
 * value is malformed.
 */
bool recipeLoad(const char* gameFolder, const char* name, Recipe* recipe, char* error,
                size_t errorCapacity);

/*
 * Reads the sprites table of the game's game.lua. The scale must be a power
 * of two from 1 to 8, and halving it levelCount - 1 times must still leave
 * a whole number.
 */
bool spriteSettingsLoad(const char* gameFolder, SpriteSettings* settings, char* error,
                        size_t errorCapacity);

/*
 * Tells whether a part's frames carry shadows: the first part has the
 * shadow of itself and of the parts that do not turn, and every turning
 * part has its own, which turns with it.
 */
bool recipePartHasShadows(const Recipe* recipe, uint32_t partNumber);

/* Tells whether a part has a pivot other than the origin, so the index lists its offsets. */
bool recipePartHasPivot(const RecipePart* part);
