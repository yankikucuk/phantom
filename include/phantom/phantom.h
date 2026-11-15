#pragma once

/*
 * The public interface of the Phantom engine. A game includes this header,
 * or the headers of the areas it uses, and nothing else of the engine.
 * docs/decisions/engineSdk.md describes what the interface offers and how
 * it is versioned.
 */
#include "phantom/component.h"
#include "phantom/export.h"
#include "phantom/fixed.h"
#include "phantom/game.h"
#include "phantom/mission.h"
#include "phantom/opponent.h"
#include "phantom/version.h"
#include "phantom/world.h"
