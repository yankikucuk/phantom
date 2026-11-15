#include "engine/ui/screenRenderer.h"

#include "engine/render/panelRenderer.h"
#include "engine/render/spriteBatch.h"

#include <stdlib.h>

enum {
    /* A screen of panels draws at most this many quads, as many as a full panel of texts. */
    QUAD_CAPACITY = PANEL_MAX_ITEMS * PANEL_TEXT_CAPACITY,
};

struct ScreenRenderer {
    Platform* platform;
    PanelRenderer* panels;
    SpriteBatch batch;
};

ScreenRenderer* screenRendererCreate(Platform* platform,
                                     const FontDefinition fonts[FONT_ROLE_COUNT],
                                     const ContentFolders* content) {
    ScreenRenderer* screen = calloc(1, sizeof *screen);
    if (screen == NULL) {
        return NULL;
    }
    screen->platform = platform;
    screen->panels = panelRendererCreate(platform, fonts, content);
    if (screen->panels == NULL || !spriteBatchCreate(&screen->batch, QUAD_CAPACITY)) {
        screenRendererDestroy(screen);
        return NULL;
    }
    return screen;
}

void screenRendererDestroy(ScreenRenderer* screen) {
    if (screen == NULL) {
        return;
    }
    panelRendererDestroy(screen->panels);
    spriteBatchDestroy(&screen->batch);
    free(screen);
}

const Fonts* screenRendererFonts(const ScreenRenderer* screen) {
    return panelRendererFonts(screen->panels);
}

void screenRendererDraw(ScreenRenderer* screen, const PanelList* panel, Color background) {
    RenderPanel items = {panel->items, panel->count};
    panelRendererPrepare(screen->panels, &items, platformPixelDensity(screen->platform));
    spriteBatchClear(&screen->batch);
    for (uint32_t number = 0; number < panel->count; number++) {
        panelRendererDrawItem(screen->panels, &screen->batch, &panel->items[number]);
    }
    int width = 0;
    int height = 0;
    platformWindowSize(screen->platform, &width, &height);
    GraphicsFrame frame = {
        .clearColor = {background.red, background.green, background.blue},
        .viewWidth = (float)width,
        .viewHeight = (float)height,
        .vertices = screen->batch.vertices,
        .quadCount = screen->batch.quadCount,
        .draws = screen->batch.draws,
        .drawCount = screen->batch.drawCount,
    };
    graphicsDrawFrame(screen->platform, &frame);
}
