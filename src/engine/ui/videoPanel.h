#pragma once

#include "engine/platform/graphics.h"
#include "engine/render/fonts.h"
#include "engine/ui/panelBuilder.h"

#include <stdint.h>

/*
 * The part of the interface that shows videos. A cut-scene covers the
 * whole window: a black background, the picture as large as fits without
 * changing its shape, and the subtitle centred near the bottom over a
 * band that keeps it readable on any picture. A panel video, such as a
 * briefing, shows in a frame at the top right of the map area with its
 * subtitle below, while the game goes on.
 */

/* What the interface shows of a playing video. */
typedef struct InterfaceVideo {
    /* The picture on the graphics card, or NULL before the first picture. */
    const GraphicsVideo* picture;
    uint32_t width;
    uint32_t height;
    /* The subtitle that shows now, or NULL. */
    const char* subtitle;
} InterfaceVideo;

/* Adds the items of a cut-scene that covers a window of the given size. */
void videoPanelDescribeCutscene(PanelList* panel, const Fonts* fonts, float windowWidth,
                                float windowHeight, const InterfaceVideo* video);

/* Adds the items of a panel video at the top right of a map area of the given width. */
void videoPanelDescribeCorner(PanelList* panel, const Fonts* fonts, float mapWidth,
                              const InterfaceVideo* video);
