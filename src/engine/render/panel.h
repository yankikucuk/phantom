#pragma once

#include "engine/platform/graphics.h"
#include "engine/render/spriteBatch.h"

#include <stdint.h>

/*
 * The items of a panel, such as a sidebar or a tool panel, which the
 * interface lays out and the renderer draws in their order over the world.
 * The engine knows boxes, texts, videos and images; a toolkit adds kinds of its
 * own from PANEL_FIRST_TOOLKIT_KIND on and draws them itself.
 */

enum {
    /* A text item holds one line of at most this many bytes of UTF-8, the terminator included. */
    PANEL_TEXT_CAPACITY = 96,
};

/* The kinds of the items of a panel that the engine knows. */
typedef enum PanelItemKind {
    /* A box is a rectangle filled with its colour. */
    PANEL_BOX,
    /*
     * A text is one line in the font of its role and its size, whose line
     * box has its top left corner at the item's corner.
     */
    PANEL_TEXT,
    /*
     * A video shows the latest picture of its video, stretched over the
     * rectangle; the colour's alpha fades it.
     */
    PANEL_VIDEO,
    /*
     * An image shows its texture stretched over the rectangle, as a saved
     * game's thumbnail; the colour multiplies it.
     */
    PANEL_IMAGE,
    /* The first number that a toolkit may give to a kind of its own. */
    PANEL_FIRST_TOOLKIT_KIND,
} PanelItemKind;

/*
 * One item of a panel, in window coordinates. A text names the role of its
 * font and its size in window pixels per em, and leaves its width and
 * height unused. The subject and the player belong to the kinds of a
 * toolkit, such as the entity type of an icon and the player whose colour
 * it wears.
 */
typedef struct PanelItem {
    uint8_t kind;
    float left;
    float top;
    float width;
    float height;
    Color color;
    uint16_t subject;
    uint8_t player;
    uint8_t font;
    uint16_t fontSize;
    char text[PANEL_TEXT_CAPACITY];
    /* The video of a video item, which its owner keeps updated. */
    const GraphicsVideo* video;
    /* The texture of an image item, which its owner keeps alive while the panel is drawn. */
    const GraphicsTexture* texture;
} PanelItem;

/* A panel is a list of items, drawn in their order. */
typedef struct RenderPanel {
    const PanelItem* items;
    uint32_t count;
} RenderPanel;
