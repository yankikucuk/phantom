#pragma once

#include "phantom/export.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * A game's own panels over the map: a score, a timer, a counter of
 * anything the game wants its players to see, with buttons that change
 * what the panel shows. Each frame that a match is drawn in the window,
 * the engine calls every panel's onDescribe, which adds boxes, texts and
 * buttons. A panel reads what the local player may know, never the
 * simulation itself, and gives no orders, so every machine of a
 * multiplayer game stays in step whatever its panels show. A click that a
 * panel's button takes goes no further, to the map or the sidebar.
 *
 * Places are window pixels from the top left corner of the area left of
 * the sidebar, which phantomPanelArea measures.
 *
 *     static void describeScore(PhantomPanel* panel, void* userData) {
 *         char text[64];
 *         snprintf(text, sizeof text, "Ore: %lld", (long long)phantomPanelStock(panel, "ore"));
 *         phantomPanelBox(panel, 8, 8, 160, 30, (PhantomColor){0, 0, 0, 160});
 *         phantomPanelText(panel, 16, 14, text, (PhantomColor){255, 255, 255, 255});
 *     }
 *
 *     static const PhantomPanelDefinition PANELS[] = {{.name = "score", .onDescribe =
 * describeScore}};
 */

/* The panel that onDescribe fills, valid only during the call. */
typedef struct PhantomPanel PhantomPanel;

/* A colour with its opacity, each from 0 to 255. */
typedef struct PhantomColor {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha;
} PhantomColor;

typedef struct PhantomPanelDefinition {
    /* The panel's name, for messages, at most 31 bytes. */
    const char* name;
    /* Called every frame a match is drawn; userData is the definition's own. */
    void (*onDescribe)(PhantomPanel* panel, void* userData);
    void* userData;
} PhantomPanelDefinition;

/* Gives the size of the area left of the sidebar that panels may cover, in window pixels. */
PHANTOM_API void phantomPanelArea(const PhantomPanel* panel, float* width, float* height);

/* Returns the local player, counted from 1, and the tick that the picture shows. */
PHANTOM_API int phantomPanelLocalPlayer(const PhantomPanel* panel);
PHANTOM_API uint32_t phantomPanelTick(const PhantomPanel* panel);

/* Returns the local player's stock of the resource of the name, or -1 for no such resource. */
PHANTOM_API int64_t phantomPanelStock(const PhantomPanel* panel, const char* resource);

/* Counts the local player's living entities of the type of the name. */
PHANTOM_API uint32_t phantomPanelCountOwn(const PhantomPanel* panel, const char* type);

/* Adds a filled box. */
PHANTOM_API void phantomPanelBox(PhantomPanel* panel, float left, float top, float width,
                                 float height, PhantomColor color);

/* Adds a line of text in the game's text font, or in its heading font when heading is true. */
PHANTOM_API void phantomPanelText(PhantomPanel* panel, float left, float top, const char* text,
                                  PhantomColor color, bool heading);

/* Returns how wide a line of text is in the game's text font, or 0 without fonts. */
PHANTOM_API float phantomPanelTextWidth(const PhantomPanel* panel, const char* text);

/*
 * Adds a button with the label, and returns true on the frame it was
 * clicked. The id tells the panel's buttons apart from 1 to 999, and must
 * stay the same for a button from frame to frame.
 */
PHANTOM_API bool phantomPanelButton(PhantomPanel* panel, int id, float left, float top, float width,
                                    float height, const char* label);

/* Gives the box a tooltip, which shows once the mouse has rested on it. The id is as for buttons.
 */
PHANTOM_API void phantomPanelTooltip(PhantomPanel* panel, int id, float left, float top,
                                     float width, float height, const char* text);
